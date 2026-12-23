// See WinSetup.h.
#include "WinSetup.h"
#include "Util.h"
#include <algorithm>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <shellapi.h>
#endif

namespace ada {

// ---- did a setup work? (Windows) ---------------------------------------------------------------------------------------
// Why (2026-12-22, bug, Bernd's report): REAPER's silent setup ended with 1223 although REAPER was installed, and Assembler
// said "Didn't work". 1223 is Windows' "cancelled by the user"; REAPER's setup asks Windows for administrator rights by
// itself and handles that code, although Assembler already gave it those rights. So for REAPER and this one code the
// computer decides: the wanted version is in the Apps list = it worked. Every other code stays an error, and so does 1223
// when REAPER is missing or older. Rejected: calling 1223 a success, which would hide a setup that really was cancelled.
bool setupSucceeded(int rc) { return rc == 0 || rc == 3010 || rc == 1641; }   // (msi: 3010/1641 = done, restart later)

bool setupWorked(const juce::String& id, int exitCode, const juce::String& wanted, const juce::String& nowInstalled) {
    if (setupSucceeded(exitCode)) return true;
    return id == "reaper" && exitCode == kSetupCancelled && wanted.isNotEmpty() && nowInstalled.isNotEmpty() && !newer(wanted, nowInstalled);
}

// ---- Windows: the programs' own uninstallers --------------------------------------------------------------------------------
// Why (2026-12-22, Bernd's wish, his photo "REAPER, Didn't work, Remove it in Windows Settings, Apps"): on Windows Assembler
// could only remove what is in the student's own folders. Now it runs each program's own uninstaller from the Apps list
// without a window and deletes plug-in files that need administrator rights, with one question for permission per run
// (like the Mac's one password). Rejected: deleting program folders itself, which would leave entries and shortcuts behind.

bool silentUninstall(const juce::String& command, const juce::String& kind, juce::String& exe, juce::StringArray& args) {
    exe.clear(); args.clear();
    const juce::String c = command.trim();
    if (c.containsIgnoreCase("msiexec")) {
        const juce::String guid = "{" + c.fromFirstOccurrenceOf("{", false, false).upToFirstOccurrenceOf("}", false, false) + "}";
        if (guid.length() != 38 || !guid.containsOnly("{}-0123456789abcdefABCDEF")) return false;
        exe = "msiexec.exe";
        args = { "/x", guid, "/qn", "/norestart" };
        return true;
    }
    if (c.startsWithChar('"')) exe = c.substring(1).upToFirstOccurrenceOf("\"", false, false);
    else {   // (without quotes, spaces in the path: everything up to ".exe")
        const int e = c.indexOfIgnoreCase(".exe");
        if (e < 0) return false;
        exe = c.substring(0, e + 4);
    }
    if (!exe.endsWithIgnoreCase(".exe")) return false;
    const juce::String file = exe.replaceCharacter('\\', '/').fromLastOccurrenceOf("/", false, false);
    if (file.startsWithIgnoreCase("unins")  && file.substring(5, 8).containsOnly("0123456789")) args = { "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART" };   // Inno Setup
    else if (kind == "nsis") args = { "/S" };                                                                     // REAPER, Soundly
    else return false;
    return true;
}

bool mayRemoveAsAdmin(const juce::File& f) {
    if (f.getFullPathName().contains("..")) return false;
    for (auto& [fmt, dir] : pluginFolders(false)) {
        juce::ignoreUnused(fmt);
        if (f == dir || !f.isAChildOf(dir)) continue;
        return f.hasFileExtension("vst3;clap;component") || (f.getFileName() == "Kilohearts" && f.getParentDirectory() == dir);
    }
    return f.hasFileExtension("aaxplugin") && aaxFolder().isDirectory() && f.getParentDirectory() == aaxFolder();
}

#if JUCE_WINDOWS
// runs one program and waits for it (setups: up to 20 minutes); returns its exit code, -1 when it couldn't start
int runAndWait(const juce::String& exe, const juce::StringArray& args) {
    juce::StringArray cmd; cmd.add(exe); cmd.addArray(args);
    juce::ChildProcess p;
    if (!p.start(cmd, 0)) return -1;
    if (!p.waitForProcessToFinish(20 * 60 * 1000)) { p.kill(); return -2; }
    return (int)p.getExitCode();
}

juce::File msiexec() { return juce::File::getSpecialLocation(juce::File::windowsSystemDirectory).getChildFile("msiexec.exe"); }

// msiexec /i <file> /qn /norestart: a .msi without any window
int runMsi(const juce::File& msi) {
    juce::StringArray a;
    a.add("/i"); a.add(msi.getFullPathName()); a.add("/qn"); a.add("/norestart");
    return runAndWait(msiexec().getFullPathName(), a);
}

// starts a second copy of Assembler with administrator rights for this job file and waits for it; false = the student said no
bool runSelfElevated(const juce::File& jobs, const std::function<void()>& look) {
    const juce::String self = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
    const juce::String params = "--ada-jobs \"" + jobs.getFullPathName() + "\"";
    SHELLEXECUTEINFOW sei {};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = self.toWideCharPointer();
    sei.lpParameters = params.toWideCharPointer();
    sei.nShow = SW_HIDE;
    bool refused = false;
    if (ShellExecuteExW(&sei) && sei.hProcess != nullptr) {
        while (WaitForSingleObject(sei.hProcess, 150) == WAIT_TIMEOUT) look();
        CloseHandle(sei.hProcess);
    } else refused = GetLastError() == ERROR_CANCELLED;
    look();
    return !refused;
}

// made with NSIS? (its mark is right after the small program at the start of the file)
static juce::String uninstallerKind(const juce::File& f) {
    juce::FileInputStream in(f);
    if (!in.openedOk()) return {};
    juce::MemoryBlock b;
    in.readIntoMemoryBlock(b, 2 * 1024 * 1024);
    static const char mark[] = "NullsoftInst";
    const auto* p = static_cast<const char*>(b.getData());
    return std::search(p, p + b.getSize(), mark, mark + sizeof(mark) - 1) != p + b.getSize() ? "nsis" : "";
}

// Runs a program's uninstaller and waits until its entry in the Apps list is gone.
// Why not the exit code (2026-12-22): NSIS uninstallers (REAPER, Soundly) copy themselves away and return at once.
bool runUninstaller(const juce::String& id, const UninstallEntry& e) {
    juce::String exe; juce::StringArray args;
    const bool msi = e.command.containsIgnoreCase("msiexec");
    juce::String command = e.command;
    if (!msi) {
        wchar_t full[2048];   // (some entries say %ProgramFiles%)
        const DWORD n = ExpandEnvironmentStringsW(command.toWideCharPointer(), full, 2048);
        if (n > 0 && n <= 2048) command = juce::String(full);
        silentUninstall(command, "nsis", exe, args);   // (only for the path, to look into the file)
        if (!juce::File::isAbsolutePath(exe) || !juce::File(exe).existsAsFile()) { logLine(id + ": its uninstaller is missing: " + command); return false; }
    }
    if (!silentUninstall(command, msi ? juce::String() : uninstallerKind(juce::File(exe)), exe, args)) { logLine(id + ": unknown kind of uninstaller: " + command); return false; }
    const int rc = runAndWait(msi ? msiexec().getFullPathName() : exe, args);
    bool gone = uninstallerGone(e);
    for (int i = 0; i < 90 && !gone; i++) { juce::Thread::sleep(1000); gone = uninstallerGone(e); }
    if (gone && !msi) for (int i = 0; i < 15 && juce::File(exe).existsAsFile(); i++) juce::Thread::sleep(1000);   // (the last files)
    logLine(id + ": uninstaller ended with " + juce::String(rc) + (gone ? ", removed" : ", still in the Apps list"));
    return gone;
}
#endif

} // namespace ada

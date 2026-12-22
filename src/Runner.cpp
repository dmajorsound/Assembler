// See Runner.h.
#include "Runner.h"
#include "Net.h"
#include "Reaper.h"
#include "Util.h"
#include <juce_cryptography/juce_cryptography.h>
#include <algorithm>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <shellapi.h>
#endif

namespace ada {

static const juce::String dotSep = juce::String(juce::CharPointer_UTF8(" \xc2\xb7 "));
static const juce::String ellipsis = juce::String(juce::CharPointer_UTF8(" \xe2\x80\xa6"));

namespace { bool reaperIsRunning(); }   // (below, with the REAPER files)

#if JUCE_WINDOWS
// Why (2026-12-22, bug, Bernd's log "kilohearts: setup ended with 2"): the Windows file from Kilohearts is no setup, it is
// the Kilohearts Installer app itself. Assembler ran it like a setup: it waited until the student closed the window (and
// would have ended it after 20 minutes) and then called that an error. Now the app is kept on the computer, and Assembler
// opens it at the end of the run (see runFinished), the same way as on the Mac. Rejected: running it with "--quiet
// install", because the plug-ins need the student's own Kilohearts account.
static bool keepKilohearts(const juce::File& download) {
    const juce::File to = kiloheartsCopy();
    return download.existsAsFile() && to.getParentDirectory().createDirectory().wasOk() && download.copyFileTo(to);
}
#endif

juce::File workFolder() { return cacheFolder().getChildFile("run"); }

juce::String downloadName(const PlanItem& it) {
    if (it.isKnown) {
#if JUCE_WINDOWS
        return it.item.id + ".exe";
#else
        return it.item.id + ".dmg";
#endif
    }
    return it.item.id + "." + it.item.installType;   // (id: a-z 0-9 dash, type: one of a few words)
}

// Alfred 0.55 works in real time only: its offline Enhance models Restore and Sidon are gone. Alfred 0.54 and older put
// them next to the neural engine (macOS: /Library/Application Support/dmajorsound/Alfred, Windows: ProgramData\dmajorsound\Alfred),
// and on a Mac Assembler installed them too (a choice Assembler doesn't name keeps the installer's default, which was "on").
// Bernd decided (2026-12-13, PR #3, version 0.1.12 beta): once Alfred 0.55 or newer is installed, Assembler deletes the
// old model files. Same day, after a look at Alfred 0.55's own installer (which already removes most of them): Assembler
// looks first, deletes only what is left and writes into the log what it removed.
static const char* const kOldEnhanceFiles[] = { "restore.fp16.onnx", "restore-LICENSE-OpenRAIL.txt", "ENHANCE-NOTICES.txt",
                                                "sidon-predictor.onnx", "sidon-vocoder.onnx", "Sidon-LICENSE-MIT.txt" };

bool dropsOldEnhance(const PlanItem& it) {
    // (an unknown version counts as older: then nothing is deleted)
    return it.isKnown && it.known.repo.equalsIgnoreCase("Alfred-Denoiser") && it.remote.version.isNotEmpty()
           && !newer("0.55", it.remote.version);
}

juce::String extensionName(const PlanItem& it) {
    const juce::String ext = "." + it.item.installType;   // .dylib / .dll
    juce::String n = it.remote.asset.upToFirstOccurrenceOf("?", false, false).fromLastOccurrenceOf("/", false, false);
    n = juce::URL::removeEscapeChars(n);
    if (plain(n, 80, "._-") && n.endsWithIgnoreCase(ext) && !n.startsWith(".")) return n;
    return "reaper_" + it.item.id.replaceCharacter('-', '_') + ext;
}

Runner::Runner() : juce::Thread("Assembler runner") {}
Runner::~Runner() { stopRequested = true; cancelPendingUpdate(); stopThread(60000); }

void Runner::start(const Plan& p) {
    if (running.load()) return;
    stopThread(1000);
    plan = p;
    stamps.clear();
    {
        std::lock_guard<std::mutex> l(mu);
        st.clear();
        if (plan.backup) st["backup"] = {};
        for (auto& it : plan.items) st[it.item.id] = {};
        cur.clear();
    }
    stopRequested = false;
    running = true;
    startThread(juce::Thread::Priority::normal);
}

void Runner::cancel() { stopRequested = true; }

std::map<juce::String, ItemStatus> Runner::status() const { std::lock_guard<std::mutex> l(mu); return st; }
juce::String Runner::current() const { std::lock_guard<std::mutex> l(mu); return cur; }
ItemStatus Runner::get(const juce::String& id) const { std::lock_guard<std::mutex> l(mu); auto f = st.find(id); return f == st.end() ? ItemStatus() : f->second; }

void Runner::set(const juce::String& id, ItemStatus::Phase ph, double prog, const juce::String& note) {
    { std::lock_guard<std::mutex> l(mu); auto& s = st[id]; s.phase = ph; s.progress = prog; s.note = note; }
    triggerAsyncUpdate();
}

void Runner::handleAsyncUpdate() {
    if (onChange) onChange();
    if (!running.load() && onFinished) onFinished();
}

// ---- the run ----------------------------------------------------------------------------------------------------------

void Runner::run() {
    const juce::File dir = workFolder();
    dir.deleteRecursively();
    dir.createDirectory();
    logLine("---- run with " + juce::String((int)plan.items.size()) + " item(s)");

    // 1. the backup of REAPER's settings
    if (plan.backup) {
        { std::lock_guard<std::mutex> l(mu); cur = "Backing up your REAPER settings" + ellipsis; }
        set("backup", ItemStatus::installing, 1.0);
        juce::String err;
        const juce::File zip = backupReaperSettings(err, plan.backupDir);
        if (zip.existsAsFile()) set("backup", ItemStatus::done, 1.0, "Saved in " + plan.backupDir.getFileName());
        else if (err == "nothing to back up" || err.startsWith("REAPER's folder")) set("backup", ItemStatus::done, 1.0, "Nothing to back up yet");
        else {
            // Why (2026-12-09, version 0.1.8 beta): the student picks the backup folder before the run; nothing is written into
            // REAPER's own folder for backups any more. Without the backup tick there is no backup at all (2026-12-14, PR #10).
            // without a backup, Bernd's files don't go in: the student's settings stay as they are
            set("backup", ItemStatus::failed, 0, "The backup didn't work: " + err);
            for (auto& it : plan.items) if (it.item.isFiles()) set(it.item.id, ItemStatus::cancelled, 0, "Not copied: the backup didn't work");
        }
    }

    if (plan.uninstall) {
        // taking things off: no downloads, one item after the other, everything of the student's own stays
        const int total = (int)plan.items.size();
        for (int i = 0; i < total; i++) {
            auto& it = plan.items[(size_t)i];
            if (get(it.item.id).phase == ItemStatus::cancelled) continue;
            if (stopRequested.load()) { set(it.item.id, ItemStatus::cancelled); continue; }
            { std::lock_guard<std::mutex> l(mu); cur = juce::String(i + 1) + " of " + juce::String(total) + dotSep + it.item.name; }
            uninstallItem(it);
        }
        removeElevated();
        { std::lock_guard<std::mutex> l(mu); cur.clear(); }
        running = false;
        triggerAsyncUpdate();
        return;
    }

    // 2. downloads, one after the other (their progress shows in the rows)
    std::vector<PlanItem*> ready;
    const int n = (int)plan.items.size();
    for (int i = 0; i < n; i++) {
        auto& it = plan.items[(size_t)i];
        if (get(it.item.id).phase == ItemStatus::cancelled) continue;
        if (stopRequested.load()) { set(it.item.id, ItemStatus::cancelled); continue; }
        { std::lock_guard<std::mutex> l(mu); cur = juce::String(i + 1) + " of " + juce::String(n) + dotSep + it.item.name
                                                   + (it.remote.version.isNotEmpty() ? " " + shownVersion(it.remote.version) : juce::String()); }
        if (fetchItem(it, dir)) ready.push_back(&it);
    }

    // 3. what Assembler copies itself: Bernd's files, REAPER extensions
    std::vector<PlanItem*> installers;
    // Why (2026-12-21, ReaPack lists): Bernd's files first, then the extensions, so the ReaPack lists from Bernd's admin
    // (put in by installExtension) always come after the lists of his config package and have the last word.
    for (auto* it : ready) {
        if (stopRequested.load()) { set(it->item.id, ItemStatus::cancelled); continue; }
        if (it->item.isFiles()) installFiles(*it, dir);
    }
    for (auto* it : ready) {
        if (it->item.isFiles() || get(it->item.id).phase == ItemStatus::cancelled) continue;
        if (stopRequested.load()) { set(it->item.id, ItemStatus::cancelled); continue; }
        if (!it->isKnown && (it->item.installType == "dylib" || it->item.installType == "dll")) installExtension(*it, dir);
        // Why (2026-12-22, check of the whole app): REAPER's own setup won't go on while REAPER is open, it asks to close it
        // first. Assembler says so before the setup runs. The rest goes on.
        else if (it->item.id == "reaper" && reaperIsRunning()) {
            logLine("reaper: not installed, REAPER is open");
            set(it->item.id, ItemStatus::failed, 0.0, "REAPER is open. Quit it, then try again.");
        }
#if JUCE_WINDOWS
        else if (it->item.id == "kilohearts" && it->item.installType == "exe") {
            const bool ok = keepKilohearts(dir.getChildFile(downloadName(*it)));
            logLine(ok ? "kilohearts: installer app put into " + kiloheartsCopy().getFullPathName() : juce::String("kilohearts: couldn't copy the installer app"));
            set(it->item.id, ok ? ItemStatus::done : ItemStatus::failed, 1.0, ok ? juce::String() : "Couldn't copy it. Quit the Kilohearts Installer, then try again.");
        }
#endif
        else installers.push_back(it);
    }

    // 4. the installers, with administrator rights asked for once
    if (!installers.empty()) {
        if (stopRequested.load()) for (auto* it : installers) set(it->item.id, ItemStatus::cancelled);
        else {
            { std::lock_guard<std::mutex> l(mu); cur = "Installing" + ellipsis; }
            triggerAsyncUpdate();
            installAll(installers, dir);
        }
    }

    // 5. what worked is remembered (versions, the file at the link)
    for (auto& it : plan.items)
        if (get(it.item.id).phase == ItemStatus::done && !it.item.isFiles()) remember(it);

    // when something failed the downloads stay (for support); the next run clears the folder
    bool anyFailed = false;
    for (auto& it : plan.items) if (get(it.item.id).phase == ItemStatus::failed) anyFailed = true;
    if (anyFailed) logLine("kept the work folder for support: " + dir.getFullPathName());
    else dir.deleteRecursively();
    { std::lock_guard<std::mutex> l(mu); cur.clear(); }
    running = false;
    triggerAsyncUpdate();
}

static bool sha256Matches(const juce::File& f, const juce::String& want) {
    if (want.isEmpty()) return true;
    juce::FileInputStream in(f);
    if (!in.openedOk()) return false;
    return juce::SHA256(in).toHexString().equalsIgnoreCase(want);
}

bool Runner::fetchItem(PlanItem& it, const juce::File& dir) {
    const juce::String id = it.item.id;
    const auto cancelled = [this] { return stopRequested.load() || threadShouldExit(); };
    set(id, ItemStatus::downloading, 0.0);
    if (it.item.isFiles()) {
        // Bernd's files from the Assembler repository, checked against the checksum the admin page wrote
        juce::int64 total = 0, done = 0;
        for (auto& f : it.item.files) total += juce::jmax((juce::int64)1, f.size);
        const juce::File sub = dir.getChildFile(id);
        sub.createDirectory();
        int k = 0;
        for (auto& f : it.item.files) {
            const juce::File target = sub.getChildFile(juce::String(k++) + "_" + f.name);
            juce::String err;
            const juce::int64 base = done, part = juce::jmax((juce::int64)1, f.size);
            const juce::String from = f.url.isNotEmpty() ? f.url : juce::String(kRaw) + f.path.replace(" ", "%20");
            const bool ok = download(from, target,
                                     [this, id, base, part, total](double p) {
                                         std::lock_guard<std::mutex> l(mu);
                                         st[id].progress = total > 0 ? juce::jlimit(0.0, 1.0, ((double)base + juce::jmax(0.0, p) * (double)part) / (double)total) : -1.0;
                                         triggerAsyncUpdate();
                                     }, cancelled, err);
            if (!ok) {
                logLine(id + ": " + f.name + ": download failed: " + err);
                set(id, cancelled() ? ItemStatus::cancelled : ItemStatus::failed, 0.0, "Download failed: " + err);
                return false;
            }
            if (!sha256Matches(target, f.sha256)) {
                logLine(id + ": " + f.name + ": checksum doesn't match");
                set(id, ItemStatus::failed, 0.0, "A file arrived damaged. Try again.");
                return false;
            }
            done += part;
        }
        set(id, ItemStatus::waiting, 1.0, "Downloaded");
        return true;
    }
    if (it.remote.asset.isEmpty()) { set(id, ItemStatus::failed, 0.0, "No download for this system"); return false; }
    const juce::File target = dir.getChildFile(downloadName(it));   // (a name Assembler chose: nothing from the network)
    juce::String err, stamp;
    const bool ok = download(it.remote.asset, target,
                             [this, id](double p) { std::lock_guard<std::mutex> l(mu); st[id].progress = p; triggerAsyncUpdate(); },
                             cancelled, err, &stamp);
    if (!ok) {
        logLine(id + ": download failed: " + err + " (" + it.remote.asset + ")");
        set(id, cancelled() ? ItemStatus::cancelled : ItemStatus::failed, 0.0, "Download failed: " + err);
        return false;
    }
    { std::lock_guard<std::mutex> l(mu); stamps[id] = stamp; }
    set(id, ItemStatus::waiting, 1.0, "Downloaded");
    return true;
}

// ---- did a setup work? (Windows) ---------------------------------------------------------------------------------------
// Why (2026-12-22, bug, Bernd's report): REAPER's silent setup ended with 1223 although REAPER was installed, and Assembler
// said "Didn't work". 1223 is Windows' "cancelled by the user"; REAPER's setup asks Windows for administrator rights by
// itself and handles that code, although Assembler already gave it those rights. So for REAPER and this one code the
// computer decides: the wanted version is in the Apps list = it worked. Every other code stays an error, and so does 1223
// when REAPER is missing or older. Rejected: calling 1223 a success, which would hide a setup that really was cancelled.
static constexpr int kCancelledCode = 1223;
static bool success(int rc) { return rc == 0 || rc == 3010 || rc == 1641; }   // (msi: 3010/1641 = done, restart later)

bool setupWorked(const juce::String& id, int exitCode, const juce::String& wanted, const juce::String& nowInstalled) {
    if (success(exitCode)) return true;
    return id == "reaper" && exitCode == kCancelledCode && wanted.isNotEmpty() && nowInstalled.isNotEmpty() && !newer(wanted, nowInstalled);
}

// ---- taking things off this computer ---------------------------------------------------------------------------------------
// Only paths that Assembler worked out itself are removed: the plug-in files of the known tools, the files Assembler copied
// (its record), the app from the Applications folder, and what a package receipt lists (macOS).

static bool safePathText(const juce::String& s) { return s.length() > 8 && !s.containsAnyOf("\"'\\$`;&|<>*?\n\r"); }

static bool removeNow(const juce::File& f) {
    if (!f.exists() && !f.isSymbolicLink()) return true;
    return f.isDirectory() ? f.deleteRecursively() : f.deleteFile();
}

#if JUCE_MAC
// one password for everything that sits in a folder the student can't write to
static bool removeAsAdmin(const juce::StringArray& paths) {
    if (paths.isEmpty()) return true;
    juce::String cmd = "/bin/rm -rf";
    for (auto& p : paths) { if (!safePathText(p) || !p.startsWith("/")) return false; cmd << " '" << p << "'"; }
    juce::ChildProcess pr;
    const juce::String script = "do shell script \"" + cmd + "\" with administrator privileges with prompt \"Assembler wants to remove what you picked.\"";
    if (!pr.start(juce::StringArray { "/usr/bin/osascript", "-e", script }, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr)) return false;
    pr.readAllProcessOutput();
    pr.waitForProcessToFinish(60000);
    return pr.getExitCode() == 0;
}

// the plug-in bundles and apps a package put on the computer (top level only), from its receipt
static juce::StringArray receiptBundles(const juce::String& pkgId) {
    juce::StringArray out;
    if (!plainId(pkgId.replaceCharacter('.', '-'))) return out;
    juce::ChildProcess info;
    juce::String loc = "/";
    if (info.start(juce::StringArray { "/usr/sbin/pkgutil", "--pkg-info", pkgId }, juce::ChildProcess::wantStdOut)) {
        for (auto& l : juce::StringArray::fromLines(info.readAllProcessOutput()))
            if (l.startsWith("location:")) loc = "/" + l.fromFirstOccurrenceOf(":", false, false).trim();
        info.waitForProcessToFinish(5000);
    }
    juce::ChildProcess files;
    if (!files.start(juce::StringArray { "/usr/sbin/pkgutil", "--files", pkgId }, juce::ChildProcess::wantStdOut)) return out;
    for (auto& l : juce::StringArray::fromLines(files.readAllProcessOutput())) {
        const juce::String rel = l.trim();
        if (rel.isEmpty() || rel.contains("/Contents/") || rel.containsChar('\n')) continue;
        const bool top = rel.endsWith(".vst3") || rel.endsWith(".component") || rel.endsWith(".clap") || rel.endsWith(".app");
        if (!top) continue;
        const juce::File f = juce::File(loc).getChildFile(rel);
        const juce::String p = f.getFullPathName();
        if (p.startsWith("/Library/Audio/Plug-Ins/") || p.startsWith("/Applications/") || p.contains("/Library/Audio/Plug-Ins/")) out.addIfNotAlreadyThere(p);
    }
    files.waitForProcessToFinish(5000);
    return out;
}
#endif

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
// starts a second copy of Assembler with administrator rights for this job file and waits for it; false = the student said no
static bool runSelfElevated(const juce::File& jobs, const std::function<void()>& look) {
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

static int runAndWait(const juce::String& exe, const juce::StringArray& args);
static juce::File msiexec();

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
static bool runUninstaller(const juce::String& id, const UninstallEntry& e) {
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

// in the copy with administrator rights. The job file only says which program: Assembler looks up its uninstaller here again,
// and only among the entries that need an administrator to write (nobody can slip in another program through the job file).
void Runner::runRemovals(const juce::var& root, const std::function<void(const juce::String&)>& step) {
    auto* list = root["remove"].getArray();
    if (list == nullptr) return;
    for (auto& j : *list) {
        const juce::String id = j["id"].toString();
        if (!plainId(id)) continue;
        step("start " + id);
        const UninstallEntry e = findUninstaller(j["appid"].toString(), j["name"].toString(), true);
        bool ok = e.command.isEmpty() || runUninstaller(id, e);
        if (auto* files = j["files"].getArray())
            for (auto& x : *files) {
                if (!juce::File::isAbsolutePath(x.toString())) continue;
                const juce::File f(x.toString());
                if (!f.exists()) continue;   // (the uninstaller took it)
                const bool done = mayRemoveAsAdmin(f) && removeNow(f);
                logLine(id + (done ? ": removed " : ": couldn't remove ") + f.getFullPathName());
                ok = ok && done;
            }
        step((ok ? "ok " : "fail ") + id + (ok ? "" : " remove"));
    }
}

void Runner::removeElevated() {
    if (removals.empty()) return;
    std::vector<PlanItem*> items;
    juce::Array<juce::var> list;
    for (auto& r : removals) {
        if (stopRequested.load()) { set(r.id, ItemStatus::cancelled); continue; }
        auto* o = new juce::DynamicObject();
        o->setProperty("id", r.id); o->setProperty("name", r.name); o->setProperty("appid", r.appid);
        juce::Array<juce::var> f; for (auto& x : r.files) f.add(x);
        o->setProperty("files", f);
        list.add(juce::var(o));
        for (auto& it : plan.items) if (it.item.id == r.id) items.push_back(&it);
    }
    removals.clear();
    if (list.isEmpty()) return;
    const juce::File dir = workFolder(), status = dir.getChildFile("status.txt"), jobs = dir.getChildFile("jobs.json");
    dir.createDirectory();
    status.replaceWithText({});
    auto* root = new juce::DynamicObject();
    root->setProperty("status", status.getFullPathName());
    root->setProperty("remove", list);
    jobs.replaceWithText(juce::JSON::toString(juce::var(root)));
    const bool refused = !runSelfElevated(jobs, [&] { readStatusFile(status, items); });
    for (auto* it : items) {
        const auto s = get(it->item.id);
        if (s.phase == ItemStatus::done) { removeRecord(it->item.id); set(it->item.id, ItemStatus::done, 1.0, "Removed"); }
        else if (s.phase != ItemStatus::failed)
            set(it->item.id, refused ? ItemStatus::cancelled : ItemStatus::failed, 0, refused ? "Cancelled" : "Couldn't be removed (see the log)");
    }
}
#else
void Runner::runRemovals(const juce::var&, const std::function<void(const juce::String&)>&) {}
void Runner::removeElevated() {}
#endif

void Runner::uninstallItem(PlanItem& it) {
    const juce::String id = it.item.id;
    set(id, ItemStatus::installing, 1.0);
    { std::lock_guard<std::mutex> l(mu); cur = "Removing " + it.item.name + ellipsis; }
    juce::Array<juce::File> targets;
    const Record rec = readRecord(id);
#if JUCE_WINDOWS
    // the program's own uninstaller comes first: it also takes out its entry in the Apps list and its shortcuts
    if (id == "reaper" && reaperIsRunning()) { set(id, ItemStatus::failed, 1.0, "REAPER is open. Quit it, then try again."); return; }
    Removal later;
    later.id = id;
    bool byItself = false;
    if (it.isKnown) later.appid = it.known.appid;
    else if (!it.item.isFiles() && !it.item.detectId.startsWithIgnoreCase("extension "))
        later.name = it.item.detectId.startsWithIgnoreCase("plugin ") ? it.item.detectId.fromFirstOccurrenceOf("plugin ", false, true).trim() : it.item.detectId;
    if (later.appid.isNotEmpty() || later.name.isNotEmpty())
        if (const auto e = findUninstaller(later.appid, later.name, false); e.command.isNotEmpty()) byItself = runUninstaller(id, e);
#endif
    if (it.isKnown) {
        if (it.known.plugin) {
            for (bool user : { true, false })
                for (auto& [fmt, dir] : pluginFolders(user))
                    if (it.known.formats.count(fmt)) targets.add(dir.getChildFile(it.known.bundle + pluginExtension(fmt)));
        } else if (it.known.file.isNotEmpty()) targets.add(expandPath(it.known.file));
    }
    for (auto& f : rec.files) targets.addIfNotAlreadyThere(juce::File(f));
    // (2026-12-08, version 0.1.3 beta: so that removing Place it, Shape it, Kilohearts and TDR Nova also takes their
    // plug-ins; Assembler knows no file names for them)
    // another vendor's plug-ins (hint "plugin Place it"): every plug-in file with that name in the usual folders
    if (!it.isKnown && !it.item.isFiles() && it.item.detectId.startsWithIgnoreCase("plugin "))
    {
        const juce::String hint = it.item.detectId.fromFirstOccurrenceOf("plugin ", false, true);
        for (auto& f : pluginsByName(hint)) targets.addIfNotAlreadyThere(f);
        // (AAX: none on install, removed on uninstall - since 2026-12-08, version 0.1.4 beta)
        for (auto& f : aaxByName(hint)) targets.addIfNotAlreadyThere(f);   // (Pro Tools versions come out too)
    }
    // Why (2026-12-21, ReaPack wish): an extension put into UserPlugins by someone else (by hand, by ReaPack itself or by
    // SWS's own installer) has no record from Assembler; removing it then did nothing. Hint "extension reaper_reapack":
    // the extension files with that name in UserPlugins come out too (only .dylib / .dll; ReaPack's own folder with the
    // student's package list stays).
    if (!it.isKnown && !it.item.isFiles() && it.item.detectId.startsWithIgnoreCase("extension ")) {
        const juce::String prefix = it.item.detectId.fromFirstOccurrenceOf("extension ", false, true).trim();
        if (prefix.isNotEmpty())
            for (auto& f : reaperFolder().getChildFile("UserPlugins").findChildFiles(juce::File::findFiles, false, prefix + "*"))
                if (f.hasFileExtension("dylib;dll")) targets.addIfNotAlreadyThere(f);
    }
    // Kilohearts: its plug-ins sit in their own folder inside the plug-in folders (the installer app itself is handled below)
    if (!it.isKnown && it.item.id == "kilohearts")
        for (bool user : { true, false })
            for (auto& [fmt, dir] : pluginFolders(user)) {
                juce::ignoreUnused(fmt);
                const juce::File kh = dir.getChildFile("Kilohearts");
                if (kh.isDirectory()) targets.addIfNotAlreadyThere(kh);
            }
#if JUCE_WINDOWS
    if (!it.isKnown && it.item.id == "kilohearts") targets.addIfNotAlreadyThere(kiloheartsCopy());   // (put there by keepKilohearts)
#endif
    juce::StringArray adminPaths;
#if JUCE_MAC
    if (!it.isKnown && !it.item.isFiles() && it.item.detectId.isNotEmpty()) {
        const bool looksLikeId = it.item.detectId.containsChar('.') && !it.item.detectId.endsWithIgnoreCase(".app") && !it.item.detectId.containsChar(' ');
        if (looksLikeId) for (auto& p : receiptBundles(it.item.detectId)) targets.addIfNotAlreadyThere(juce::File(p));
        else {
            juce::String n = it.item.detectId; if (!n.endsWithIgnoreCase(".app")) n << ".app";
            for (auto base : { juce::File("/Applications"), juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Applications") })
                if (base.getChildFile(n).exists()) targets.addIfNotAlreadyThere(base.getChildFile(n));
        }
    }
#endif
    int removed = 0, left = 0;
    for (auto& f : targets) {
        if (!f.exists()) continue;
        // apps go to the Trash (the student can still get them back), everything else is deleted
        bool ok = f.hasFileExtension("app") ? f.moveToTrash() : removeNow(f);
        if (!ok) ok = removeNow(f);
        if (ok) { removed++; logLine(id + ": removed " + f.getFullPathName()); }
        else { left++; adminPaths.add(f.getFullPathName()); }
    }
#if JUCE_MAC
    if (!adminPaths.isEmpty()) {
        if (removeAsAdmin(adminPaths)) { removed += adminPaths.size(); left = 0; }
        else if (stopRequested.load()) { set(id, ItemStatus::cancelled); return; }
    }
#endif
    // Bernd's shortcuts: the lines Assembler wrote come out of reaper-kb.ini again
    if (!rec.kbLines.isEmpty()) {
        const juce::File kb = reaperKb();
        if (kb.existsAsFile()) {
            juce::StringArray written;
            kb.replaceWithText(mergeKeymap(kb.loadFileAsString(), {}, true, rec.kbLines, written), false, false, "\n");
        }
    }
#if JUCE_WINDOWS
    if (byItself) removed++;
    // the rest needs administrator rights: collected, so that Windows asks only once (removeElevated)
    const bool elevated = (later.appid.isNotEmpty() || later.name.isNotEmpty()) && findUninstaller(later.appid, later.name, true).command.isNotEmpty();
    bool allowed = true;
    for (auto& p : adminPaths) allowed = allowed && mayRemoveAsAdmin(juce::File(p));
    if (elevated || (left > 0 && allowed)) {
        later.files = adminPaths;
        removals.push_back(later);
        set(id, ItemStatus::waiting);
        return;
    }
#endif
    if (left > 0) {
#if JUCE_WINDOWS
        set(id, ItemStatus::failed, 1.0, "Some files couldn't be removed. Quit REAPER, then try again.");
#else
        set(id, ItemStatus::failed, 1.0, "Some files couldn't be removed. Details are in the log.");
#endif
        return;
    }
    if (removed == 0 && !it.isKnown && it.item.detectId.isNotEmpty() && !it.item.isFiles()) {
#if JUCE_WINDOWS
        set(id, ItemStatus::failed, 1.0, "Remove it in Windows Settings, Apps.");
        return;
#endif
    }
    removeRecord(id);
    set(id, ItemStatus::done, 1.0, removed > 0 ? juce::String("Removed") : juce::String("Nothing to remove"));
}

// Why (2026-12-08, version 0.1.6 beta): before, the student had to import the package in REAPER by hand.
// ---- REAPER configuration (.ReaperConfigZip): put straight into REAPER's folder, so nobody has to import it -------------

namespace {
bool reaperIsRunning() {
    juce::ChildProcess pr;
#if JUCE_MAC
    if (!pr.start(juce::StringArray { "/usr/bin/pgrep", "-x", "REAPER" })) return false;
    pr.readAllProcessOutput(); pr.waitForProcessToFinish(5000);
    return pr.getExitCode() == 0;
#elif JUCE_WINDOWS
    if (!pr.start(juce::StringArray { "tasklist", "/FI", "IMAGENAME eq reaper.exe", "/NH" })) return false;
    const auto out = pr.readAllProcessOutput(); pr.waitForProcessToFinish(5000);
    return out.containsIgnoreCase("reaper.exe");
#else
    return false;
#endif
}

} // namespace

// ---- Bernd's files ----------------------------------------------------------------------------------------------------

void Runner::installFiles(PlanItem& it, const juce::File& dir) {
    const juce::String id = it.item.id;
    set(id, ItemStatus::installing, 1.0);
    { std::lock_guard<std::mutex> l(mu); cur = "Copying " + it.item.name + ellipsis; }
    Record rec = readRecord(id);
    Record next;
    next.rev = it.item.rev;
    next.version = "r" + juce::String(it.item.rev);
    next.kbLines = rec.kbLines;
    next.reapackLists = rec.reapackLists;
    next.stamp = it.remote.stamp;   // files on Bernd's server: what they were when Assembler copied them
    const juce::File sub = dir.getChildFile(id);
    juce::String problem, note;
    bool kbSet = false;   // (an item with a config package and a shortcut file: the lines of both are remembered)
    int k = 0;
    for (auto& f : it.item.files) {
        const juce::File src = sub.getChildFile(juce::String(k++) + "_" + f.name);
        const juce::File folder = resolveTarget(f.target);
        if (folder == juce::File()) { problem = f.name + ": the folder isn't allowed"; logLine(id + ": " + problem + " (" + f.target + ")"); continue; }
        if (!folder.createDirectory()) { problem = f.name + ": the folder can't be made"; continue; }
        if (f.name.endsWithIgnoreCase(".ReaperConfigZip")) {
            if (reaperIsRunning()) { problem = "Quit REAPER first, then try again."; continue; }
            const juce::File rf = reaperFolder();
            const juce::File backup = plan.backupDir == juce::File() ? juce::File() : plan.backupDir.getChildFile("REAPER config files from " + juce::Time::getCurrentTime().formatted("%Y-%m-%d"));
            // (2026-12-13, PR #1: the package's reaper-kb.ini is merged like Bernd's shortcut files, so "keep my own shortcuts"
            // works for it too; before, it replaced the student's whole shortcut file)
            // (2026-12-21, ReaPack lists: the lists Bernd's admin put in last time are his to change there, so the package
            // doesn't touch them; see the filter in applyConfigZip)
            const ConfigResult cr = applyConfigZip(src, rf, backup, dir.getChildFile(id + "-config"), plan.keepOwnKeys, rec.kbLines,
                                                   rec.reapackLists, readRecord("reapack").reapackLists);
            if (cr.problem.isNotEmpty()) { problem = cr.problem; continue; }
            // remembered, so the row shows "Up to date" next time (the files themselves stay when the item is removed).
            // Why (2026-12-13, PR #1, bug): without this record the row stayed "Not installed", and Install again
            // overwrote reaper.ini every time.
            next.configs.add(f.name);
            if (cr.kbMerged) { if (kbSet) next.kbLines.mergeArray(cr.kbWritten); else next.kbLines = cr.kbWritten; kbSet = true; }
            if (cr.rpMerged) next.reapackLists = cr.rpWritten;
            logLine(id + ": " + juce::String(cr.taken) + " configuration files put into " + rf.getFullPathName() + (backup.isDirectory() ? " (your old ones: " + backup.getFullPathName() + ")" : ""));
            for (auto& x : cr.leftOut) logLine(id + ": left out, the path is too long for Windows: " + x);
            if (const int n = cr.leftOut.size(); n > 0) note = juce::String(n) + (n == 1 ? " script" : " scripts") + " left out: the name is too long for Windows";
            continue;
        }
        if (f.mode == "unzip") {
            // a ZIP from Bernd: unpacked into the folder (JUCE keeps every entry inside it)
            juce::ZipFile z(src);
            if (z.getNumEntries() == 0 || !z.uncompressTo(folder, true).wasOk()) { problem = f.name + ": can't be unpacked"; continue; }
            for (int e = 0; e < z.getNumEntries() && e < 2000; e++)
                if (auto* en = z.getEntry(e); en != nullptr && !en->filename.endsWith("/"))
                    next.files.add(folder.getChildFile(en->filename).getFullPathName());
            logLine(id + ": " + f.name + " unpacked into " + folder.getFullPathName());
            continue;
        }
        const juce::File dst = folder.getChildFile(f.name);
        if (f.mode == "add" && dst.exists()) { next.files.add(dst.getFullPathName()); continue; }   // the student's copy stays
        // replace (and merge): the student's old file is kept next to it, when it was different
        if (dst.existsAsFile() && !dst.hasIdenticalContentTo(src) && !rec.files.contains(dst.getFullPathName())) {
            const juce::File bak = dst.getSiblingFile(dst.getFileNameWithoutExtension() + " (before Assembler " + juce::Time::getCurrentTime().formatted("%Y-%m-%d") + ")" + dst.getFileExtension());
            if (!bak.exists()) dst.copyFileTo(bak);
        }
        if (!src.copyFileTo(dst)) { problem = f.name + ": can't be copied"; logLine(id + ": " + problem + " -> " + dst.getFullPathName()); continue; }
        next.files.add(dst.getFullPathName());
        logLine(id + ": " + f.name + " -> " + dst.getFullPathName());
        // merge: Bernd's shortcuts go into reaper-kb.ini too, so REAPER uses them right away
        if (f.mode == "merge") {
            const juce::File kb = reaperKb();
            if (!kb.getParentDirectory().isDirectory()) continue;   // (no REAPER yet: the file in KeyMaps is enough)
            juce::StringArray written;
            const juce::String merged = mergeKeymap(kb.loadFileAsString(), src.loadFileAsString(), plan.keepOwnKeys, rec.kbLines, written);
            if (kb.replaceWithText(merged, false, false, "\n")) {
                if (kbSet) next.kbLines.mergeArray(written); else next.kbLines = written;
                kbSet = true;
            }
            else problem = "reaper-kb.ini can't be written";
        }
    }
    // (2026-12-22: the reason goes into the log too; before, the log only had it in its first line)
    if (problem.isNotEmpty()) { logLine(id + ": " + problem); set(id, ItemStatus::failed, 1.0, problem); return; }
    writeRecord(id, next);
    set(id, ItemStatus::done, 1.0, note);
}

// ---- REAPER extensions (.dylib / .dll): into REAPER's UserPlugins folder ---------------------------------------------

void Runner::installExtension(PlanItem& it, const juce::File& dir) {
    const juce::String id = it.item.id;
    set(id, ItemStatus::installing, 1.0);
    const juce::File src = dir.getChildFile(downloadName(it));
    const juce::File folder = reaperFolder().getChildFile("UserPlugins");
    const juce::File dst = folder.getChildFile(extensionName(it));
    if (!folder.createDirectory() || !src.copyFileTo(dst)) {
        set(id, ItemStatus::failed, 1.0, "Can't be copied into REAPER's UserPlugins folder. Quit REAPER and try again.");
        return;
    }
    logLine(id + ": -> " + dst.getFullPathName());
    Record r = readRecord(id);
    r.files = { dst.getFullPathName() };
    // Why (2026-12-21, Bernd's decision "Beides: Paket plus Listen"): with ReaPack come Bernd's ReaPack lists from his admin,
    // so ReaPack knows where the course scripts come from and can keep them up to date. The student's own lists stay.
    // (Lists Bernd took out of his admin since the last time are taken out again; nothing written when he has none.)
    if (id == "reapack" && (!it.item.reapackLists.empty() || !r.reapackLists.isEmpty())) {
        const juce::File ini = reapackIni();
        juce::StringArray written;
        const juce::String text = mergeReaPackIni(ini.loadFileAsString(), it.item.reapackLists, r.reapackLists, written);
        if (ini.replaceWithText(text, false, false, "\n")) {
            r.reapackLists = written;
            logLine(id + ": " + juce::String(written.size()) + " ReaPack lists in " + ini.getFullPathName());
        } else logLine(id + ": can't write " + ini.getFullPathName());
    }
    writeRecord(id, r);
    set(id, ItemStatus::done, 1.0, "Restart REAPER to load it");
}

// (2026-12-21, Bernd's decision) installSwsMac is gone: SWS no longer comes as a disk image but as one plain extension
// file from the ReaTeam Extensions list, copied by installExtension like ReaPack (see fetchSws in Manifest.cpp).

void Runner::remember(const PlanItem& it) {
    Record r = readRecord(it.item.id);
    r.version = it.item.source == "url" && it.item.detect != "manual" ? juce::String() : it.remote.version;
    juce::String s;
    { std::lock_guard<std::mutex> l(mu); if (stamps.count(it.item.id)) s = stamps[it.item.id]; }
    // the stamp the window compares with is the one from asking the server (HEAD); the download's own is the fallback
    r.stamp = it.remote.stamp.isNotEmpty() ? it.remote.stamp : s;
    writeRecord(it.item.id, r);
}

// The status file the installer script (macOS) or the elevated copy of Assembler (Windows) writes, one line per step:
//   start <id> | ok <id> | fail <id> <reason>
void Runner::readStatusFile(const juce::File& f, const std::vector<PlanItem*>& items) {
    for (auto& line : juce::StringArray::fromLines(f.loadFileAsString())) {
        const juce::String word = line.upToFirstOccurrenceOf(" ", false, false);
        const juce::String rest = line.fromFirstOccurrenceOf(" ", false, false);
        const juce::String id = rest.upToFirstOccurrenceOf(" ", false, false);
        if (!plainId(id)) continue;
        const PlanItem* item = nullptr;
        for (auto* it : items) if (it->item.id == id) item = it;
        if (item == nullptr) continue;
        const ItemStatus now = get(id);
        if (word == "start" && now.phase == ItemStatus::waiting) {
            set(id, ItemStatus::installing, 1.0);
            std::lock_guard<std::mutex> l(mu); cur = (plan.uninstall ? "Removing " : "Installing ") + item->item.name + ellipsis;
        }
        else if (word == "ok" && now.phase != ItemStatus::done) set(id, ItemStatus::done, 1.0);
        else if (word == "fail" && now.phase != ItemStatus::failed) {
            const juce::String why = rest.fromFirstOccurrenceOf(" ", false, false);
            set(id, ItemStatus::failed, 0.0, why == "mount" ? "The download couldn't be opened"
                                           : why == "missing" ? "No installer or app found in the download"
                                           : why == "unpack" ? "The zip couldn't be unpacked"
                                           : why == "remove" ? "Couldn't be removed. Quit REAPER, then try again."
                                           : "The installer stopped with an error (see the log)");
        }
    }
}

// ---- macOS: the install script (built on every system, so the Linux test can check it) ----------------------------

// The choices file for `installer -applyChoiceChangesXML`: the choices collector_tools.json names for the tool (its formats
// and "always"), on or off. Careful (found 2026-12-13, PR #3): a choice that isn't listed here keeps the installer's own
// default. That is how Macs got Alfred's Enhance models up to Alfred 0.54 (see kOldEnhanceFiles).
static bool writeChoices(const PlanItem& it, const juce::File& f) {
    juce::String x = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                     "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                     "<plist version=\"1.0\"><array>\n";
    for (auto& c : it.choices)
        x << "<dict><key>attributeSetting</key><integer>" << (it.on.contains(c) ? 1 : 0) << "</integer>"
          << "<key>choiceAttribute</key><string>selected</string>"
          << "<key>choiceIdentifier</key><string>" << c << "</string></dict>\n";   // (ids: a-z, 0-9, dash only)
    x << "</array></plist>\n";
    return f.replaceWithText(x, false, false, "\n");
}

// the shell lines that mount disk image "$1" at folder "$2" (read-only). A disk image with a license agreement (REAPER's
// has one) can't be mounted without someone answering it, and answering by script isn't reliable on every macOS. So the
// first try gets no answer at all; when it fails, a plain copy of the image without the agreement is made next to the
// mount folder and mounted instead (the way Homebrew does it). Every step that fails is written to the log.
// Why (2026-12-14, PR #4, bug): a REAPER update on Bernd's Mac failed with "The download couldn't be opened". The old
// script piped `yes` into hdiutil to answer the agreement and hid hdiutil's messages (-quiet), so the log said nothing.
// First released in version 0.1.13 beta.
static const char* kMountDmg =
    "mount_dmg() {\n"
    "  if /usr/bin/hdiutil attach -nobrowse -noautoopen -noverify -readonly -mountpoint \"$2\" \"$1\" < /dev/null >> \"$L\" 2>&1; then return 0; fi\n"
    "  echo \"hdiutil: $1 can't be mounted as it is (license agreement?), trying a copy without it\" >> \"$L\"\n"
    "  C=\"$2.cdr\"; /bin/rm -f \"$C\"\n"
    "  if ! /usr/bin/hdiutil convert -quiet -format UDTO -o \"$C\" \"$1\" < /dev/null >> \"$L\" 2>&1; then\n"
    "    echo \"hdiutil: $1 can't be read (damaged download?)\" >> \"$L\"; /bin/rm -f \"$C\"; return 1\n"
    "  fi\n"
    "  if /usr/bin/hdiutil attach -nobrowse -noautoopen -noverify -readonly -mountpoint \"$2\" \"$C\" < /dev/null >> \"$L\" 2>&1; then return 0; fi\n"
    "  echo \"hdiutil: the copy of $1 can't be mounted either\" >> \"$L\"; /bin/rm -f \"$C\"; return 1\n"
    "}\n";

// the shell lines that install whatever is in folder "$1": the first package (not an uninstaller), else the first app
static const char* kInstallFrom =
    "install_from() {\n"
    "  P=$(/usr/bin/find \"$1\" -maxdepth 3 -name '*.pkg' ! -iname '*uninstall*' 2>/dev/null | /usr/bin/head -n 1)\n"
    "  if [ -n \"$P\" ]; then /usr/sbin/installer -pkg \"$P\" -target / >> \"$L\" 2>&1; return $?; fi\n"
    "  A=$(/usr/bin/find \"$1\" -maxdepth 3 -name '*.app' -prune ! -iname '*uninstall*' 2>/dev/null | /usr/bin/head -n 1)\n"
    "  if [ -n \"$A\" ]; then\n"
    "    N=$(/usr/bin/basename \"$A\")\n"
    "    /bin/rm -rf \"/Applications/$N\"\n"
    "    /usr/bin/ditto \"$A\" \"/Applications/$N\" >> \"$L\" 2>&1; return $?\n"
    "  fi\n"
    "  return 99\n"
    "}\n";

juce::String macInstallScript(const std::vector<PlanItem*>& items, const juce::File& dir, const juce::File& status, const juce::File& log) {
    juce::String sh;
    sh << "#!/bin/sh\n"
       << "# Written by Assembler (HTL Spengergasse): installs what you picked, one after the other.\n"
       << "# Runs once, with administrator rights, then this folder is deleted.\n"
       << "S=" << shellQuote(status.getFullPathName()) << "\n"
       << "L=" << shellQuote(log.getFullPathName()) << "\n"
       << kMountDmg
       << kInstallFrom;
    for (auto* it : items) {
        const juce::String id = it->item.id;   // (a-z, 0-9, dash: safe inside the echo lines below)
        const juce::String file = shellQuote(dir.getChildFile(downloadName(*it)).getFullPathName());
        const juce::String type = it->isKnown ? juce::String("dmg") : it->item.installType;
        // no Pro Tools (AAX) plug-ins: those a setup puts in the Avid folder are removed again, older ones stay
        juce::String aaxGlob;
        if (!it->isKnown && it->item.detectId.startsWithIgnoreCase("plugin ")) {
            juce::StringArray words;
            words.addTokens(it->item.detectId.fromFirstOccurrenceOf("plugin ", false, true), " ", "");
            for (auto& w : words) { juce::String o; for (auto c : w) if (juce::CharacterFunctions::isLetterOrDigit(c) && c < 128) o += c; if (o.isNotEmpty()) aaxGlob << "*" << o; }
            if (aaxGlob.isNotEmpty()) aaxGlob << "*.aaxplugin";
        }
        sh << "\n# ---- " << id << "\n"
           << "echo \"start " << id << "\" >> \"$S\"\n";
        if (aaxGlob.isNotEmpty())
            sh << "AX=\"/Library/Application Support/Avid/Audio/Plug-Ins\"; AB=$(/usr/bin/mktemp /tmp/ada-aax.XXXXXX)\n"
               << "/usr/bin/find \"$AX\" -maxdepth 1 -iname '" << aaxGlob << "' > \"$AB\" 2>/dev/null\n";
        if (type == "pkg") {
            sh << "if /usr/sbin/installer -pkg " << file << " -target / >> \"$L\" 2>&1; then echo \"ok " << id << "\" >> \"$S\"; "
               << "else echo \"fail " << id << " installer\" >> \"$S\"; fi\n";
        } else if (type == "dmg") {
            juce::String choices, run;
            if (it->isKnown) {
                const juce::String pkg = shellQuote(it->known.pkg);
                if (!it->choices.isEmpty()) {
                    const juce::File cf = dir.getChildFile(id + "-choices.plist");
                    if (writeChoices(*it, cf)) choices = " -applyChoiceChangesXML " + shellQuote(cf.getFullPathName());
                }
                run << "  if [ ! -e \"$M\"/" << pkg << " ]; then\n"
                    << "    echo \"fail " << id << " missing\" >> \"$S\"\n"
                    << "  elif /usr/sbin/installer -pkg \"$M\"/" << pkg << " -target /" << choices << " >> \"$L\" 2>&1; then\n"
                    << "    echo \"ok " << id << "\" >> \"$S\"\n";
                if (dropsOldEnhance(*it)) {
                    // Alfred 0.55 or newer: the old Enhance models (Restore, Sidon) go, and macOS forgets their packages.
                    // Assembler looks first: what Alfred's own installer already removed is left alone, and the log says so.
                    run << "    D=\"/Library/Application Support/dmajorsound/Alfred\"; N=0\n";
                    for (auto* f : kOldEnhanceFiles)
                        run << "    if [ -e \"$D/" << f << "\" ]; then /bin/rm -f \"$D/" << f << "\"; N=$((N+1)); "
                            << "echo \"Alfred: removed old " << f << "\" >> \"$L\"; fi\n";
                    for (auto* r : { "restore", "sidon" })
                        run << "    if /usr/sbin/pkgutil --pkg-info com.dmajorsound.alfred." << r << " >/dev/null 2>&1; then "
                            << "/usr/sbin/pkgutil --forget com.dmajorsound.alfred." << r << " >/dev/null 2>&1; N=$((N+1)); fi\n";
                    run << "    [ $N -eq 0 ] && echo \"Alfred: no old Enhance models left (Alfred's installer removed them, or they were never there)\" >> \"$L\"\n";
                }
                run << "  else\n"
                    << "    echo \"fail " << id << " installer\" >> \"$S\"\n"
                    << "  fi\n";
            } else {
                run << "  install_from \"$M\"; R=$?\n"
                    << "  if [ $R -eq 0 ]; then echo \"ok " << id << "\" >> \"$S\"; elif [ $R -eq 99 ]; then echo \"fail " << id << " missing\" >> \"$S\"; "
                    << "else echo \"fail " << id << " installer\" >> \"$S\"; fi\n";
            }
            // (mount_dmg also copes with a disk image that has a license agreement, like REAPER's)
            sh << "M=$(/usr/bin/mktemp -d /tmp/ada-mount.XXXXXX)\n"
               << "if [ -z \"$M\" ]; then\n"
               << "  echo \"fail " << id << " mount\" >> \"$S\"\n"
               << "elif mount_dmg " << file << " \"$M\"; then\n"
               << run
               << "  /usr/bin/hdiutil detach -quiet \"$M\" >/dev/null 2>&1 || /usr/bin/hdiutil detach -force -quiet \"$M\" >/dev/null 2>&1\n"
               << "  rmdir \"$M\" 2>/dev/null; /bin/rm -f \"$M.cdr\"\n"
               << "else\n"
               << "  rmdir \"$M\" 2>/dev/null\n"
               << "  echo \"fail " << id << " mount\" >> \"$S\"\n"
               << "fi\n";
        } else if (type == "zip") {
            sh << "X=$(/usr/bin/mktemp -d /tmp/ada-unzip.XXXXXX)\n"
               << "if [ -n \"$X\" ] && /usr/bin/ditto -x -k " << file << " \"$X\" >> \"$L\" 2>&1; then\n"
               << "  install_from \"$X\"; R=$?\n"
               << "  if [ $R -eq 0 ]; then echo \"ok " << id << "\" >> \"$S\"; elif [ $R -eq 99 ]; then echo \"fail " << id << " missing\" >> \"$S\"; "
               << "else echo \"fail " << id << " installer\" >> \"$S\"; fi\n"
               << "else\n"
               << "  echo \"fail " << id << " unpack\" >> \"$S\"\n"
               << "fi\n"
               << "[ -n \"$X\" ] && /bin/rm -rf \"$X\"\n";
        } else {
            sh << "echo \"fail " << id << " installer\" >> \"$S\"\n";
        }
        if (aaxGlob.isNotEmpty())
            sh << "/usr/bin/find \"$AX\" -maxdepth 1 -iname '" << aaxGlob << "' 2>/dev/null | while IFS= read -r X; do /usr/bin/grep -qxF \"$X\" \"$AB\" || /bin/rm -rf \"$X\"; done\n"
               << "/bin/rm -f \"$AB\"\n";
    }
    sh << "\n/usr/bin/killall -9 AudioComponentRegistrar >/dev/null 2>&1\n"   // hosts read the Audio Unit list again
       << "echo \"end\" >> \"$S\"\nexit 0\n";
    return sh;
}

#if JUCE_MAC
// ---- macOS: one script, one password --------------------------------------------------------------------------------
void Runner::installAll(const std::vector<PlanItem*>& items, const juce::File& dir) {
    const juce::File status = dir.getChildFile("status.txt"), script = dir.getChildFile("install.sh");
    status.replaceWithText({});
    const juce::File log = logFile();
    log.getParentDirectory().createDirectory();
    // Everything in the script that isn't Assembler's own text is quoted (shellQuote) and was checked before:
    // ids (a-z, 0-9, dash), package names of the dmajorsound tools, Assembler's own file paths.
    const juce::String sh = macInstallScript(items, dir, status, log);
    if (!script.replaceWithText(sh, false, false, "\n")) { for (auto* it : items) set(it->item.id, ItemStatus::failed, 0, "Assembler can't write to its cache folder"); return; }
    logLine("install script: " + script.getFullPathName());
    const juce::String path = script.getFullPathName().replace("\\", "\\\\").replace("\"", "\\\"");
    const juce::String as = "do shell script \"/bin/sh \" & quoted form of \"" + path + "\" with administrator privileges "
                            "with prompt \"Assembler wants to install what you picked. Quit your DAW first.\"";
    juce::ChildProcess p;
    if (!p.start(juce::StringArray { "/usr/bin/osascript", "-e", as }, juce::ChildProcess::wantStdErr | juce::ChildProcess::wantStdOut)) {
        for (auto* it : items) set(it->item.id, ItemStatus::failed, 0, "The installer couldn't be started");
        return;
    }
    juce::MemoryOutputStream out;
    while (p.isRunning()) {
        char buf[512];
        const int got = p.readProcessOutput(buf, (int)sizeof(buf));
        if (got > 0) out.write(buf, (size_t)got);
        readStatusFile(status, items);
        juce::Thread::sleep(150);
    }
    for (;;) { char buf[512]; const int got = p.readProcessOutput(buf, (int)sizeof(buf)); if (got <= 0) break; out.write(buf, (size_t)got); }
    readStatusFile(status, items);
    const juce::String said = out.toString();
    const bool refused = said.contains("-128") || said.containsIgnoreCase("User canceled");
    if (said.isNotEmpty()) logLine("osascript: " + said.trim());
    for (auto* it : items) {
        const auto s = get(it->item.id);
        if (s.phase != ItemStatus::done && s.phase != ItemStatus::failed && s.phase != ItemStatus::cancelled)
            set(it->item.id, refused ? ItemStatus::cancelled : ItemStatus::failed, 0, refused ? "Cancelled" : "The installer didn't finish (see the log)");
    }
}

#elif JUCE_WINDOWS
// ---- Windows: the setups; those that need administrator rights through one elevated copy of Assembler ----------------------
static juce::StringArray setupArgs(const PlanItem& it) {
    juce::StringArray a;
    if (it.isKnown) {
        a.addArray({ "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/SP-" });
        if (!it.on.isEmpty()) a.add("/COMPONENTS=" + it.on.joinIntoString(","));
    } else a.addTokens(it.item.winArgs, " ", "");
    a.removeEmptyStrings();
    return a;
}

// runs one program and waits for it (setups: up to 20 minutes); returns its exit code, -1 when it couldn't start
static int runAndWait(const juce::String& exe, const juce::StringArray& args) {
    juce::StringArray cmd; cmd.add(exe); cmd.addArray(args);
    juce::ChildProcess p;
    if (!p.start(cmd, 0)) return -1;
    if (!p.waitForProcessToFinish(20 * 60 * 1000)) { p.kill(); return -2; }
    return (int)p.getExitCode();
}

static juce::File msiexec() { return juce::File::getSpecialLocation(juce::File::windowsSystemDirectory).getChildFile("msiexec.exe"); }

// msiexec /i <file> /qn /norestart: a .msi without any window
static int runMsi(const juce::File& msi) {
    juce::StringArray a;
    a.add("/i"); a.add(msi.getFullPathName()); a.add("/qn"); a.add("/norestart");
    return runAndWait(msiexec().getFullPathName(), a);
}

// a zip: unpacked next to it; the setup inside (a .msi, or an .exe called setup / install, else the first .exe)
static juce::File setupInZip(const juce::File& zip, const juce::File& into) {
    juce::ZipFile z(zip);
    if (z.getNumEntries() == 0 || !z.uncompressTo(into, true).wasOk()) return {};
    juce::File exe, msi, named;
    for (const auto& e : juce::RangedDirectoryIterator(into, true, "*", juce::File::findFiles)) {
        const juce::File f = e.getFile();
        int depth = 0;
        const juce::String rel = f.getRelativePathFrom(into);
        for (int i = 0; i < rel.length(); i++) if (rel[i] == '\\' || rel[i] == '/') depth++;
        if (depth > 1) continue;   // (the top two levels only)
        const juce::String n = f.getFileName().toLowerCase();
        if (n.contains("uninstall")) continue;
        if (n.endsWith(".msi") && msi == juce::File()) msi = f;
        if (n.endsWith(".exe")) { if (exe == juce::File()) exe = f; if ((n.contains("setup") || n.contains("install")) && named == juce::File()) named = f; }
    }
    return msi != juce::File() ? msi : named != juce::File() ? named : exe;
}

void Runner::installAll(const std::vector<PlanItem*>& items, const juce::File& dir) {
    const juce::File status = dir.getChildFile("status.txt"), jobs = dir.getChildFile("jobs.json");
    status.replaceWithText({});
    juce::Array<juce::var> list;
    std::vector<std::pair<PlanItem*, juce::File>> mine;
    for (auto* it : items) {
        juce::File setup = dir.getChildFile(downloadName(*it));
        if (!it->isKnown && it->item.installType == "zip") {
            setup = setupInZip(setup, dir.getChildFile(it->item.id + "-unzipped"));
            if (setup == juce::File()) { set(it->item.id, ItemStatus::failed, 0, "No setup found in the zip"); continue; }
        }
        const bool admin = it->isKnown ? it->known.admin : it->item.admin;
        if (!admin) { mine.push_back({ it, setup }); continue; }
        auto* o = new juce::DynamicObject();
        o->setProperty("id", it->item.id);
        o->setProperty("file", setup.getFullPathName());
        juce::Array<juce::var> a;
        for (auto& s : setupArgs(*it)) a.add(s);
        o->setProperty("args", a);
        if (!it->isKnown) { o->setProperty("version", it->remote.version); o->setProperty("detect", it->item.detectId); }
        if (dropsOldEnhance(*it)) o->setProperty("dropEnhance", true);
        if (!it->isKnown && it->item.detectId.startsWithIgnoreCase("plugin "))
            o->setProperty("noAax", it->item.detectId.fromFirstOccurrenceOf("plugin ", false, true));
        list.add(juce::var(o));
    }
    bool refused = false;
    if (!list.isEmpty()) {
        auto* root = new juce::DynamicObject();
        root->setProperty("status", status.getFullPathName());
        root->setProperty("jobs", list);
        jobs.replaceWithText(juce::JSON::toString(juce::var(root)));
        refused = !runSelfElevated(jobs, [&] { readStatusFile(status, items); });
    }
    // setups without administrator rights: Assembler runs them itself
    for (auto& [it, setup] : mine) {
        if (stopRequested.load()) { set(it->item.id, ItemStatus::cancelled); continue; }
        set(it->item.id, ItemStatus::installing, 1.0);
        { std::lock_guard<std::mutex> l(mu); cur = "Installing " + it->item.name + ellipsis; }
        int rc;
        if (setup.hasFileExtension("msi")) rc = runMsi(setup);
        else rc = runAndWait(setup.getFullPathName(), setupArgs(*it));
        logLine(it->item.id + ": setup ended with " + juce::String(rc));
        set(it->item.id, success(rc) ? ItemStatus::done : ItemStatus::failed, 1.0, success(rc) ? juce::String() : "The setup stopped with an error (" + juce::String(rc) + ")");
    }
    for (auto* it : items) {
        const auto s = get(it->item.id);
        if (s.phase == ItemStatus::waiting || s.phase == ItemStatus::installing)
            set(it->item.id, refused ? ItemStatus::cancelled : ItemStatus::failed, 0, refused ? "Cancelled" : "The setup didn't finish (see the log)");
    }
}

int Runner::runElevatedJobs(const juce::File& jobFile) {
    const juce::var root = juce::JSON::parse(jobFile.loadFileAsString());
    const juce::File status(root["status"].toString());
    const juce::File folder = jobFile.getParentDirectory();
    // only what Assembler itself put there: the status file and setups inside the job file's folder
    if (status.getParentDirectory() != folder || folder.getFileName() != "run") return 2;
    const auto step = [&status](const juce::String& s) { status.appendText(s + "\n"); };
    runRemovals(root, step);   // (a run either removes or installs)
    if (auto* jobs = root["jobs"].getArray())
        for (auto& j : *jobs) {
            const juce::String id = j["id"].toString();
            if (!plainId(id)) continue;
            step("start " + id);
            const juce::File f(j["file"].toString());
            if (!f.isAChildOf(folder) || !(f.hasFileExtension("exe") || f.hasFileExtension("msi")) || !f.existsAsFile()) { step("fail " + id + " missing"); continue; }
            juce::StringArray args;
            if (auto* a = j["args"].getArray()) for (auto& x : *a) if (x.toString().startsWith("/") || x.toString().startsWith("-")) args.add(x.toString());
            // no Pro Tools (AAX) plug-ins: those the setup adds are removed again, older ones stay
            const juce::String noAax = j["noAax"].toString();
            const juce::Array<juce::File> aaxBefore = noAax.isNotEmpty() ? aaxByName(noAax) : juce::Array<juce::File>();
            const int rc = f.hasFileExtension("msi") ? runMsi(f) : runAndWait(f.getFullPathName(), args);
            if (noAax.isNotEmpty())
                for (auto& x : aaxByName(noAax)) if (!aaxBefore.contains(x)) x.deleteRecursively();
            logLine(id + ": setup ended with " + juce::String(rc));
            // the code alone says it failed: look at what is installed now (up to 30 seconds, in case it is still being entered)
            bool worked = success(rc);
            if (!worked && id == "reaper") {
                ItemDef look; look.id = id; look.detectId = j["detect"].toString();
                for (int i = 0; i < 30 && !worked; i++) {
                    if (i > 0) juce::Thread::sleep(1000);
                    const auto now = detectInstalled(look, nullptr);
                    worked = setupWorked(id, rc, j["version"].toString(), now.present ? now.version : juce::String());
                    if (rc != kCancelledCode) break;
                }
                logLine(id + (worked ? ": the wanted version is installed, so the setup worked" : ": the wanted version is not installed"));
            }
            // Alfred 0.55 or newer: the old Enhance models (Restore, Sidon) go (only these names, only in Alfred's folder)
            if (success(rc) && (bool)j["dropEnhance"]) {
                const juce::File d = juce::File::getSpecialLocation(juce::File::commonApplicationDataDirectory)
                                         .getChildFile("dmajorsound").getChildFile("Alfred");
                // Assembler looks first: what Alfred's own setup already removed is left alone, and the log says so
                int removed = 0;
                for (auto* name : kOldEnhanceFiles) {
                    const juce::File f = d.getChildFile(name);
                    if (!f.existsAsFile()) continue;
                    if (f.deleteFile()) { removed++; logLine(id + ": removed old " + juce::String(name)); }
                    else logLine(id + ": couldn't remove old " + juce::String(name));
                }
                if (removed == 0) logLine(id + ": no old Enhance models left (Alfred's setup removed them, or they were never there)");
            }
            step((worked ? "ok " : "fail ") + id + (worked ? juce::String() : " installer"));
        }
    return 0;
}

#else
// ---- Linux: not shipped. Pretends to install, so the window can be tried out. ------------------------------------
void Runner::installAll(const std::vector<PlanItem*>& items, const juce::File&) {
    for (auto* it : items) { set(it->item.id, ItemStatus::installing, 1.0); juce::Thread::sleep(300); set(it->item.id, ItemStatus::done, 1.0); }
}
#endif

#if !JUCE_WINDOWS
int Runner::runElevatedJobs(const juce::File&) { return 2; }
#endif

} // namespace ada

// See Reaper.h.
#include "Reaper.h"
#include "Util.h"
#include <map>

namespace ada {

juce::File reaperFolder() {
#if JUCE_MAC
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Application Support/REAPER");
#elif JUCE_WINDOWS
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("REAPER");
#else
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(".config/REAPER");
#endif
}

juce::File reaperKb() { return reaperFolder().getChildFile("reaper-kb.ini"); }

juce::File reaperLicenseFile() { return reaperFolder().getChildFile("reaper-license.rk"); }

bool reaperLicensed() {
    const juce::File f = reaperLicenseFile();
    return f.existsAsFile() && f.getSize() > 0;
}

juce::String writeReaperLicense(const juce::String& pasted) {
    // the key as REAPER wrote it into the mail: line breaks kept, the spaces and empty lines around it dropped
    const juce::String key = pasted.replace("\r\n", "\n").replaceCharacter('\r', '\n').trim();
    // Rationale (2026-12-21, request): Cockos doesn't describe the key's format, so Assembler doesn't judge it. It only
    // stops what can't be a key: nothing, a few letters (a mistake while pasting) or a whole document.
    if (key.isEmpty()) return "Please paste your license key first.";
    if (key.length() < 20) return "This is too short for a REAPER license key. Please copy the whole key.";
    if (key.length() > 8000) return "This is much longer than a REAPER license key. Please copy only the key.";
    const juce::File rf = reaperFolder();
    if (!rf.isDirectory() && !rf.createDirectory()) return "Assembler can't create REAPER's settings folder. Open REAPER once, then try again.";
    const juce::File f = reaperLicenseFile();
    if (f.existsAsFile() && f.loadFileAsString().trim() == key) return {};
    if (f.existsAsFile()) {
        const juce::File old = rf.getChildFile("reaper-license.rk.old");
        old.deleteFile();
        f.copyFileTo(old);
    }
    if (!f.replaceWithText(key + "\n", false, false, "\n")) return "Assembler can't write the license file. Please enter the key in REAPER instead.";
    return {};
}

juce::File resolveTarget(const juce::String& target) {
    juce::String t = target.trim();
    if (t.isEmpty() || t.contains("..")) return {};
    juce::File f;
    if (t.startsWith("{REAPER}")) {
        juce::String rest = t.substring(8).replaceCharacter('\\', '/');
        while (rest.startsWith("/")) rest = rest.substring(1);
        f = rest.isEmpty() ? reaperFolder() : reaperFolder().getChildFile(rest);
    } else if (t.startsWith("~/") || t.startsWithIgnoreCase("%APPDATA%\\")) {
        f = expandPath(t);
    } else if (t.startsWithIgnoreCase("%USERPROFILE%\\")) {
        f = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(t.substring(14).replaceCharacter('\\', '/'));
    } else if (juce::File::isAbsolutePath(t)) {
        f = juce::File(t);
    } else return {};
    const juce::File home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    if (!f.isAChildOf(home) && f != reaperFolder()) return {};
    return f;
}

// ---- backup -----------------------------------------------------------------------------------------------------------

juce::File backupReaperSettings(juce::String& error, const juce::File& folder) {
    if (folder == juce::File()) { error = "no backup folder"; return {}; }
    const juce::File rf = reaperFolder();
    if (!rf.isDirectory()) { error = "REAPER's folder isn't there yet"; return {}; }
    juce::ZipFile::Builder zip;
    int n = 0;
    juce::int64 bytes = 0;
    for (auto* name : { "reaper.ini", "reaper-kb.ini", "reaper-menu.ini", "reaper-mouse.ini", "reaper-extstate.ini",
                        "reaper-screensets.ini", "reaper-fxtags.ini", "reaper-fxfolders.ini" }) {
        const juce::File f = rf.getChildFile(name);
        if (f.existsAsFile()) { zip.addFile(f, 9, name); n++; bytes += f.getSize(); }
    }
    for (auto* dir : { "KeyMaps", "MenuSets", "Scripts", "ColorThemes" }) {
        const juce::File d = rf.getChildFile(dir);
        if (!d.isDirectory()) continue;
        for (const auto& e : juce::RangedDirectoryIterator(d, true, "*", juce::File::findFiles)) {
            const juce::File f = e.getFile();
            if (f.getSize() > 50 * 1024 * 1024 || bytes > 500LL * 1024 * 1024) continue;   // (no huge files)
            zip.addFile(f, 9, f.getRelativePathFrom(rf).replaceCharacter('\\', '/'));
            n++; bytes += f.getSize();
        }
    }
    if (n == 0) { error = "nothing to back up"; return {}; }
    const juce::File out = folder.getChildFile("REAPER settings " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S") + ".zip");
    out.getParentDirectory().createDirectory();
    juce::FileOutputStream os(out);
    if (!os.openedOk() || !zip.writeToStream(os, nullptr)) { error = "the backup can't be written"; out.deleteFile(); return {}; }
    os.flush();
    logLine("REAPER settings backed up: " + out.getFullPathName() + " (" + juce::String(n) + " files)");
    return out;
}

// ---- merging shortcuts ----------------------------------------------------------------------------------------------

// What a line in reaper-kb.ini is about: lines about the same thing replace each other
//   KEY <modifiers> <key> <action> <section>   -> "KEY <modifiers> <key> <section>"
//   SCR <flags> <section> <id> ...              -> "SCR <section> <id>"
//   ACT <flags> <section> "<id>" ...            -> "ACT <section> <id>"
static juce::String lineKey(const juce::String& line) {
    const auto tok = juce::StringArray::fromTokens(line.trim(), " \t", "\"");
    if (tok.size() >= 5 && tok[0] == "KEY") return "KEY " + tok[1] + " " + tok[2] + " " + tok[4];
    if (tok.size() >= 4 && (tok[0] == "SCR" || tok[0] == "ACT")) return tok[0] + " " + tok[2] + " " + tok[3].unquoted();
    return "LINE " + line.trim();
}

juce::String mergeKeymap(const juce::String& existing, const juce::String& incoming, bool keepOwn,
                         const juce::StringArray& previous, juce::StringArray& written) {
    juce::StringArray out, in;
    for (auto& l : juce::StringArray::fromLines(existing)) if (l.trim().isNotEmpty()) out.add(l.trimEnd());
    for (auto& l : juce::StringArray::fromLines(incoming)) if (l.trim().isNotEmpty()) in.add(l.trimEnd());
    std::map<juce::String, juce::String> newByKey;
    for (auto& l : in) newByKey[lineKey(l)] = l;

    // 1. lines Assembler wrote the last time and Bernd no longer has: out again
    for (int i = out.size(); --i >= 0;)
        if (previous.contains(out[i]) && !newByKey.count(lineKey(out[i]))) out.remove(i);

    // 2. Bernd's lines
    written.clear();
    for (auto& l : in) {
        const juce::String k = lineKey(l);
        int at = -1;
        for (int i = 0; i < out.size(); i++) if (lineKey(out[i]) == k) { at = i; break; }
        if (at < 0) { out.add(l); written.add(l); continue; }
        if (out[at] == l) { written.add(l); continue; }
        const bool studentsOwn = !previous.contains(out[at]);
        if (keepOwn && studentsOwn && l.startsWith("KEY")) continue;   // the student's own shortcut stays
        out.set(at, l);
        written.add(l);
    }
    return out.joinIntoString("\n") + "\n";
}

// ---- REAPER configuration packages (.ReaperConfigZip) --------------------------------------------------------------

// files that belong to the computer or to the person who made the package: never taken over
static bool configEntrySkipped(const juce::String& name) {
    if (name.endsWith("/") || name.contains("/")) return false;   // sub folders (Scripts, KeyMaps, ...) are taken
    const auto n = name.toLowerCase();
    static const char* parts[] = { "plugins", "vstshells", "-bc.ini", "reaper-clap-", "wndpos", "midihw", "recentfx", "pinstates",
                                   "hwoutfx", "configzip-info", "extstate", "license" };
    for (auto* x : parts) if (n.contains(x)) return true;
    return false;
}

// reaper.ini without the maker's own folders, recent files and audio device
static juce::String cleanedReaperIni(const juce::String& text, const juce::String& reaperDir) {
    juce::StringArray keep;
    for (auto& raw : juce::StringArray::fromLines(text)) {
        const juce::String l = raw.replace("{REAPER}", reaperDir);   // paths inside REAPER's own folder are made for this computer
        const auto lower = l.toLowerCase();
        const bool own = (l.contains("/Users/") && !l.contains(reaperDir)) || l.contains("/Volumes/") || (l.contains(":\\") && !l.contains(reaperDir)) || lower.startsWith("alias_")
                         || lower.contains("devnew=") || lower.startsWith("lastproject=") || lower.startsWith("projecttab")
                         || lower.startsWith("recent") || lower.startsWith("lastrenderpath");
        if (!own) keep.add(l);
    }
    return keep.joinIntoString("\n") + "\n";
}

ConfigResult applyConfigZip(const juce::File& zipFile, const juce::File& rf, const juce::File& backup, const juce::File& work,
                            bool keepOwnKeys, const juce::StringArray& previousKb) {
    ConfigResult r;
    juce::ZipFile z(zipFile);
    if (z.getNumEntries() == 0 || !rf.createDirectory()) { r.problem = zipFile.getFileName() + ": can't be opened"; return r; }
    const juce::File tmp = work.getChildFile("config-unpacked");
    tmp.deleteRecursively();
    tmp.createDirectory();
    for (int e = 0; e < z.getNumEntries(); e++) {
        auto* en = z.getEntry(e);
        if (en == nullptr || en->filename.endsWith("/") || configEntrySkipped(en->filename)) continue;
        const juce::File dst = rf.getChildFile(en->filename);
        if (dst.existsAsFile() && backup != juce::File()) {   // what the student had stays safe in the backup folder the student picked
            const juce::File b = backup.getChildFile(en->filename);
            if (b.getParentDirectory().createDirectory() && !b.exists()) dst.copyFileTo(b);
        }
        const bool ini = en->filename == "reaper.ini", kb = en->filename == "reaper-kb.ini";
        if (ini || kb) {
            if (!z.uncompressEntry(e, tmp, true).wasOk()) { r.problem = en->filename + " can't be unpacked"; break; }
            const juce::String text = tmp.getChildFile(en->filename).loadFileAsString();
            juce::String result;
            if (ini) result = cleanedReaperIni(text, rf.getFullPathName());
            else {
                // the package's shortcuts are merged: the student's own shortcuts stay when they asked for that
                result = mergeKeymap(dst.loadFileAsString(), text, keepOwnKeys, previousKb, r.kbWritten);
                r.kbMerged = true;
            }
            if (!dst.replaceWithText(result, false, false, "\n")) { r.problem = en->filename + " can't be written"; break; }
        } else if (!z.uncompressEntry(e, rf, true).wasOk()) { r.problem = en->filename + ": can't be written"; break; }
        r.taken++;
    }
    tmp.deleteRecursively();
    return r;
}

} // namespace ada

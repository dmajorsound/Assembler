// See Reaper.h.
#include "Reaper.h"
#include "Util.h"
#include <map>
#include <set>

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

    // Why the maps (2026-12-22, from Bernd's log: 17 seconds for each shortcut file on his Windows laptop): for every one of
    // Bernd's many lines, the whole file used to be read again to find the line it replaces. Now each line's key is
    // worked out once and looked up. The result is the same, line for line.
    std::set<juce::String> before;
    for (auto& l : previous) before.insert(l);

    // 1. lines Assembler wrote the last time and Bernd no longer has: out again
    juce::StringArray kept;
    std::map<juce::String, int> placeOf;   // what a line is about -> the first line about it
    for (auto& l : out) {
        const juce::String k = lineKey(l);
        if (before.count(l) && !newByKey.count(k)) continue;
        placeOf.emplace(k, kept.size());
        kept.add(l);
    }
    out.swapWith(kept);

    // 2. Bernd's lines
    written.clear();
    for (auto& l : in) {
        const auto place = placeOf.emplace(lineKey(l), out.size());
        if (place.second) { out.add(l); written.add(l); continue; }   // (nothing about it yet)
        const int at = place.first->second;
        if (out[at] == l) { written.add(l); continue; }
        const bool studentsOwn = !before.count(out[at]);
        if (keepOwn && studentsOwn && l.startsWith("KEY")) continue;   // the student's own shortcut stays
        out.set(at, l);
        written.add(l);
    }
    return out.joinIntoString("\n") + "\n";
}

// ---- ReaPack's package lists --------------------------------------------------------------------------------------------

juce::File reapackIni() { return reaperFolder().getChildFile("reapack.ini"); }

// ReaPack's own rules for a list's name and address (Remote::validateName / validateUrl in ReaPack's remote.cpp):
// a name that would be a bad file name, or a "|" that would break the line, is never written
static bool reapackNameOk(const juce::String& n) {
    return n.isNotEmpty() && n.length() <= 80 && !n.containsAnyOf("*\\:<>?/|\"[]=") && n.trim() == n && !n.endsWithChar('.')
           && !n.containsAnyOf("\r\n\t");
}
static bool reapackUrlOk(const juce::String& u) {
    return (u.startsWith("https://") || u.startsWith("http://")) && u.length() <= 400 && !u.containsAnyOf("|\r\n\t \"<>\\");
}

static juce::String reapackLine(const ReaPackList& l) {
    return l.name + "|" + l.url + "|" + (l.on ? "1" : "0") + "|" + (l.autoinstall ? "1" : "0");
}

// one list line: name|url|enabled|autoinstall (autoinstall 2 = ReaPack's own setting, which Bernd's package has on)
static bool parseReaPackLine(const juce::String& v, ReaPackList& out) {
    juce::StringArray p;
    p.addTokens(v, "|", "");
    if (p.size() < 2 || !reapackNameOk(p[0]) || !reapackUrlOk(p[1])) return false;
    out.name = p[0];
    out.url = p[1];
    out.on = p.size() < 3 || p[2].trim() != "0";
    out.autoinstall = p.size() < 4 || p[3].trim() != "0";
    return true;
}

std::vector<ReaPackList> readReaPackLists(const juce::String& ini) {
    std::map<int, ReaPackList> byIndex;
    bool in = false;
    for (auto& raw : juce::StringArray::fromLines(ini)) {
        const juce::String l = raw.trim();
        if (l.startsWithChar('[')) { in = l.equalsIgnoreCase("[remotes]"); continue; }
        if (!in || !l.startsWithIgnoreCase("remote")) continue;
        const juce::String key = l.upToFirstOccurrenceOf("=", false, false).substring(6);
        if (key.isEmpty() || !key.containsOnly("0123456789")) continue;
        ReaPackList r;
        if (parseReaPackLine(l.fromFirstOccurrenceOf("=", false, false), r)) byIndex[key.getIntValue()] = r;
    }
    std::vector<ReaPackList> out;
    for (auto& [k, v] : byIndex) out.push_back(v);   // in ReaPack's order (remote0, remote1, ... remote10)
    return out;
}

juce::String mergeReaPackIni(const juce::String& current, const std::vector<ReaPackList>& lists, const juce::StringArray& previous,
                             juce::StringArray& written) {
    // the student's lists, then Bernd's put in
    std::vector<ReaPackList> out = readReaPackLists(current);
    const auto same = [](const ReaPackList& a, const ReaPackList& b) {
        return a.name.equalsIgnoreCase(b.name) || a.url.trimCharactersAtEnd("/") == b.url.trimCharactersAtEnd("/");
    };
    // lists Assembler put in the last time and Bernd took out of his: out again ("ReaPack" itself always stays)
    for (int i = (int)out.size(); --i >= 0;) {
        bool still = false;
        for (auto& b : lists) if (same(b, out[(size_t)i])) still = true;
        if (!still && previous.contains(out[(size_t)i].name, true) && !out[(size_t)i].name.equalsIgnoreCase("ReaPack"))
            out.erase(out.begin() + i);
    }
    written.clear();
    for (auto& b : lists) {
        if (!reapackNameOk(b.name) || !reapackUrlOk(b.url)) continue;
        // (a list of the student with Bernd's name or address is replaced, so no list is there twice)
        for (int i = (int)out.size(); --i >= 0;) if (same(b, out[(size_t)i])) out.erase(out.begin() + i);
        out.push_back(b);
        written.add(b.name);
    }

    // the text again: every section as it was, [remotes] written new
    juce::StringArray lines = juce::StringArray::fromLines(current);
    while (lines.size() > 0 && lines[lines.size() - 1].trim().isEmpty()) lines.remove(lines.size() - 1);
    juce::StringArray res;
    bool in = false, done = false, hasGeneral = false;
    const auto remotesBlock = [&] {
        res.add("[remotes]");
        for (size_t i = 0; i < out.size(); i++) res.add("remote" + juce::String((int)i) + "=" + reapackLine(out[i]));
        res.add("size=" + juce::String((int)out.size()));
        done = true;
    };
    for (auto& raw : lines) {
        const juce::String l = raw.trim();
        if (l.startsWithChar('[')) {
            in = l.equalsIgnoreCase("[remotes]");
            if (l.equalsIgnoreCase("[general]")) hasGeneral = true;
            if (in) { if (!done) remotesBlock(); continue; }
        }
        if (!in) res.add(raw);
    }
    if (!hasGeneral) {
        // (a new file: ReaPack's settings as in Bernd's package; version=4 = ReaPack 1.2's settings, no first-start window)
        juce::StringArray head { "[general]", "version=4", "", "[install]", "autoinstall=1", "prereleases=0", "promptobsolete=1", "" };
        for (int i = head.size(); --i >= 0;) res.insert(0, head[i]);
        while (res.size() > 0 && res[res.size() - 1].trim().isEmpty()) res.remove(res.size() - 1);
    }
    if (!done) { if (res.size() > 0 && res[res.size() - 1].trim().isNotEmpty()) res.add(""); remotesBlock(); }
    return res.joinIntoString("\n") + "\n";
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

// Why (2026-12-22, bug, Bernd's log "triode_Subtract 1db ... can't be written"): Windows allows 259 characters for a file's
// whole path and 247 for a folder's. Four ReaTeam scripts in Bernd's package are longer, and the first one stopped the
// whole package half way. Now such files are left out and named in the log, everything else goes in. Rejected: writing them
// anyway with Windows' long path form, because REAPER may not be able to open them.
bool tooLongForWindows(const juce::String& folder, const juce::String& name) {
    const juce::String full = folder + "/" + name;
    return full.length() > 259 || full.upToLastOccurrenceOf("/", false, false).length() > 247;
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
                            bool keepOwnKeys, const juce::StringArray& previousKb, const juce::StringArray& previousRp,
                            const juce::StringArray& rpFromAdmin) {
    ConfigResult r;
    juce::ZipFile z(zipFile);
    if (z.getNumEntries() == 0 || !rf.createDirectory()) { r.problem = zipFile.getFileName() + ": can't be opened"; return r; }
    const juce::File tmp = work.getChildFile("config-unpacked");
    tmp.deleteRecursively();
    tmp.createDirectory();
    for (int e = 0; e < z.getNumEntries(); e++) {
        auto* en = z.getEntry(e);
        if (en == nullptr || en->filename.endsWith("/") || configEntrySkipped(en->filename)) continue;
#if JUCE_WINDOWS
        if (tooLongForWindows(rf.getFullPathName(), en->filename)) { r.leftOut.add(en->filename); continue; }
#endif
        const juce::File dst = rf.getChildFile(en->filename);
        if (dst.existsAsFile() && backup != juce::File()) {   // what the student had stays safe in the backup folder the student picked
            const juce::File b = backup.getChildFile(en->filename);
            if (b.getParentDirectory().createDirectory() && !b.exists()) dst.copyFileTo(b);
        }
        const bool ini = en->filename == "reaper.ini", kb = en->filename == "reaper-kb.ini", rp = en->filename == "reapack.ini";
        if (ini || kb || rp) {
            if (!z.uncompressEntry(e, tmp, true).wasOk()) { r.problem = en->filename + " can't be unpacked"; break; }
            const juce::String text = tmp.getChildFile(en->filename).loadFileAsString();
            juce::String result;
            if (ini) result = cleanedReaperIni(text, rf.getFullPathName());
            else if (rp) {
                // Why (2026-12-21, Bernd's decision "Beides: Paket plus Listen"): only the package's lists go in, the student's
                // own lists and ReaPack settings stay. A student without ReaPack settings gets the package's settings.
                const juce::String base = dst.existsAsFile() ? dst.loadFileAsString() : text;
                std::vector<ReaPackList> pkg;
                for (auto& l : readReaPackLists(text)) if (!rpFromAdmin.contains(l.name, true)) pkg.push_back(l);
                result = mergeReaPackIni(base, pkg, previousRp, r.rpWritten);
                r.rpMerged = true;
            } else {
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

// ---- is REAPER open? ---------------------------------------------------------------------------------------------------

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

} // namespace ada

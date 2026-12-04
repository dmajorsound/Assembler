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

juce::File backupReaperSettings(juce::String& error) {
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
    const juce::File out = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Assembler Backups")
                               .getChildFile("REAPER settings " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H-%M-%S") + ".zip");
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

} // namespace ada

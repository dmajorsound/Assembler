// What Assembler copies itself (see Runner.h): Bernd's files, REAPER extensions, the Kilohearts Installer on Windows.
#include "Runner.h"
#include "Reaper.h"
#include "Util.h"

namespace ada {

// ---- Bernd's files ----------------------------------------------------------------------------------------------------

void Runner::installFiles(PlanItem& it, const juce::File& dir) {
    const juce::String id = it.item.id;
    set(id, ItemStatus::installing, 1.0);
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
            // a REAPER configuration: put straight into REAPER's folder, so nobody has to import it
            // Why (2026-12-08, version 0.1.6 beta): before, the student had to import the package in REAPER by hand.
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
// file from the ReaTeam Extensions list, copied by installExtension like ReaPack (see fetchSws in Newest.cpp).

#if JUCE_WINDOWS
// Why (2026-12-22, bug, Bernd's log "kilohearts: setup ended with 2"): the Windows file from Kilohearts is no setup, it is
// the Kilohearts Installer app itself. Assembler ran it like a setup: it waited until the student closed the window (and
// would have ended it after 20 minutes) and then called that an error. Now the app is kept on the computer, and Assembler
// opens it at the end of the run (see runFinished), the same way as on the Mac. Rejected: running it with "--quiet
// install", because the plug-ins need the student's own Kilohearts account.
bool Runner::keepKilohearts(const juce::File& download) {
    const juce::File to = kiloheartsCopy();
    return download.existsAsFile() && to.getParentDirectory().createDirectory().wasOk() && download.copyFileTo(to);
}
#endif

} // namespace ada

// The installers of a run (see Runner.h): silently, with one question for administrator rights.
#include "Runner.h"
#include "MacScript.h"
#include "WinSetup.h"
#include "Util.h"

namespace ada {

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
        if (const auto name = it->item.pluginHint(); !it->isKnown && name.isNotEmpty()) o->setProperty("noAax", name);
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
        int rc;
        if (setup.hasFileExtension("msi")) rc = runMsi(setup);
        else rc = runAndWait(setup.getFullPathName(), setupArgs(*it));
        logLine(it->item.id + ": setup ended with " + juce::String(rc));
        set(it->item.id, setupSucceeded(rc) ? ItemStatus::done : ItemStatus::failed, 1.0, setupSucceeded(rc) ? juce::String() : "The setup stopped with an error (" + juce::String(rc) + ")");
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
            bool worked = setupSucceeded(rc);
            if (!worked && id == "reaper") {
                ItemDef look; look.id = id; look.detectId = j["detect"].toString();
                for (int i = 0; i < 30 && !worked; i++) {
                    if (i > 0) juce::Thread::sleep(1000);
                    const auto now = detectInstalled(look, nullptr);
                    worked = setupWorked(id, rc, j["version"].toString(), now.present ? now.version : juce::String());
                    if (rc != kSetupCancelled) break;
                }
                logLine(id + (worked ? ": the wanted version is installed, so the setup worked" : ": the wanted version is not installed"));
            }
            // Alfred 0.55 or newer: the old Enhance models (Restore, Sidon) go (only these names, only in Alfred's folder)
            if (setupSucceeded(rc) && (bool)j["dropEnhance"]) {
                const juce::File d = juce::File::getSpecialLocation(juce::File::commonApplicationDataDirectory)
                                         .getChildFile("dmajorsound").getChildFile("Alfred");
                // Assembler looks first: what Alfred's own setup already removed is left alone, and the log says so
                int removed = 0;
                for (auto& name : oldEnhanceFiles()) {
                    const juce::File f = d.getChildFile(name);
                    if (!f.existsAsFile()) continue;
                    if (f.deleteFile()) { removed++; logLine(id + ": removed old " + name); }
                    else logLine(id + ": couldn't remove old " + name);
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

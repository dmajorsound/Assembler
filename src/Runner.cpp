// See Runner.h. The run itself: what comes after what, the downloads, and what the window gets to know about it.
#include "Runner.h"
#include "Net.h"
#include "Reaper.h"
#include "Util.h"
#include <juce_cryptography/juce_cryptography.h>

namespace ada {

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
    }
    stopRequested = false;
    running = true;
    startThread(juce::Thread::Priority::normal);
}

void Runner::cancel() { stopRequested = true; }

std::map<juce::String, ItemStatus> Runner::status() const { std::lock_guard<std::mutex> l(mu); return st; }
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
    if (plan.backup) backUp();
    if (plan.uninstall) removeAll(); else installPicked(dir);
    running = false;
    triggerAsyncUpdate();
}

// still to do? (An item can be cancelled before its turn: without a backup, or because the student pressed Cancel.)
bool Runner::isDue(const PlanItem& it) {
    if (get(it.item.id).phase == ItemStatus::cancelled) return false;
    if (stopRequested.load()) set(it.item.id, ItemStatus::cancelled);
    return !stopRequested.load();
}

void Runner::backUp() {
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

// taking things off: no downloads, one item after the other, everything of the student's own stays
void Runner::removeAll() {
    for (auto& it : plan.items) if (isDue(it)) uninstallItem(it);
    removeElevated();
}

void Runner::installPicked(const juce::File& dir) {
    // 1. downloads, one after the other (their progress shows in the rows)
    std::vector<PlanItem*> ready;
    for (auto& it : plan.items) if (isDue(it) && fetchItem(it, dir)) ready.push_back(&it);

    // 2. what Assembler copies itself: Bernd's files, REAPER extensions
    // Why (2026-12-21, ReaPack lists): Bernd's files first, then the extensions, so the ReaPack lists from Bernd's admin
    // (put in by installExtension) always come after the lists of his config package and have the last word.
    for (auto* it : ready) if (it->item.isFiles() && isDue(*it)) installFiles(*it, dir);
    std::vector<PlanItem*> installers;
    for (auto* it : ready) if (!it->item.isFiles() && isDue(*it) && !installWithoutSetup(*it, dir)) installers.push_back(it);

    // 3. the installers, with administrator rights asked for once
    if (stopRequested.load()) for (auto* it : installers) set(it->item.id, ItemStatus::cancelled);
    else if (!installers.empty()) { triggerAsyncUpdate(); installAll(installers, dir); }

    // 4. what worked is remembered (versions, the file at the link)
    bool anyFailed = false;
    for (auto& it : plan.items) {
        const auto phase = get(it.item.id).phase;
        if (phase == ItemStatus::done && !it.item.isFiles()) remember(it);
        anyFailed = anyFailed || phase == ItemStatus::failed;
    }
    // when something failed the downloads stay (for support); the next run clears the folder
    if (anyFailed) logLine("kept the work folder for support: " + dir.getFullPathName());
    else dir.deleteRecursively();
}

// true = done with it (or it can't go on); false = it has a setup that still has to run
bool Runner::installWithoutSetup(PlanItem& it, const juce::File& dir) {
    if (!it.isKnown && it.item.isExtensionFile()) { installExtension(it, dir); return true; }
    // Why (2026-12-22, check of the whole app): REAPER's own setup won't go on while REAPER is open, it asks to close it
    // first. Assembler says so before the setup runs. The rest goes on.
    if (it.item.id == "reaper" && reaperIsRunning()) {
        logLine("reaper: not installed, REAPER is open");
        set(it.item.id, ItemStatus::failed, 0.0, "REAPER is open. Quit it, then try again.");
        return true;
    }
#if JUCE_WINDOWS
    if (it.item.id == "kilohearts" && it.item.installType == "exe") {
        const bool ok = keepKilohearts(dir.getChildFile(downloadName(it)));
        logLine(ok ? "kilohearts: installer app put into " + kiloheartsCopy().getFullPathName() : juce::String("kilohearts: couldn't copy the installer app"));
        set(it.item.id, ok ? ItemStatus::done : ItemStatus::failed, 1.0, ok ? juce::String() : "Couldn't copy it. Quit the Kilohearts Installer, then try again.");
        return true;
    }
#endif
    return false;
}

static bool sha256Matches(const juce::File& f, const juce::String& want) {
    if (want.isEmpty()) return true;
    juce::FileInputStream in(f);
    if (!in.openedOk()) return false;
    return juce::SHA256(in).toHexString().equalsIgnoreCase(want);
}

void Runner::showProgress(const juce::String& id, double progress) {
    { std::lock_guard<std::mutex> l(mu); st[id].progress = progress; }
    triggerAsyncUpdate();
}

// one download of an item; false = it didn't work, and the item says why
bool Runner::fetch(const juce::String& id, const juce::String& from, const juce::File& to,
                   const std::function<void(double)>& progress, juce::String* stamp) {
    const auto cancelled = [this] { return stopRequested.load() || threadShouldExit(); };
    juce::String err;
    if (download(from, to, progress, cancelled, err, stamp)) return true;
    logLine(id + ": download failed: " + err + " (" + from + ")");
    set(id, cancelled() ? ItemStatus::cancelled : ItemStatus::failed, 0.0, "Download failed: " + err);
    return false;
}

bool Runner::fetchItem(PlanItem& it, const juce::File& dir) {
    const juce::String id = it.item.id;
    set(id, ItemStatus::downloading, 0.0);
    if (it.item.isFiles()) { if (!fetchFiles(it, dir)) return false; }
    else {
        if (it.remote.asset.isEmpty()) { set(id, ItemStatus::failed, 0.0, "No download for this system"); return false; }
        const juce::File target = dir.getChildFile(downloadName(it));   // (a name Assembler chose: nothing from the network)
        if (!fetch(id, it.remote.asset, target, [this, id](double p) { showProgress(id, p); }, &stamps[id])) return false;
    }
    set(id, ItemStatus::waiting, 1.0, "Downloaded");
    return true;
}

// Bernd's files from the Assembler repository, checked against the checksum the admin page wrote
bool Runner::fetchFiles(PlanItem& it, const juce::File& dir) {
    const juce::String id = it.item.id;
    const juce::File sub = dir.getChildFile(id);
    sub.createDirectory();
    const auto weight = [](const FileDef& f) { return (double)juce::jmax((juce::int64)1, f.size); };
    double total = 0, done = 0;
    for (auto& f : it.item.files) total += weight(f);
    int k = 0;
    for (auto& f : it.item.files) {
        const juce::File target = sub.getChildFile(juce::String(k++) + "_" + f.name);
        const juce::String from = f.url.isNotEmpty() ? f.url : juce::String(kRaw) + f.path.replace(" ", "%20");
        const double part = weight(f);
        if (!fetch(id, from, target, [&](double p) { showProgress(id, juce::jlimit(0.0, 1.0, (done + juce::jmax(0.0, p) * part) / total)); })) return false;
        if (!sha256Matches(target, f.sha256)) {
            logLine(id + ": " + f.name + ": checksum doesn't match");
            set(id, ItemStatus::failed, 0.0, "A file arrived damaged. Try again.");
            return false;
        }
        done += part;
    }
    return true;
}

void Runner::remember(const PlanItem& it) {
    Record r = readRecord(it.item.id);
    r.version = it.item.source == "url" && it.item.detect != "manual" ? juce::String() : it.remote.version;
    // the stamp the window compares with is the one from asking the server (HEAD); the download's own is the fallback
    r.stamp = it.remote.stamp.isNotEmpty() ? it.remote.stamp : stamps[it.item.id];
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

} // namespace ada

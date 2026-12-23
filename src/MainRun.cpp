// See MainComponent.h: starts a run (install, update, uninstall), and what comes after it.
#include "MainComponent.h"
#include "Guides.h"
#include "Util.h"
#include <algorithm>

namespace ada {

// ---- starting a run ------------------------------------------------------------------------------------------------------

Plan MainComponent::makePlan(bool uninstall) const {
    Plan pl;
    pl.uninstall = uninstall;
    pl.keepOwnKeys = keepOwnKeys;
    for (auto i : picked()) {
        PlanItem p;
        p.item = itemAt(i);
        if (auto* r = remoteOf(p.item)) p.remote = *r;
        if (p.item.source == "url" && p.remote.asset.isEmpty()) p.remote.asset = p.item.link;
        if (p.item.source == "url" && p.item.detect == "manual" && p.remote.version.isEmpty()) p.remote.version = p.item.version;
        if (const KnownTool* k = snap.knownFor(p.item)) {
            p.known = *k;
            p.isKnown = true;
            bool anyFormat = false;
            for (auto& [format, choice] : k->formats) {
                p.choices.addIfNotAlreadyThere(choice);
                if (formats.count(format) > 0) { p.on.addIfNotAlreadyThere(choice); anyFormat = true; }
            }
            for (auto& choice : k->always) { p.choices.addIfNotAlreadyThere(choice); p.on.addIfNotAlreadyThere(choice); }
            if (!uninstall && k->plugin && !anyFormat) continue;   // (none of the picked formats exists for this plug-in here)
        }
        // (2026-12-22, Bernd's wish: the tick counts when removing too; before, removing always made a backup)
        pl.backup = pl.backup || (backupFirst && p.item.goesIntoReaper());
        pl.items.push_back(std::move(p));
    }
    return pl;
}

void MainComponent::startRun(bool uninstall) {
    if (testMode || runner.isRunning()) return;
    const Plan pl = makePlan(uninstall);
    if (pl.items.empty()) return;
    if (!pl.backup) { beginRun(pl, juce::File()); return; }
    // the student asked for a backup: they say where it goes (the folder used last time is
    // offered first). Without "Back up my REAPER settings first" ticked there is no backup and no question.
    // (asking for the folder: 2026-12-09, version 0.1.8 beta; no question without the tick: 2026-12-14, PR #10)
    const juce::File last(settings().getValue("backup.dir", ""));
    const juce::File start = last.isDirectory() ? last : juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    chooser = std::make_unique<juce::FileChooser>("Where should Assembler save your backup? (Pick a folder)", start, "");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                         [w = juce::WeakReference<MainComponent>(this), pl](const juce::FileChooser& fc) {
        if (w == nullptr) return;
        const auto f = fc.getResult();
        if (!f.isDirectory()) {
            // (2026-12-22, check of the whole app: before, it said "installed" also when removing)
            w->tell(pl.uninstall ? "Nothing was removed" : "Nothing was installed",
                    "Assembler needs a folder for your backup first. Please try again and pick one.");
            return;
        }
        settings().setValue("backup.dir", f.getFullPathName());
        settings().saveIfNeeded();
        w->beginRun(pl, f);
    });
}

// Why the plan comes along (2026-12-22, bug): it used to be made again here, after the student picked the backup folder.
// By then the "forced" mark of "Reinstall shortcuts" was gone, so with "Back up my REAPER settings first" ticked (the
// default) and up-to-date shortcuts nothing happened. Now the run is what the student clicked.
void MainComponent::beginRun(Plan pl, const juce::File& backupDir) {
    if (runner.isRunning()) return;
    pl.backupDir = backupDir;
    runQueue.clear();
    for (auto& p : pl.items) runQueue.push_back(p.item.id);
    runUninstall = pl.uninstall;
    foundKilohearts = false;
    khOpened = false;
    mode = running;
    sideScrollY = 0;
    runner.start(pl);
    runStatus = runner.status();
    statusNews = false;
    relayout();
}

// the button "Update shortcuts now" / "Reinstall shortcuts": only Bernd's shortcuts, also when they are up to date
void MainComponent::reinstallShortcuts() {
    if (mode != picking) return;
    const auto items = shortcutItems();
    ticked.clear();
    for (auto i : items) { ticked.insert(itemAt(i).id); forced.insert(itemAt(i).id); }
    scope = selScope;
    startRun(false);
    forced.clear();
}

// ---- after a run ---------------------------------------------------------------------------------------------------------

ItemStatus MainComponent::statusOf(const juce::String& id) const {
    const auto f = runStatus.find(id);
    return f == runStatus.end() ? ItemStatus() : f->second;
}

std::vector<FailedStep> MainComponent::failedSteps() const {
    std::vector<FailedStep> r;
    for (auto& id : runQueue) {
        const auto s = statusOf(id);
        const ItemDef* it = snap.item(id);
        if (s.phase == ItemStatus::failed) r.push_back({ id, it != nullptr ? it->name : id, s.note });
    }
    return r;
}

MainComponent::LeftToDo MainComponent::leftToDo() const {
    LeftToDo todo;
    // the Kilohearts Installer was opened after this run: its steps first, it is the window the student sees now
    // (2026-12-21, Bernd's wish; also after runs that didn't install Kilohearts, e.g. only updates)
    const ItemDef* opened = khOpened ? snap.item("kilohearts") : nullptr;
    if (opened != nullptr) todo.guided.push_back(opened);
    for (auto& id : runQueue) {
        const ItemDef* it = snap.item(id);
        if (it == nullptr || statusOf(id).phase != ItemStatus::done) continue;
        if (!runUninstall && it != opened && guideFor(id) != nullptr) todo.guided.push_back(it);
        // (a config package needs no steps here: since 2026-12-08, version 0.1.6 beta, Assembler puts it into REAPER itself.
        // The import steps from before were still in the code, unreachable; taken out 2026-12-23, Bernd's wish: tidy up)
        if (it->isPlugin()) todo.rescan = true;
        if (it->isPlugin() || it->goesIntoReaper()) todo.restart = true;   // (new plug-ins: REAPER finds them when it starts again)
    }
    return todo;
}

bool MainComponent::watchesKilohearts() const {
    const auto todo = leftToDo();
    return std::any_of(todo.guided.begin(), todo.guided.end(), [](const ItemDef* it) { return guideFor(it->id)->watch; });
}

void MainComponent::runFinished() {
    if (mode != running) return;
    statusNews = false;
    runStatus = runner.status();
    const bool allGood = failedSteps().empty();
    // Why (2026-12-21, Bernd's wish): the Kilohearts plug-ins can only be installed and updated in the Kilohearts
    // Installer, Assembler can't do it. So when the installer is on this computer, Assembler opens it after every run
    // that went through (updates or installs, also when Kilohearts itself wasn't in the run), and the "Almost done"
    // note shows the steps. Not after removing, and not after a run with errors: then the log and the fixes come first.
    khOpened = false;
    if (const ItemDef* kh = snap.item("kilohearts"); !runUninstall && allGood && kh != nullptr && kh->here && kh->visible)
        if (const auto app = kiloheartsInstaller(); app.exists()) khOpened = app.startAsProcess();
    mode = allGood && !leftToDo().nothing() ? after : finished;
    logHandled = false; savedLog = juce::File();
    logBlinks = mode == finished && seriousFailures(runStatus) > 0 ? 8 : 0;   // about 6 seconds, then the box stays still
    // what the students still have to do by hand: a note over the window, the list on the side is easy to overlook
    if (mode == after) showAfterNote();
    sideScrollY = 0;
    detect();
    juce::Timer::callAfterDelay(6000, [w = juce::WeakReference<MainComponent>(this)] { if (w != nullptr && !w->runner.isRunning()) w->detect(); });
    relayout();
}

void MainComponent::showAfterNote() {
    const auto todo = leftToDo();
    if (todo.nothing()) return;
    std::vector<NoteGroup> groups;
    for (auto* it : todo.guided) {
        const Guide& guide = *guideFor(it->id);
        groups.push_back({ guide.title, iconOf(it->id), guide.steps });
        // REAPER has its license already (from before, or entered in Assembler): no need to ask (2026-12-21, request)
        if (it->id == "reaper" && licenses.activated()) groups.back().steps.pop_back();
    }
    if (todo.restart) {
        Steps steps;
        if (runUninstall) steps.push_back({ "Restart *REAPER*", "Quit REAPER and open it again, so it stops using what you removed." });
        else steps.push_back({ "Restart *REAPER* to apply the changes", "Quit REAPER and open it again." });
        if (todo.rescan) steps.push_back({ runUninstall ? "Removed plug-ins still in the list after the restart?" : "Can't find the new plug-ins after the restart?",
                                           "Do a VST3 rescan. " + rescanPath() });
        groups.push_back({ "In REAPER", iconOf("reaper"), steps });
    }
    closeOver(noteLayer);
    noteLayer = std::make_unique<NoteLayer>(std::move(groups));
    noteLayer->onClose = [this] { closeOver(noteLayer); };
    showOver(*noteLayer);
}

// ---- the log after errors ---------------------------------------------------------------------------------------------

void MainComponent::saveLogAs() {
    chooser = std::make_unique<juce::FileChooser>("Save the Assembler log", logCopyName(), "*.txt");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                         [w = juce::WeakReference<MainComponent>(this)](const juce::FileChooser& fc) {
        if (w == nullptr || fc.getResult() == juce::File()) return;
        const auto f = fc.getResult().withFileExtension("txt");
        if (writeLogCopy(f, w->failedSteps())) { w->savedLog = f; w->logHandled = true; f.revealToUser(); }
        else w->tell("The log couldn't be saved", "Please pick another folder, for example your Desktop.", juce::MessageBoxIconType::WarningIcon);
        w->repaint();
    });
}

void MainComponent::mailLogToSupport() {
    // a mail link can't carry a file: Assembler saves the log on the desktop, shows it, and opens a prepared mail;
    // the student drags the file into the mail. The mail also carries the last lines of the log, in case they forget.
    // (2026-12-14, PR #5, version 0.1.14 beta)
    const auto failed = failedSteps();
    if (!savedLog.existsAsFile())
        if (const auto f = logCopyName(); writeLogCopy(f, failed)) savedLog = f;
    const bool saved = savedLog.existsAsFile();
    if (saved) savedLog.revealToUser();
    const bool opened = juce::URL(supportMailLink(failed, savedLog)).launchInDefaultBrowser();
    logHandled = true;
    repaint();
    const juce::String where = (saved ? "The log is saved on your Desktop:\n" + savedLog.getFileName() : "The log is here:\n" + logPlace()) + "\n\n";
    if (opened) tell("Please attach the log to the mail", where + "Your mail program opens with a mail to " + kSupport + ". Drag the log file into the mail, then send it.");
    else tell("Please send the log by mail", where + "Assembler couldn't open your mail program. Please write to " + kSupport + " and attach this file.");
}

} // namespace ada

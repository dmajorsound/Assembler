#pragma once
// The work behind the Install button: backs up REAPER's settings (when picked), downloads everything that was picked
// (from the vendors' links, from GitHub releases, Bernd's files from the Assembler repository), then installs it all, one item
// after the other.
//
//   Bernd's files and REAPER extensions   Assembler copies them itself, into the student's own folders (no password)
//   installers                            run silently, with administrator rights asked for once per run:
//     macOS:   one shell script (written by Assembler, see MacScript.cpp) runs all installers, started with
//              "do shell script ... with administrator privileges" - one password dialog
//     Windows: Assembler starts a second copy of itself with administrator rights ("runas", one UAC prompt) that runs the
//              setups that need them; setups that don't run without
//
// The code, one file for each job (2026-12-23, Bernd's wish "clean up the code"):
//   Runner.cpp         the order of the steps, downloads, status        RunnerFiles.cpp   what Assembler copies itself
//   RunnerSetups.cpp   the installers                                   RunnerRemove.cpp  taking things off again
//   MacScript.cpp      the script for the Mac                           WinSetup.cpp      setups and uninstallers on Windows
#include "Plan.h"
#include "Installed.h"

namespace ada {

class Runner : private juce::Thread, private juce::AsyncUpdater {
public:
    Runner();
    ~Runner() override;
    void start(const Plan& p);
    void cancel();                   // stops downloads; an installer that already runs finishes its item
    bool isRunning() const { return running.load(); }
    std::map<juce::String, ItemStatus> status() const;   // by item id, plus "backup"
    std::function<void()> onChange;  // message thread
    std::function<void()> onFinished;

    // Windows: the copy of Assembler started with administrator rights runs this and quits (see Main.cpp)
    static int runElevatedJobs(const juce::File& jobFile);

private:
    void run() override;
    void handleAsyncUpdate() override;
    void set(const juce::String& id, ItemStatus::Phase ph, double prog = 0.0, const juce::String& note = {});
    ItemStatus get(const juce::String& id) const;
    void showProgress(const juce::String& id, double progress);
    // the steps of a run
    void backUp();
    void removeAll();
    void installPicked(const juce::File& dir);
    bool isDue(const PlanItem& it);
    // downloads
    bool fetchItem(PlanItem& it, const juce::File& dir);
    bool fetchFiles(PlanItem& it, const juce::File& dir);
    bool fetch(const juce::String& id, const juce::String& from, const juce::File& to,
               const std::function<void(double)>& progress, juce::String* stamp = nullptr);
    // installing and removing
    bool installWithoutSetup(PlanItem& it, const juce::File& dir);
    void installFiles(PlanItem& it, const juce::File& dir);
    void installExtension(PlanItem& it, const juce::File& dir);
#if JUCE_WINDOWS
    static bool keepKilohearts(const juce::File& download);
#endif
    void readStatusFile(const juce::File& f, const std::vector<PlanItem*>& items);
    void installAll(const std::vector<PlanItem*>& items, const juce::File& dir);
    void uninstallItem(PlanItem& it);
    void removeElevated();           // Windows: what uninstallItem couldn't remove, with one question for permission
    static void runRemovals(const juce::var& root, const std::function<void(const juce::String&)>& step);
    struct Removal { juce::String id, name, appid; juce::StringArray files; };
    std::vector<Removal> removals;   // Windows: waiting for removeElevated
    void remember(const PlanItem& it);
    Plan plan;
    std::map<juce::String, juce::String> stamps;   // of the downloaded files, by item id (only the run itself uses it)
    mutable std::mutex mu;
    std::map<juce::String, ItemStatus> st;
    std::atomic<bool> running { false }, stopRequested { false };
};

} // namespace ada

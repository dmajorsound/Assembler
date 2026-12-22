#pragma once
// The work behind the Install button: backs up REAPER's settings (when picked), downloads everything that was picked
// (from the vendors' links, from GitHub releases, Bernd's files from the Assembler repository), then installs it all, one item
// after the other.
//
//   Bernd's files and REAPER extensions   Assembler copies them itself, into the student's own folders (no password)
//   installers                            run silently, with administrator rights asked for once per run:
//     macOS:   one shell script (written by Assembler, see Runner.cpp) runs all installers, started with
//              "do shell script ... with administrator privileges" - one password dialog
//     Windows: Assembler starts a second copy of itself with administrator rights ("runas", one UAC prompt) that runs the
//              setups that need them; setups that don't run without
#include "Manifest.h"
#include "Installed.h"

namespace ada {

struct PlanItem {
    ItemDef item;
    Remote remote;
    KnownTool known;                 // the dmajorsound tools: how Collector drives their installer
    bool isKnown = false;
    juce::StringArray on;            // known tools: the installer's choices to switch on (the picked formats)
    juce::StringArray choices;       // known tools: every choice the installer has
    InstalledInfo before;            // what was there before (for the record of Bernd's files)
};

struct Plan {
    std::vector<PlanItem> items;
    bool backup = false;             // back up REAPER's settings first
    juce::File backupDir;            // where the student wants the backups (asked before the run starts)
    bool keepOwnKeys = true;         // merging shortcuts keeps the student's own
    bool uninstall = false;          // take the items off this computer instead of installing them
};

struct ItemStatus {
    enum Phase { waiting, downloading, installing, done, failed, cancelled };
    Phase phase = waiting;
    double progress = 0.0;           // downloading: 0..1, -1 = size unknown
    juce::String note;               // failed: the reason; done: a short note ("Saved in the backup folder")
};

class Runner : private juce::Thread, private juce::AsyncUpdater {
public:
    Runner();
    ~Runner() override;
    void start(const Plan& p);
    void cancel();                   // stops downloads; an installer that already runs finishes its item
    bool isRunning() const { return running.load(); }
    std::map<juce::String, ItemStatus> status() const;   // by item id, plus "backup"
    juce::String current() const;    // "2 of 5 · Ahh! 1.4.0"
    std::function<void()> onChange;  // message thread
    std::function<void()> onFinished;

    // Windows: the copy of Assembler started with administrator rights runs this and quits (see Main.cpp)
    static int runElevatedJobs(const juce::File& jobFile);

private:
    void run() override;
    void handleAsyncUpdate() override;
    void set(const juce::String& id, ItemStatus::Phase ph, double prog = 0.0, const juce::String& note = {});
    ItemStatus get(const juce::String& id) const;
    bool fetchItem(PlanItem& it, const juce::File& dir);
    void installFiles(PlanItem& it, const juce::File& dir);
    void installExtension(PlanItem& it, const juce::File& dir);
    void readStatusFile(const juce::File& f, const std::vector<PlanItem*>& items);
    void installAll(const std::vector<PlanItem*>& items, const juce::File& dir);
    void uninstallItem(PlanItem& it);
    void removeElevated();           // Windows: what uninstallItem couldn't remove, with one question for permission
    static void runRemovals(const juce::var& root, const std::function<void(const juce::String&)>& step);
    struct Removal { juce::String id, name, appid; juce::StringArray files; };
    std::vector<Removal> removals;   // Windows: waiting for removeElevated
    void remember(const PlanItem& it);
    Plan plan;
    std::map<juce::String, juce::String> stamps;   // url items: the stamp of the downloaded file
    mutable std::mutex mu;
    std::map<juce::String, ItemStatus> st;
    juce::String cur;
    std::atomic<bool> running { false }, stopRequested { false };
};

// The file name Assembler gives an item's download ("<id>.dmg", "<id>.exe" ...)
juce::String downloadName(const PlanItem& it);
// The file name a REAPER extension gets in UserPlugins (the name from the link when it is a plain one)
juce::String extensionName(const PlanItem& it);

// macOS: the shell script that runs the picked installers (once, with administrator rights). Also writes the choices
// files of the dmajorsound tools into dir. (Built on every system, so the Linux test can check it.)
juce::String macInstallScript(const std::vector<PlanItem*>& items, const juce::File& dir, const juce::File& status, const juce::File& log);

// Alfred 0.55 or newer is installed: the old Enhance model files (Restore, Sidon) are deleted afterwards (see Runner.cpp)
bool dropsOldEnhance(const PlanItem& it);

// Windows: did a setup work? Its exit code, and for REAPER also what is on the computer afterwards (see Runner.cpp)
bool setupWorked(const juce::String& id, int exitCode, const juce::String& wanted, const juce::String& nowInstalled);

// Windows: how a program's own uninstaller runs without a window. The line from the Apps list -> program and arguments.
// kind: what the uninstaller was made with (looked up in the file): "nsis" or "". false = Assembler can't do it silently.
bool silentUninstall(const juce::String& command, const juce::String& kind, juce::String& exe, juce::StringArray& args);
// Windows: may the copy with administrator rights delete this? Only plug-ins (and Kilohearts' folder) in the plug-in folders.
bool mayRemoveAsAdmin(const juce::File& f);

// the folder Assembler downloads into
juce::File workFolder();

} // namespace ada

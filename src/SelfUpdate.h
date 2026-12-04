#pragma once
// Is there a newer Assembler? Asks GitHub once at start, in the background (same check as the update note in the tools).
// A click on the footer note downloads the new Assembler and puts it in place:
//   macOS:   the new Assembler.app replaces this one (when its folder can be written; otherwise the disk image opens),
//            then the new Assembler starts
//   Windows: the new setup runs on its own and starts Assembler again when it's done
#include <juce_gui_basics/juce_gui_basics.h>
#include <mutex>

namespace ada {

class SelfUpdate : private juce::Thread, private juce::AsyncUpdater {
public:
    SelfUpdate();
    ~SelfUpdate() override;
    enum State { asking, newerOut, upToDate, downloading, installing, failed, downloaded };
    State state() const { return st.load(); }
    juce::String tag() const;        // the newer release, e.g. "v1.1"
    juce::String page() const;       // its release page
    double progress() const;
    juce::String error() const;
    void install();                  // download and put in place (the click on the note); after downloadOnly(): puts the download in place
    void downloadOnly(const juce::File& folder);   // download into a folder and stop (install it later)
    juce::File downloadedFile() const;
    std::function<void()> onChange;  // message thread
    std::function<void()> onQuitForUpdate;   // the new Assembler is starting: this one should quit

private:
    void run() override;
    void handleAsyncUpdate() override;
    void check();
    void apply();
    std::atomic<State> st { asking };
    mutable std::mutex mu;
    juce::String tg, pg, asset, err;
    double prog = 0.0;
    bool wantInstall = false, quitNow = false, onlyDownload = false;
    juce::File onlyFolder, got;
};

} // namespace ada

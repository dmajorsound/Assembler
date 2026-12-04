#pragma once
// ADA's one window: Bernd's message, the items in their sections (Plug-ins, Apps and extensions, REAPER setup) with
// what's new and what's missing, the plug-in formats, the extras, the Install button and the footer. Everything is drawn
// here (no stock widgets), so it looks the same on macOS and Windows. A long list scrolls between the header and the
// Install button.
#include "Manifest.h"
#include "Installed.h"
#include "Runner.h"
#include "SelfUpdate.h"
#include <set>

namespace ada {

class MainComponent : public juce::Component, private juce::Timer, private juce::DarkModeSettingListener {
public:
    explicit MainComponent(bool offline = false);
    ~MainComponent() override;
    void paint(juce::Graphics& g) override;
    void resized() override {}
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override;
    bool isBusy() const { return runner.isRunning(); }
    void cancelRun() { runner.cancel(); }
    std::function<void()> onQuitForUpdate;

    // (the Linux snapshot test: shows a made-up state without asking GitHub)
    void setTestState(const Catalog::Snapshot& s, const std::map<juce::String, InstalledInfo>& inst,
                      int mode, const std::map<juce::String, ItemStatus>& run, const juce::String& runLine, int maxHeight = 0);
    int contentHeight() const { return contentH; }

private:
    enum Mode { picking, running, finished };
    enum Kind { none, row, qicon, refresh, chip, extra, button, updateNote, site, bannerUpdate, bannerLater, bannerNotes };
    struct Hit { juce::Rectangle<int> r; Kind kind; int index; bool scrolls; };

    void timerCallback() override;
    void darkModeSettingChanged() override { repaint(); }
    void catalogChanged();
    void detect();                                  // what is installed (background)
    void recomputeDefaults();
    void relayout();
    void layout();                                  // fills hits, content height and window height
    const Hit* hitAt(juce::Point<int> p) const;
    juce::Rectangle<int> onScreen(const Hit& h) const;   // a hit in window coordinates
    juce::String hintFor(const Hit& h) const;

    // the items shown, in their sections
    struct Section { juce::String title; std::vector<int> items; };   // items: index into snap.manifest.items
    std::vector<Section> sections() const;
    std::vector<int> shownItems() const;

    // what a row shows
    struct RowState { juce::String top, here, status; juce::Colour statusColour, hereColour; bool dot = false, arrow = false, check = false;
                      juce::String from, to; bool selectable = false, needed = false; };
    RowState rowState(const ItemDef& it) const;
    const Remote* remoteOf(const ItemDef& it) const;
    juce::StringArray formatsHere() const;
    bool anyFiles() const;                          // REAPER setup items shown
    bool anyChips() const;                          // plug-ins whose formats can be picked
    int pickedCount() const;
    juce::int64 pickedBytes() const;
    Plan makePlan() const;
    void startInstall();
    void tickEverythingNeeded();
    void toggleRow(int index);
    void showRowMenu(int index);
    void openUrl(const juce::String& u) const;
    void showNotes();

    // drawing
    void paintHeader(juce::Graphics& g);
    void paintContent(juce::Graphics& g);
    void paintRow(juce::Graphics& g, int index, juce::Rectangle<int> r);
    void paintCheckbox(juce::Graphics& g, juce::Rectangle<float> r, bool on, bool enabled);
    void paintActionBar(juce::Graphics& g, int y);
    void paintFooter(juce::Graphics& g, juce::Rectangle<int> r);
    void paintOverview(juce::Graphics& g, int y);
    void paintBanner(juce::Graphics& g, juce::Rectangle<int> r);

    // the big message under the header: Bernd's message (from the manifest), or a newer ADA
    enum BannerKind { noBanner, bernd, selfUpdate };
    BannerKind banner() const;

    bool offline;
    Catalog::Snapshot snap;
    std::map<juce::String, InstalledInfo> installed;
    bool detecting = true;
    std::map<juce::String, bool> ticked;            // item id -> picked
    std::set<juce::String> touched;                 // rows the user changed (refresh keeps them)
    std::set<juce::String> formats;                 // picked formats
    std::map<juce::String, bool> extrasOn;          // "backup", "keepkeys"
    Mode mode = picking;
    std::map<juce::String, ItemStatus> runStatus;
    juce::String runLine, doneLine;
    bool testMode = false;
    bool messageLater = false, selfLater = false;   // "Later" on the big message (until ADA starts again)

    std::vector<Hit> hits;
    int contentH = 0, viewH = 0, scrollY = 0, maxH = 0;
    int hoverIndex = -1;
    Kind hoverKind = none;
    bool blinkOn = true;
    int blinkTicks = 0;

    std::unique_ptr<Catalog> catalog;
    Runner runner;
    std::unique_ptr<SelfUpdate> self;
    std::unique_ptr<juce::Thread> detector;
    JUCE_DECLARE_WEAK_REFERENCEABLE(MainComponent)
};

} // namespace ada

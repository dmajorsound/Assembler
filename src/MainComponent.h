#pragma once
// Assembler's one window (landscape, resizable). Left: the items as cards, in categories, with a search field in the header.
// Right: a 320 px panel that does the talking: what will happen (Selected / Update all / Install all / Uninstall), the
// plug-in formats and extras, the step-by-step guidance during and after a run. Footer: version, Assembler's own update note.
// Everything is drawn here (no stock widgets except the search field), so it looks the same on macOS and Windows.
//
// Why several files (2026-12-23, Bernd's wish: tidy up the code): this was one file with 2650 lines. Now:
//   MainComponent.cpp   what is shown and picked, where everything is, mouse and keys
//   MainPaint.cpp       draws the header, the cards, the green bar and the footer
//   SidePanel.cpp       lays out and draws the panel on the right
//   MainRun.cpp         starts a run, and what comes after it (the "Almost done" note, the log for support)
//   MainTest.cpp        the hooks of the snapshot and click tests
#include "Manifest.h"
#include "Installed.h"
#include "ItemState.h"
#include "HelpLayer.h"
#include "Licenses.h"
#include "NoteLayer.h"
#include "Runner.h"
#include "SelfUpdate.h"
#include "SupportLog.h"
#include <set>

namespace ada {

class MainComponent : public juce::Component, private juce::Timer, private juce::DarkModeSettingListener,
                      private juce::TextEditor::Listener {
public:
    explicit MainComponent(bool offline = false);
    ~MainComponent() override;
    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override;
    bool keyPressed(const juce::KeyPress& k) override;
    void focusOfChildComponentChanged(FocusChangeType cause) override;
    bool isBusy() const { return runner.isRunning(); }
    void cancelRun() { runner.cancel(); }
    std::function<void()> onQuitForUpdate;

    static constexpr int kDefaultW = 1160, kDefaultH = 732, kMinW = 960, kMinH = 672, kMaxW = 1700, kMaxH = 1072;

    enum Mode { picking, confirm, running, after, finished };
    enum Scope { selScope, updScope, allScope, rmScope };

    // ---- for the tests (MainTest.cpp) ----
    // (the Linux snapshot test: shows a made-up state without asking GitHub)
    void setTestState(const Catalog::Snapshot& s, const std::map<juce::String, InstalledInfo>& inst, Mode m, Scope sc,
                      const std::map<juce::String, ItemStatus>& run, const std::vector<juce::String>& queue, bool uninstall,
                      const juce::String& query, const std::set<juce::String>& ticks);
    void setTestNote() { showAfterNote(); repaint(); }   // the "Almost done" note after a run
    void setTestKilohearts(bool opened) { khOpened = opened; relayout(); }   // as if Assembler had opened the Kilohearts Installer
    // the help cards for the REAPER license and the Soundly code (kind: 1 REAPER license, 2 Soundly)
    void setTestHelp(int kind, const juce::String& pasted, int state, const juce::String& error);
    void setTestLicensed(bool on) { licenses.pretendActivated(on); relayout(); }
    void setTestUnlocked(const VaultValues& v, bool newLicense) { licenses.pretendOpen(v, newLicense); relayout(); }
    void setTestLog(bool blink, bool handled, const juce::File& saved);
    // Why (2026-12-22, bug: no button of the "Activate REAPER" card worked): the pictures of the snapshot test looked right
    // while every click went nowhere. The click test (tests/click_test.cpp) draws the window, then clicks like a student.
    std::vector<std::pair<int, juce::Rectangle<int>>> testHelpButtons() const;   // the help card's buttons (HelpLayer's ids) where they belong
    juce::Rectangle<int> testHelpCard() const { return helpLayer != nullptr ? helpLayer->card() : juce::Rectangle<int>(); }
    int testHelpState() const { return helpLayer != nullptr ? (int)helpLayer->state() : -1; }   // HelpLayer::State, -1: no card on screen
    juce::String testHelpProblem() const { return helpLayer != nullptr ? helpLayer->problemText() : juce::String(); }
    bool testFileAsked = false;                  // "Choose file..." was clicked (the test opens no real dialog)
    bool testSoundlyAsked = false;               // "Open Soundly" was clicked
    void testChosenFile(const juce::File& f) { if (helpLayer != nullptr) helpLayer->fileChosen(f); }   // as if picked in the dialog
    juce::Rectangle<int> testNoteButton() const { return noteLayer != nullptr ? noteLayer->okButton() : juce::Rectangle<int>(); }
    bool testNoteOpen() const { return noteLayer != nullptr; }
    juce::Point<int> testCard(const juce::String& id) const;     // the middle of an item's card
    juce::Point<int> testTab(int i) const;       // the middle of Selected (0) .. Uninstall (3)
    Mode testMode_() const { return mode; }
    Scope testScope() const { return scope; }
    juce::StringArray testPicked() const;
    juce::StringArray testDeadHits() const;      // click areas of the window that another one covers or that lie outside

private:
    static constexpr int PAD = 20, HEADER = 74, FOOTER = 34, SIDE_W = 320;   // sizes (logical pixels)

    enum Kind { none, card, qicon, refresh, searchClear, scopeBtn, chip, extra, goBtn, backBtn, openGuide, showFiles,
                updNote, site, barGo, barLater, barNotes, updKeys, saveLog, mailLog, untickAll, licBtn, soundlyBtn };
    enum Region { fixedPart, cardsPart, sidePart };   // cardsPart and sidePart scroll
    struct Hit { juce::Rectangle<int> r; Kind kind; int index; Region region; };
    enum Extra { backupExtra, keepKeysExtra };        // the ticks below the plug-in formats (Hit::index)

    void timerCallback() override;
    void darkModeSettingChanged() override { applyLook(); repaint(); }
    void textEditorTextChanged(juce::TextEditor&) override { mainScrollY = 0; relayout(); }
    void textEditorEscapeKeyPressed(juce::TextEditor&) override { searchBox.setText({}, true); }
    void hoverOver(Kind k, int index);
    void showRunStatus();
    void selfUpdateChanged();
    void applyLook();
    void catalogChanged();
    void detect();

    // ---- where everything is ----
    void relayout();
    void repaintHit(Kind k, int index);          // only this button or card
    void repaintBar() { repaint(barBox.translated(0, HEADER - mainScrollY)); }
    void repaintFooter() { repaint(0, getHeight() - FOOTER, getWidth(), FOOTER); }
    void layout();
    void layoutHeader();
    void layoutCards();
    void layoutBar();
    void layoutSide();
    void layoutFooter();
    const Hit* hitAt(juce::Point<int> p) const;
    juce::Rectangle<int> onScreen(const Hit& h) const;
    bool hovered(Kind k, int index = 0) const { return hoverKind == k && hoverIndex == index; }
    juce::Rectangle<int> mainRect() const;
    juce::Rectangle<int> sideRect() const;
    juce::Rectangle<int> searchRect() const;
    juce::Rectangle<int> refreshRect() const;

    // ---- the items ----
    struct Section { juce::String title; std::vector<int> items; };   // items: index into snap.manifest.items
    std::vector<Section> sections() const;       // what the search finds, in categories
    bool matchesQuery(const ItemDef& it) const;
    const ItemDef& itemAt(int index) const { return snap.manifest.items[(size_t)index]; }
    std::vector<int> allItems() const;           // everything offered on this computer
    std::vector<int> shortcutItems() const;      // Bernd's shortcut items (files that are merged into reaper-kb.ini)
    bool anyFiles() const;
    bool anyChips() const;
    const Remote* remoteOf(const ItemDef& it) const;
    juce::Image iconOf(const juce::String& id) const;
    bool isInstalled(const ItemDef& it) const;
    ItemState stateOf(const ItemDef& it) const;
    int updatesWaiting() const;
    static juce::StringArray formatsHere();
    juce::String beforeText(const ItemDef& it) const;
    static juce::String removeText(const ItemDef& it);

    // ---- what the user picked ----
    bool eligible(const ItemDef& it) const;
    bool isTicked(const ItemDef& it) const { return (scope == rmScope ? rmTicked : ticked).count(it.id) > 0; }
    std::vector<int> picked() const;
    juce::int64 pickedBytes() const;
    bool touchesReaper() const;                  // something picked lives in REAPER's own folder
    void setScope(Scope s);
    void toggleCard(int index);
    void toggleFormat(const juce::String& format);
    void toggleExtra(Extra e);
    void untickEverything();                     // the "Untick all" link: nothing is picked any more
    bool showsResult() const { return mode == after || mode == finished; }   // the side panel tells how a run went
    bool cardClickable(const ItemDef& it) const;
    void backToList(Scope s);                    // from the result of a run

    // ---- clicks that open something ----
    void cycleLook();
    void go();                                   // the big button at the bottom of the side panel
    void barClicked(Kind k);
    void showCardMenu(int index);
    void showUpdateMenu();
    void showNotes();
    void installSelf();
    static void openUrl(const juce::String& u);
    void openSoundly();
    void tell(const juce::String& title, const juce::String& message,
              juce::MessageBoxIconType icon = juce::MessageBoxIconType::InfoIcon);

    // ---- runs (MainRun.cpp) ----
    Plan makePlan(bool uninstall) const;
    void startRun(bool uninstall);
    void beginRun(Plan pl, const juce::File& backupDir);
    void reinstallShortcuts();
    void runFinished();
    int currentQueueIndex() const;
    ItemStatus statusOf(const juce::String& id) const;      // of the run going on or the last one
    std::vector<FailedStep> failedSteps() const;
    // what the student still has to do by hand after a run
    struct LeftToDo { std::vector<const ItemDef*> guided; bool restart = false, rescan = false; bool nothing() const { return guided.empty() && !restart; } };
    LeftToDo leftToDo() const;
    bool watchesKilohearts() const;              // the steps on the side say that Assembler looks for its plug-ins
    void showAfterNote();
    void saveLogAs();
    void mailLogToSupport();

    // ---- the cards over the window ----
    void showHelp(HelpLayer::Kind kind);
    void showOver(juce::Component& layer);
    template <class Layer> void closeOver(std::unique_ptr<Layer>& layer);
    bool reaperHere() const;                     // REAPER is installed, so a license can be entered
    bool licenseWanted() const { return !licenses.activated() || licenses.newOneWaiting(); }
    juce::String licenseLabel() const { return licenses.newOneWaiting() ? "Update REAPER license" : "Enter REAPER license"; }

    // ---- drawing (MainPaint.cpp, SidePanel.cpp) ----
    void paintHeader(juce::Graphics& g);
    void paintSearch(juce::Graphics& g);
    void paintCards(juce::Graphics& g);
    void paintNoCards(juce::Graphics& g);
    void paintCard(juce::Graphics& g, int index, juce::Rectangle<float> r);
    struct CardFooter { juce::String text; juce::Colour colour; bool check = false, dot = false; };
    CardFooter cardFooter(const ItemDef& it, const ItemState& s) const;
    void paintBar(juce::Graphics& g);
    void paintSide(juce::Graphics& g);
    void paintFooter(juce::Graphics& g);
    static void paintCheckbox(juce::Graphics& g, juce::Rectangle<float> r, bool on, bool enabled, bool danger);
    struct SidePanel;                            // lays out or draws the panel on the right

    // the green bar: Bernd's message, or a newer Assembler
    enum BarKind { noBar, bernd, selfBar };
    BarKind barKind() const;
    struct BarSpec { juce::String bold, rest, goLabel; bool go = false, later = false, notes = false, progress = false, indeterminate = false; double prog = 0.0; };
    BarSpec barSpec() const;
    juce::String messageKey() const;
    bool messageHidden() const;

    // Assembler's own update note in the footer
    struct FooterNote {
        enum Mark { noMark, okMark, blink, ring, solid };
        juce::String text;
        juce::Colour colour;
        Mark mark = noMark;
        bool clickable = false;
        juce::Rectangle<float> place;            // the text; the mark is left of it
    };
    FooterNote footerNote() const;
    juce::Rectangle<float> schoolRect() const;   // "HTL Spengergasse" in the footer

    // ---- the state ----
    const bool offline;
    bool testMode = false;
    Catalog::Snapshot snap;
    std::map<juce::String, InstalledInfo> installed;
    bool detecting = true;

    // When Assembler opens nothing is ticked (Bernd, 2026-12-14, PR #8, version 0.1.17 beta): the user picks by hand, or with
    // Update all / Install all; what the user ticked or unticked stays as it is.
    // History: before, every item that needed installing was ticked. PR #6 (same day) let the user untick and remembered
    // that across restarts (setting picks.off); PR #8 dropped that memory, since nothing is ticked at start any more.
    // (2026-12-23, Bernd's wish: tidy up the code. Two sets of ids are enough: the list of items the user had touched, and
    // the pass that unticked all others after every change, did nothing any more since PR #8.)
    std::set<juce::String> ticked, rmTicked;     // to install; to remove
    std::set<juce::String> forced;               // picked even when up to date (the "Update shortcuts" button)
    std::set<juce::String> formats;              // the plug-in formats to install
    bool backupFirst = true, keepOwnKeys = true;
    Mode mode = picking;
    Scope scope = selScope;

    std::map<juce::String, ItemStatus> runStatus;
    std::vector<juce::String> runQueue;
    bool statusNews = false;                     // the runner said something new (see showRunStatus)
    bool runUninstall = false;
    bool foundKilohearts = false;
    bool khOpened = false;                       // Assembler opened the Kilohearts Installer after this run (its steps show)
    bool messageLater = false, selfLater = false;

    // the log box after a run with errors
    bool logHandled = false;                     // saved or sent: the log box turns calm
    int logBlinks = 0;                           // the log box blinks a few times after the run, then stays still
    juce::File savedLog;

    // the layout: made by layout(), used for drawing and clicks
    juce::TextEditor searchBox;
    std::vector<Hit> hits;
    float cardScale = 1.0f;
    int mainScrollY = 0, mainContentH = 0, sideScrollY = 0, sideContentH = 0;
    juce::Rectangle<int> sideList;               // the scrolling part of the side panel (window coordinates)
    struct Box { int item; juce::Rectangle<float> r; };
    std::vector<Box> boxes;                      // cards, in content coordinates
    struct CatHead { juce::String title; juce::Rectangle<int> r; };
    std::vector<CatHead> heads;
    juce::Rectangle<int> barBox;                 // the green bar, content coordinates (empty = none)

    int hoverIndex = -1;
    Kind hoverKind = none;
    bool blinkOn = true;
    int blinkTicks = 0, watchTicks = 0, licenseTicks = 0;

    Licenses licenses;
    std::unique_ptr<NoteLayer> noteLayer;        // these two lie over the whole window (also over the search field)
    std::unique_ptr<HelpLayer> helpLayer;
    std::unique_ptr<Catalog> catalog;
    Runner runner;
    std::unique_ptr<SelfUpdate> self;
    SelfUpdate::State selfState = SelfUpdate::asking;       // as it was when the window was laid out
    std::unique_ptr<juce::Thread> detector;
    std::unique_ptr<juce::FileChooser> chooser;
    JUCE_DECLARE_WEAK_REFERENCEABLE(MainComponent)
};

// (needed in more than one of the files above) deleted later: a layer is closed from its own mouse handler
template <class Layer> void MainComponent::closeOver(std::unique_ptr<Layer>& layer) {
    if (layer == nullptr) return;
    removeChildComponent(layer.get());
    juce::MessageManager::callAsync([gone = std::shared_ptr<Layer>(layer.release())] {});
    repaint();
}

} // namespace ada

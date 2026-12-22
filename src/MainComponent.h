#pragma once
// Assembler's one window (landscape, resizable). Left: the items as cards, in categories, with a search field in the header.
// Right: a 320 px panel that does the talking: what will happen (Selected / Update all / Install all / Uninstall), the
// plug-in formats and extras, the step-by-step guidance during and after a run. Footer: version, Assembler's own update note.
// Everything is drawn here (no stock widgets except the search field), so it looks the same on macOS and Windows.
#include "Manifest.h"
#include "Installed.h"
#include "Runner.h"
#include "SelfUpdate.h"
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
    bool isBusy() const { return runner.isRunning(); }
    void cancelRun() { runner.cancel(); }
    std::function<void()> onQuitForUpdate;

    static constexpr int kDefaultW = 1160, kDefaultH = 732, kMinW = 960, kMinH = 672, kMaxW = 1700, kMaxH = 1072;

    enum Mode { picking, confirm, running, after, finished };
    enum Scope { selScope, updScope, allScope, rmScope };

    // (the Linux snapshot test: shows a made-up state without asking GitHub)
    void setTestState(const Catalog::Snapshot& s, const std::map<juce::String, InstalledInfo>& inst, Mode m, Scope sc,
                      const std::map<juce::String, ItemStatus>& run, const std::vector<juce::String>& queue, bool uninstall,
                      const juce::String& query, const std::set<juce::String>& ticks);
    void setTestNote() { buildAfterNote(); repaint(); }   // the "Almost done" note after a run
    void setTestKilohearts(bool opened) { khOpened = opened; relayout(); }   // as if Assembler had opened the Kilohearts Installer
    // the help cards for the REAPER license and the Soundly code (kind: 1 REAPER license, 2 Soundly)
    void setTestHelp(int kind, const juce::String& pasted, int state, const juce::String& error);
    void setTestLicensed(bool on) { testLicensed = on ? 1 : 0; relayout(); }
    void setTestUnlocked(const VaultValues& v, bool newLicense) { unlocked = v; unlockedOk = true; testNewLicense = newLicense; relayout(); }
    // Why (2026-12-22, bug: no button of the "Activate REAPER" card worked): the pictures of the snapshot test looked right
    // while every click went nowhere. The click test (tests/click_test.cpp) draws the window, then clicks like a student.
    std::vector<std::pair<int, juce::Rectangle<int>>> testHelpButtons();   // the help card's buttons (HelpLayer's ids) where they belong
    juce::Rectangle<int> testHelpCard() const;
    int testHelpState() const;                   // HelpLayer::State, -1: no card on screen
    juce::String testHelpProblem() const;
    bool testFileAsked = false;                  // "Choose file..." was clicked (the test opens no real dialog)
    bool testSoundlyAsked = false;               // "Open Soundly" was clicked
    void testChosenFile(const juce::File& f);    // as if this file was picked in the dialog
    juce::Rectangle<int> testNoteButton() const { return noteBtn; }
    bool testNoteOpen() const { return noteLayer != nullptr && noteLayer->isVisible(); }
    juce::Point<int> testCard(const juce::String& id) const;     // the middle of an item's card
    juce::Point<int> testTab(int i) const;       // the middle of Selected (0) .. Uninstall (3)
    Mode testMode_() const { return mode; }
    Scope testScope() const { return scope; }
    juce::StringArray testPicked() const;
    juce::StringArray testDeadHits() const;      // click areas of the window that another one covers or that lie outside
    void setTestLog(bool blink, bool handled, const juce::File& saved) { blinkOn = blink; logHandled = handled; savedLog = saved; logBlinks = seriousFailures() ? 8 : 0; repaint(); }

private:
    enum Kind { none, card, qicon, refresh, searchClear, scopeBtn, chip, extra, goBtn, backBtn, stepBtn, openGuide, showConfig, showFiles,
                updNote, site, barGo, barLater, barNotes, updKeys, saveLog, mailLog, untickAll, licBtn, soundlyBtn };
    struct Hit { juce::Rectangle<int> r; Kind kind; int index; int region; };   // region: 0 fixed, 1 cards (scroll), 2 side list (scroll)

    void timerCallback() override;
    void darkModeSettingChanged() override { applyLook(); repaint(); }
    void textEditorTextChanged(juce::TextEditor&) override { mainScrollY = 0; relayout(); }
    void textEditorEscapeKeyPressed(juce::TextEditor&) override { searchBox.setText({}, true); }
    void applyLook();
    void catalogChanged();
    void detect();
    void recomputeDefaults();
    void relayout();
    void layout();
    const Hit* hitAt(juce::Point<int> p) const;
    juce::Rectangle<int> onScreen(const Hit& h) const;

    // geometry
    juce::Rectangle<int> mainRect() const;
    juce::Rectangle<int> sideRect() const;
    juce::Rectangle<int> searchRect() const;
    juce::Rectangle<int> refreshRect() const;

    // the items, in categories
    struct Section { juce::String title; std::vector<int> items; };   // items: index into snap.manifest.items
    std::vector<Section> sections(bool filtered) const;
    bool matchesQuery(const ItemDef& it) const;
    std::vector<int> allItems() const;

    struct RowState { juce::String top, here, status; juce::Colour statusColour; bool dot = false, check = false, selectable = false, needed = false; };
    RowState rowState(const ItemDef& it) const;
    int updatesWaiting() const;
    juce::String messageKey() const;
    bool messageHidden() const;
    const Remote* remoteOf(const ItemDef& it) const;
    bool isInstalled(const ItemDef& it) const;
    bool eligible(const ItemDef& it) const;
    bool isTicked(const ItemDef& it) const;
    std::vector<int> picked() const;
    juce::int64 pickedBytes() const;
    juce::StringArray formatsHere() const;
    bool anyFiles() const;
    std::vector<int> shortcutItems() const;      // Bernd's shortcut items (files that are merged into reaper-kb.ini)
    std::set<juce::String> forced;               // picked even when up to date (the "Update shortcuts" button)
    bool anyChips() const;
    juce::String beforeText(const ItemDef& it) const;
    juce::String removeText(const ItemDef& it) const;
    void setScope(Scope s);
    void toggleCard(int index);
    bool showsResult() const { return mode == after || mode == finished; }   // the side panel tells how a run went
    bool cardClickable(const ItemDef& it) const;
    void backToList(Scope s);            // from the result of a run
    void untickEverything();                     // the "Untick all" link: nothing is picked any more
    void showCardMenu(int index);
    void openUrl(const juce::String& u) const;
    void showNotes();
    void showUpdateMenu();

    // runs
    Plan makePlan(bool uninstall) const;
    bool touchesReaper() const;          // something picked lives in REAPER's own folder
    void startRun(bool uninstall);
    void beginRun(Plan pl, const juce::File& backupDir);
    void runFinished();
    int currentQueueIndex() const;

    // the "Almost done" note after a run: a white card over the window (Assembler's own look, not a system alert) with the
    // steps Assembler can't do: the apps' own steps, then restart REAPER and, for new plug-ins, the VST3 rescan
    struct NoteGroup { juce::String id, title; std::vector<std::pair<juce::String, juce::String>> steps; };
    std::vector<NoteGroup> noteGroups;           // empty: no note on screen
    void buildAfterNote();
    float paintNote(juce::Graphics* g);          // g == nullptr: only measures; returns the card's height
    juce::Rectangle<int> noteRect() const;
    juce::Rectangle<int> noteBtn;                // the "OK, I will" button (window coordinates)
    bool noteHover = false;
    void closeNote();
    std::unique_ptr<juce::Component> noteLayer;  // lies over the whole window (also over the search field) while the note is up
    friend struct NoteLayer;

    // the help cards over the window: enter the REAPER license, activate Soundly with the class code
    // Rationale (2026-12-21, request): Bernd asked whether students can enter the REAPER license and the Soundly code
    // through Assembler, as an optional extra button for those who haven't activated yet, so nobody is asked on every run.
    // REAPER: Assembler writes the key the student pastes into REAPER's license file (see Reaper.h). Soundly takes its
    // code only in its own window, so Assembler can only help: show the steps, copy the code, open Soundly.
    enum HelpKind { noHelp = 0, licenseHelp = 1, soundlyHelp = 2 };
    void showHelp(int kind);
    void closeHelp();
    bool reaperActivated() const;                // REAPER's license file is there (the snapshot test can pretend)
    bool reaperHere() const;                     // REAPER is installed, so a license can be entered
    bool newLicenseWaiting() const;              // Bernd put a new license in (next school year) and Assembler has the password
    void openSoundly();
    void unlockWithSaved();                      // opens the vault with the password saved on this computer (in the background)
    bool applyUnlockedLicense(juce::String& problem);   // writes unlocked.reaper as REAPER's license and remembers it
    VaultValues unlocked;                        // what the password opened (role, license, Soundly code)
    bool unlockedOk = false;
    int testLicensed = -1;                       // -1: look at the file; 0 / 1: the snapshot test says
    bool testNewLicense = false;
    std::unique_ptr<juce::Component> helpLayer;
    friend struct HelpLayer;

    // the log after a run with errors: save it as a file, send it to support
    juce::File logCopyName() const;              // Assembler-log-<date>.txt on the desktop
    bool writeLogCopy(const juce::File& to) const;
    void saveLogAs();
    void mailLogToSupport();
    bool logHandled = false;                     // saved or sent: the log box turns calm
    int logBlinks = 0;                           // the log box blinks a few times after the run, then stays still
    int seriousFailures() const;                 // failed steps a student can't fix alone (not: no internet, REAPER open)
    juce::File savedLog;

    // drawing
    void paintHeader(juce::Graphics& g);
    void paintCards(juce::Graphics& g);
    void paintCard(juce::Graphics& g, int index, juce::Rectangle<float> r);
    void paintBar(juce::Graphics& g, juce::Rectangle<int> r);
    void paintSide(juce::Graphics& g);
    void sideContent(juce::Graphics* g);          // g == nullptr: only fills hits (layout); else draws
    void paintFooter(juce::Graphics& g);
    void paintThumb(juce::Graphics& g, const ItemDef& it, juce::Rectangle<float> r, float radius);
    void paintCheckbox(juce::Graphics& g, juce::Rectangle<float> r, bool on, bool enabled, bool danger);

    enum BarKind { noBar, bernd, selfBar };
    BarKind barKind() const;
    struct BarSpec { juce::String bold, rest, goLabel; bool go = false, later = false, notes = false, progress = false, indeterminate = false; double prog = 0.0; };
    BarSpec barSpec() const;

    bool offline;
    Catalog::Snapshot snap;
    std::map<juce::String, InstalledInfo> installed;
    bool detecting = true;
    std::map<juce::String, bool> ticked, rmTicked;
    std::set<juce::String> touched;
    std::set<juce::String> formats;
    std::map<juce::String, bool> extrasOn;
    Mode mode = picking;
    Scope scope = selScope;
    std::map<juce::String, ItemStatus> runStatus;
    std::vector<juce::String> runQueue;
    bool runUninstall = false;
    juce::String runLine;
    std::map<juce::String, bool> doneKeys;
    bool foundKilohearts = false;
    bool khOpened = false;                       // Assembler opened the Kilohearts Installer after this run (its steps show)
    bool testMode = false;
    bool messageLater = false, selfLater = false;

    juce::TextEditor searchBox;
    std::vector<Hit> hits;
    juce::File configFile;   // the REAPER config package that was just copied (for its "Show the file" button)
    std::vector<juce::String> stepKeys;          // the steps in the "after" panel (a hit's index points here)
    float u = 1.0f;
    int mainScrollY = 0, mainContentH = 0, sideScrollY = 0, sideContentH = 0;
    juce::Rectangle<int> sideList;               // the scrolling part of the side panel (window coordinates)
    int hoverIndex = -1;
    Kind hoverKind = none;
    bool blinkOn = true;
    int blinkTicks = 0, watchTicks = 0;

    struct Box { int item; juce::Rectangle<float> r; };
    std::vector<Box> boxes;                      // cards, in content coordinates
    struct CatHead { juce::String title; juce::Rectangle<int> r; };
    std::vector<CatHead> heads;
    juce::Rectangle<int> barBox;                 // the green bar, content coordinates (empty = none)

    std::unique_ptr<Catalog> catalog;
    Runner runner;
    std::unique_ptr<SelfUpdate> self;
    std::unique_ptr<juce::Thread> detector;
    std::unique_ptr<juce::FileChooser> chooser;
    JUCE_DECLARE_WEAK_REFERENCEABLE(MainComponent)
};

} // namespace ada

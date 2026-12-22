// See MainComponent.h. Layout and colors follow the approved landscape preview (Assembler, 2026-12-04), which follows Collector.
#include "MainComponent.h"
#include "Look.h"
#include "Util.h"
#include "Net.h"
#include "Reaper.h"
#include <juce_cryptography/juce_cryptography.h>

namespace ada {

// ---- sizes (logical pixels) ----------------------------------------------------------------------------------------
static constexpr int PAD = 20, HEADER = 74, FOOTER = 34, SIDE_W = 320;
static constexpr float UMIN = 0.56f, UMAX = 1.3f, CARD_W = 152.0f, CARD_H = 156.0f, CARD_GAP = 10.0f, CAT_GAP = 18.0f;

static const juce::String kDash = juce::String(juce::CharPointer_UTF8("\xe2\x80\x93"));
static const juce::String kDot = juce::String(juce::CharPointer_UTF8(" \xc2\xb7 "));
static const char* const kSupport = "support@dmajorsound.com";
static const juce::String kEllipsis = juce::String(juce::CharPointer_UTF8(" \xe2\x80\xa6"));
static constexpr const char* kSchool = "https://www.spengergasse.at/";

static juce::String formatLabel(const juce::String& f) { return f == "vst3" ? "VST3" : f == "au" ? "AU" : f == "clap" ? "CLAP" : f.toUpperCase(); }
static juce::String formatHint(const juce::String& f) {
    if (f == "vst3") return "VST3: for REAPER, Nuendo, Cubase and most other DAWs.";
    if (f == "au") return "Audio Unit: for Logic Pro, GarageBand and other hosts that use Audio Units.";
    return "CLAP: for REAPER, Bitwig Studio and other DAWs that support CLAP.";
}
static float textW(const juce::Font& f, const juce::String& s) { return juce::GlyphArrangement::getStringWidth(f, s); }
static bool onWindows() {
#if JUCE_WINDOWS
    return true;
#else
    return false;
#endif
}

// where the VST3 rescan is in REAPER (Bernd: "preferences / options")
static juce::String rescanPath() {
    return onWindows() ? "In REAPER: *Options, Preferences*, then *Plug-ins, VST*, and click *Re-scan*."
                       : "In REAPER: *REAPER, Settings* (or *Preferences*), then *Plug-ins, VST*, and click *Re-scan*.";
}

// text with *bold* parts, wrapped; returns the height. g == nullptr only measures.
static float para(juce::Graphics* g, const juce::String& text, float size, juce::Colour c, float x, float y, float w, bool boldAll = false) {
    const auto& L = Look::get();
    juce::AttributedString a;
    a.setWordWrap(juce::AttributedString::byWord);
    const auto reg = L.sans(size, boldAll ? 700 : 400), bold = L.sans(size, 700);
    const auto parts = juce::StringArray::fromTokens(text, "*", "");
    bool inBold = text.startsWithChar('*');
    for (int i = 0; i < parts.size(); i++) {
        if (parts[i].isNotEmpty()) { a.append(parts[i], inBold ? bold : reg, c); inBold = !inBold; }
    }
    juce::TextLayout tl;
    tl.createLayout(a, w);
    if (g != nullptr) tl.draw(*g, { x, y, w, tl.getHeight() + 2 });
    return tl.getHeight();
}

// ---- a small detector thread: what is installed ----------------------------------------------------------------------
namespace {
struct Detector final : juce::Thread {
    using Done = std::function<void(std::map<juce::String, InstalledInfo>)>;
    Detector(Catalog::Snapshot s, Done done) : juce::Thread("Assembler detect"), snap(std::move(s)), cb(std::move(done)) { startThread(juce::Thread::Priority::normal); }
    ~Detector() override { stopThread(20000); }
    void run() override {
        std::map<juce::String, InstalledInfo> r;
        for (auto& it : snap.manifest.items) {
            if (threadShouldExit()) return;
            if (!it.here || !it.visible) continue;
            r[it.id] = detectInstalled(it, snap.knownFor(it));
        }
        if (!threadShouldExit()) cb(r);
    }
    Catalog::Snapshot snap;
    Done cb;
};

// What to do after an item was installed (built in; items with other ids simply have none)
struct Guide { juce::String title; bool open = false, watch = false; std::vector<std::pair<juce::String, juce::String>> steps; };
const Guide* guideFor(const juce::String& id) {
    static const std::map<juce::String, Guide> g = {
        // (the license and activation steps for REAPER and Soundly: 2026-12-08, version 0.1.4 beta)
        // (2026-12-21, request: the steps name Assembler's own buttons "Enter REAPER license" and "Activate Soundly")
        { "reaper", { "REAPER", false, false, { { "Open *REAPER* once", "Then quit it again. This creates your settings folder." },
                                                   { "Activate your REAPER license", "Your license is in your REAPER course on Moodle. Enter it in REAPER, or paste it with *Enter REAPER license* in Assembler." } } } },
        { "soundly", { "Soundly", false, false, { { "Open *Soundly*", "You find it with your other apps." },
                                                    { "Sign in with your Soundly account", "No account yet? Create a free one in the app." },
                                                    { "Activate Soundly with your code", "Your activation code is in your Soundly course on Moodle. Enter it after signing in. *Activate Soundly* in Assembler shows you how." } } } },
        // Why (2026-12-21, Bernd's wish): Assembler installs only the Kilohearts Installer, the plug-ins come with the
        // student's free Kilohearts account and only that installer can put them on the computer. Students didn't see
        // this, so the first step says it plainly; the "Update" tab step is for runs where the plug-ins are already
        // there (Kilohearts FAQ: "Run the Kilohearts Installer again to find any new versions under the Update tab").
        { "kilohearts", { "Kilohearts Installer", true, true,
            { { "Install the Kilohearts plug-ins yourself", "Assembler opened the *Kilohearts Installer* for you. It can't install the plug-ins itself: they come with your free Kilohearts account." },
              { "Sign in or create a free account", "Use your school e-mail. The first time, Kilohearts sends you an e-mail to confirm this computer." },
              { "Choose *Kilohearts Essentials* and install it", "The free bundle is enough for the course. Keep the plug-in folders the installer suggests, REAPER looks there." },
              { "Already installed? Open the *Update* tab", "Quit REAPER first, then install the new versions there." },
              { "Come back to Assembler", "Assembler looks for the plug-ins and ticks this step." } } } },
        // Why (2026-12-21, Bernd's decision on the card "Soll ReaPack die Scripts bei jedem REAPER-Start selbst
        // aktualisieren?": "Nein, Schülerinnen klicken selbst"): ReaPack never updates by itself, even with Bernd's lists
        // in it, so this step tells students where to click. Rejected: a REAPER startup script that synchronizes at every
        // start (Bernd wants students to do it themselves).
        { "reapack", { "ReaPack", false, false,
            { { "Get the newest course scripts", "After restarting REAPER: *Extensions, ReaPack, Synchronize packages*. The first time takes a few minutes. Do it again now and then for new versions." } } } } };
    const auto f = g.find(id);
    return f == g.end() ? nullptr : &f->second;
}

#if JUCE_WINDOWS
// an app's entry in the Start menu (its name starts with the given text), or an empty File.
// Why (2026-12-22, check of the whole app): a setup can put its app in a folder Assembler doesn't know; the Start menu
// has it anyway. Only looked at after the usual folders.
juce::File startMenuEntry(const juce::String& name) {
    for (auto* var : { "APPDATA", "ProgramData" }) {
        const juce::String base = juce::SystemStats::getEnvironmentVariable(var, {});
        if (base.isEmpty()) continue;
        for (auto& f : juce::File(base).getChildFile("Microsoft\\Windows\\Start Menu\\Programs").findChildFiles(juce::File::findFiles, true, "*.lnk"))
            if (f.getFileName().startsWithIgnoreCase(name) && !f.getFileName().containsIgnoreCase("uninstall")) return f;
    }
    return {};
}
#endif

// Where the Kilohearts Installer app is, or an empty File when it isn't on this computer.
// Why (2026-12-21, Bernd's wish): Assembler opens it by itself after every run on a computer that has it (see
// runFinished), so it has to know whether it is there; before, only the "Open Kilohearts Installer" button used these paths.
juce::File kiloheartsInstaller() {
#if JUCE_MAC
    for (auto base : { juce::File("/Applications"), juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Applications") }) {
        const juce::File f = base.getChildFile("Kilohearts Installer.app");
        if (f.isDirectory()) return f;
    }
#elif JUCE_WINDOWS
    for (auto base : { juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory).getChildFile("Kilohearts/Kilohearts Installer.exe"), kiloheartsCopy() }) {
        // (2026-12-22, bug: apps for one user are in AppData\Local\Programs, Assembler looked in AppData\Roaming. The copy
        // Assembler itself puts there is kiloheartsCopy)
        if (base.existsAsFile()) return base;
    }
    if (const auto f = startMenuEntry("Kilohearts Installer"); f != juce::File()) return f;
#endif
    return {};
}

// extra words the search knows (besides name, what and category)
juce::String tagsFor(const ItemDef& it) {
    static const std::map<juce::String, juce::String> t = {
        { "reaper", "daw host recording editing" }, { "sws", "extension actions scripts" }, { "reapack", "extension package manager scripts jsfx themes" }, { "reaperconfig", "settings preferences setup" },
        { "reaperkeys", "keyboard shortcuts keys menus toolbars" }, { "soundly", "sound effects sfx library browser" },
        { "tdrnova", "eq equalizer dynamic tokyo dawn labs" }, { "ahh", "reverb room simulation surround atmos 5.1 dmajorsound" },
        { "alfred", "denoiser noise reduction cleanup dmajorsound" }, { "binocular", "correlation phase meter loudness goniometer dmajorsound" },
        { "olaaf", "aaf import conform dmajorsound" }, { "kilohearts", "installer snapin free plug-ins" } };
    const auto f = t.find(it.id);
    return (f == t.end() ? juce::String() : f->second) + " " + it.kind + " " + it.id;
}

// A REAPER config package (.ReaperConfigZip) that Assembler copied as a file: REAPER has to import it itself
const FileDef* configZipOf(const ItemDef& it) {
    // (since 2026-12-08, version 0.1.6 beta: it returns nothing, so the side panel's import steps no longer show)
    (void)it;   // Assembler puts the configuration into REAPER itself now: nothing to import by hand
    return nullptr;
}
} // namespace

// ---- setup -----------------------------------------------------------------------------------------------------------

MainComponent::MainComponent(bool off) : offline(off) {
    setOpaque(true);
    setWantsKeyboardFocus(true);
    const juce::String f = settings().getValue("formats", "vst3,au,clap");
    for (auto& x : juce::StringArray::fromTokens(f, ",", "")) if (x.isNotEmpty()) formats.insert(x);
    extrasOn["backup"] = settings().getBoolValue("extra.backup", true);
    extrasOn["keepkeys"] = settings().getBoolValue("extra.keepkeys", true);

    searchBox.setMultiLine(false);
    searchBox.setReturnKeyStartsNewLine(false);
    searchBox.setIndents(0, 0);
    searchBox.setBorder({});
    searchBox.addListener(this);
    addAndMakeVisible(searchBox);
    applyLook();

    if (!offline) {
        catalog = std::make_unique<Catalog>();
        catalog->onChange = [this] { catalogChanged(); };
        snap = catalog->snapshot();
        unlockWithSaved();
        self = std::make_unique<SelfUpdate>();
        self->onChange = [this] { relayout(); };
        self->onQuitForUpdate = [this] { if (onQuitForUpdate) onQuitForUpdate(); };
        detect();
    }
    runner.onChange = [this] { runStatus = runner.status(); runLine = runner.current(); repaint(); };
    runner.onFinished = [this] { runFinished(); };
    juce::Desktop::getInstance().addDarkModeSettingListener(this);
    setSize(juce::jlimit(kMinW, kMaxW, settings().getIntValue("win.w", kDefaultW)), juce::jlimit(kMinH, kMaxH, settings().getIntValue("win.h", kDefaultH)));
    startTimer(100);
}

MainComponent::~MainComponent() {
    juce::Desktop::getInstance().removeDarkModeSettingListener(this);
    stopTimer();
    detector.reset();
}

static void restyleHelp(juce::Component* layer);   // (below, with the help cards)

void MainComponent::applyLook() {
    const auto& p = Look::get().pal();
    restyleHelp(helpLayer.get());
    searchBox.setFont(Look::get().sans(14.0f));
    searchBox.setColour(juce::TextEditor::textColourId, p.ink);
    searchBox.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    searchBox.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    searchBox.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    searchBox.setColour(juce::TextEditor::highlightColourId, p.accent.withAlpha(0.3f));
    searchBox.setColour(juce::TextEditor::highlightedTextColourId, p.ink);
    searchBox.setColour(juce::CaretComponent::caretColourId, p.accent);
    searchBox.applyColourToAllText(p.ink, true);
    searchBox.setTextToShowWhenEmpty("Search tools and plug-ins", p.sub);
}

void MainComponent::resized() {
    if (noteLayer != nullptr) noteLayer->setBounds(getLocalBounds());
    if (helpLayer != nullptr) helpLayer->setBounds(getLocalBounds());
    if (!testMode && getWidth() >= kMinW) { settings().setValue("win.w", getWidth()); settings().setValue("win.h", getHeight()); settings().saveIfNeeded(); }
    relayout();
}

void MainComponent::setTestState(const Catalog::Snapshot& s, const std::map<juce::String, InstalledInfo>& inst, Mode m, Scope sc,
                                 const std::map<juce::String, ItemStatus>& run, const std::vector<juce::String>& queue, bool uninstall,
                                 const juce::String& query, const std::set<juce::String>& ticks) {
    testMode = true;
#if JUCE_LINUX
    if (std::getenv("ADA_TEST_UPDATE") != nullptr && !self) self = std::make_unique<SelfUpdate>();
#endif
    snap = s; installed = inst; detecting = false;
    mode = m; scope = sc; runStatus = run; runQueue = queue; runUninstall = uninstall;
    recomputeDefaults();
    if (!ticks.empty()) {
        for (auto i : allItems()) ticked[snap.manifest.items[(size_t)i].id] = false;
        for (auto& t : ticks) { ticked[t] = true; rmTicked[t] = true; }
        for (auto& t : ticks) touched.insert(t);
    }
    searchBox.setText(query, false);
    relayout();
}

void MainComponent::catalogChanged() {
    const bool listChanged = snap.manifest.revision != catalog->snapshot().manifest.revision || snap.manifest.items.size() != catalog->snapshot().manifest.items.size();
    const bool vaultChanged = snap.manifest.revision != catalog->snapshot().manifest.revision || !unlockedOk;
    snap = catalog->snapshot();
    if (listChanged) detect();
    if (vaultChanged) unlockWithSaved();
    recomputeDefaults();
    relayout();
}

void MainComponent::detect() {
    if (offline) return;
    detecting = installed.empty();
    detector.reset();
    detector = std::make_unique<Detector>(snap, [w = juce::WeakReference<MainComponent>(this)](std::map<juce::String, InstalledInfo> r) {
        juce::MessageManager::callAsync([w, r] {
            if (w == nullptr) return;
            w->installed = r; w->detecting = false;
            w->recomputeDefaults();
            w->relayout();
        });
    });
}

// when Assembler opens nothing is ticked (Bernd, 2026-12-14, PR #8, version 0.1.17 beta): the user picks by hand, or with
// Update all / Install all; what the user ticked or unticked stays as it is.
// History: before, every item that needed installing was ticked. PR #6 (same day) let the user untick and remembered
// that across restarts (setting picks.off); PR #8 dropped that memory, since nothing is ticked at start any more.
void MainComponent::recomputeDefaults() {
    for (auto i : allItems()) {
        const auto& it = snap.manifest.items[(size_t)i];
        if (!touched.count(it.id)) ticked[it.id] = false;
    }
}

// ---- what is shown ---------------------------------------------------------------------------------------------------

std::vector<int> MainComponent::allItems() const {
    std::vector<int> r;
    for (int i = 0; i < (int)snap.manifest.items.size(); i++) {
        const auto& it = snap.manifest.items[(size_t)i];
        if (it.visible && it.here) r.push_back(i);
    }
    return r;
}

bool MainComponent::matchesQuery(const ItemDef& it) const {
    const juce::String q = searchBox.getText().trim().toLowerCase();
    if (q.isEmpty()) return true;
    const juce::String hay = (it.name + " " + it.what + " " + it.group + " " + tagsFor(it)).toLowerCase();
    for (auto& w : juce::StringArray::fromTokens(q, " ", "")) if (w.isNotEmpty() && !hay.contains(w)) return false;
    return true;
}

std::vector<MainComponent::Section> MainComponent::sections(bool filtered) const {
    std::vector<Section> out;
    for (auto i : allItems()) {
        const auto& it = snap.manifest.items[(size_t)i];
        if (filtered && !matchesQuery(it)) continue;
        Section* s = nullptr;
        for (auto& x : out) if (x.title == it.group) s = &x;
        if (s == nullptr) { out.push_back({ it.group, {} }); s = &out.back(); }
        s->items.push_back(i);
    }
    // REAPER, Soundly, Plug-ins, Tools first; sections Bernd adds follow in their own order
    static const char* first[] = { "REAPER", "Soundly", "Plug-ins", "Tools" };
    std::stable_sort(out.begin(), out.end(), [](const Section& a, const Section& b) {
        const auto rank = [](const juce::String& t) { for (int k = 0; k < 4; k++) if (t.equalsIgnoreCase(first[k])) return k; return 4; };
        return rank(a.title) < rank(b.title);
    });
    return out;
}

const Remote* MainComponent::remoteOf(const ItemDef& it) const {
    const auto f = snap.remote.find(it.id);
    return f == snap.remote.end() ? nullptr : &f->second;
}

bool MainComponent::isInstalled(const ItemDef& it) const {
    const auto f = installed.find(it.id);
    return f != installed.end() && f->second.present;
}

juce::StringArray MainComponent::formatsHere() const {
#if JUCE_WINDOWS
    return { "vst3", "clap" };
#else
    return { "vst3", "au", "clap" };
#endif
}

bool MainComponent::anyFiles() const {
    for (auto i : allItems()) {
        const auto& it = snap.manifest.items[(size_t)i];
        if (it.isFiles() || it.installType == "dylib" || it.installType == "dll") return true;
    }
    return false;
}

std::vector<int> MainComponent::shortcutItems() const {
    std::vector<int> r;
    for (auto i : allItems()) {
        const auto& it = snap.manifest.items[(size_t)i];
        if (!it.isFiles() || !it.here) continue;
        bool merge = false;
        for (auto& f : it.files) merge = merge || f.mode == "merge";
        if (merge) r.push_back(i);
    }
    return r;
}

bool MainComponent::anyChips() const {
    for (auto i : allItems()) if (snap.manifest.items[(size_t)i].isPlugin() && snap.knownFor(snap.manifest.items[(size_t)i]) != nullptr) return true;
    return false;
}

bool MainComponent::eligible(const ItemDef& it) const {
    if (scope == rmScope) return isInstalled(it);
    const auto s = rowState(it);
    return s.selectable && s.needed;
}

bool MainComponent::isTicked(const ItemDef& it) const {
    if (scope == rmScope) return rmTicked.count(it.id) && rmTicked.at(it.id);
    return ticked.count(it.id) && ticked.at(it.id);
}

std::vector<int> MainComponent::picked() const {
    std::vector<int> r;
    for (auto i : allItems()) {
        const auto& it = snap.manifest.items[(size_t)i];
        if ((eligible(it) || (forced.count(it.id) && scope != rmScope)) && isTicked(it)) r.push_back(i);
    }
    return r;
}

juce::int64 MainComponent::pickedBytes() const {
    juce::int64 b = 0;
    for (auto i : picked()) if (auto* r = remoteOf(snap.manifest.items[(size_t)i])) b += r->size;
    return b;
}

MainComponent::BarKind MainComponent::barKind() const {
    if (mode != picking) return noBar;
    if (self && !selfLater) {
        const auto st = self->state();
        if (st == SelfUpdate::newerOut || st == SelfUpdate::downloading || st == SelfUpdate::installing || st == SelfUpdate::failed || st == SelfUpdate::downloaded) return selfBar;
    }
    if (snap.manifest.message.show && !messageLater && !messageHidden() && updatesWaiting() > 0) return bernd;
    return noBar;
}

// Bernd's message is about updates: it shows only while something is still to update on this computer
// (Bernd's wish, 2026-12-14, PR #10: the bar showed even when everything was up to date)
int MainComponent::updatesWaiting() const {
    int needed = 0;
    for (auto i : allItems()) { const auto s = rowState(snap.manifest.items[(size_t)i]); if (s.selectable && s.needed) needed++; }
    return needed;
}

// "Cancel" is remembered for this message; a new message (new id from the admin page) shows again
// (2026-12-14, PR #10: the buttons are Update / Cancel, was "Later")
juce::String MainComponent::messageKey() const {
    const auto& m = snap.manifest.message;
    return m.id.isNotEmpty() ? m.id : m.title;
}

bool MainComponent::messageHidden() const {
    const juce::String k = messageKey();
    return k.isNotEmpty() && settings().getValue("message.later", "") == k;
}

// ---- geometry --------------------------------------------------------------------------------------------------------

juce::Rectangle<int> MainComponent::mainRect() const { return { 0, HEADER, getWidth() - SIDE_W, getHeight() - HEADER - FOOTER }; }
juce::Rectangle<int> MainComponent::sideRect() const { return { getWidth() - SIDE_W, HEADER, SIDE_W, getHeight() - HEADER - FOOTER }; }
juce::Rectangle<int> MainComponent::refreshRect() const { return { 190, 23, 28, 28 }; }
juce::Rectangle<int> MainComponent::searchRect() const {
    const int left = 234, right = getWidth() - PAD - 250 - 20;
    return { left, 18, juce::jlimit(180, 480, right - left), 38 };
}

void MainComponent::layout() {
    hits.clear();
    hits.push_back({ { PAD, 16, 42, 42 }, qicon, 0, 0 });
    hits.push_back({ refreshRect(), refresh, 0, 0 });
    const auto sr = searchRect();
    searchBox.setBounds(sr.getX() + 36, sr.getY() + 6, sr.getWidth() - 36 - 36, sr.getHeight() - 12);
    if (searchBox.getText().isNotEmpty()) hits.push_back({ { sr.getRight() - 32, sr.getY() + 7, 24, 24 }, searchClear, 0, 0 });

    // the cards
    const auto mr = mainRect();
    const int availW = mr.getWidth() - 2 * PAD;
    barBox = {};
    int headY = 0;
    if (barKind() != noBar && !detecting) { barBox = { PAD, 12, availW, 44 }; headY = 12 + 44 + 4; }
    const auto secs = sections(true);
    const float uMax = juce::jmin(UMAX, (float)(availW - 40) / (5.0f * CARD_W));
    const auto place = [&](float uu) -> int {
        boxes.clear(); heads.clear();
        const float cw = CARD_W * uu, ch = CARD_H * uu;
        float x = 0; int y = headY; int rowH = 0;
        for (auto& s : secs) {
            const int n = (int)s.items.size();
            const float catW = n * cw + (n - 1) * CARD_GAP;
            if (x > 0 && x + catW > (float)availW + 0.5f) { x = 0; y += rowH + 6; rowH = 0; }
            heads.push_back({ s.title, { PAD + (int)x, y, (int)catW, 26 } });
            for (int k = 0; k < n; k++) boxes.push_back({ s.items[(size_t)k], { (float)PAD + x + k * (cw + CARD_GAP), (float)y + 26.0f, cw, ch } });
            rowH = juce::jmax(rowH, 26 + (int)ch + 4);
            x += catW + CAT_GAP;
        }
        return y + rowH + 8;
    };
    u = juce::jmax(UMIN, uMax);
    int h = place(u);
    for (int i = 0; i < 8 && h > mr.getHeight() && u > UMIN + 0.0005f; i++) {
        u = juce::jmax(UMIN, u * juce::jmin((float)mr.getHeight() / (float)h, 0.985f));
        h = place(u);
    }
    mainContentH = h;
    mainScrollY = juce::jlimit(0, juce::jmax(0, mainContentH - mr.getHeight()), mainScrollY);
    for (size_t i = 0; i < boxes.size(); i++) hits.push_back({ boxes[i].r.toNearestInt(), card, boxes[i].item, 1 });
    if (!barBox.isEmpty()) {
        const auto b = barSpec();
        const int by = barBox.getY() + 8;
        int bx = barBox.getRight() - 8;
        if (b.go) { bx -= 110; hits.push_back({ { bx, by, 110, 28 }, barGo, 0, 1 }); bx -= 4; }
        if (b.later) { bx -= 52; hits.push_back({ { bx, by, 52, 28 }, barLater, 0, 1 }); bx -= 4; }
        if (b.notes) { bx -= 90; hits.push_back({ { bx, by, 90, 28 }, barNotes, 0, 1 }); }
    }

    // the side panel
    sideContent(nullptr);
    sideScrollY = juce::jlimit(0, juce::jmax(0, sideContentH - sideList.getHeight()), sideScrollY);

    hits.push_back({ {}, site, 0, 0 });
    hits.push_back({ {}, updNote, 0, 0 });
}

void MainComponent::relayout() {
    layout();
    repaint();
}

juce::Rectangle<int> MainComponent::onScreen(const Hit& h) const {
    if (h.region == 1) return h.r.translated(0, HEADER - mainScrollY);
    if (h.region == 2) return h.r.translated(0, -sideScrollY);
    return h.r;
}

const MainComponent::Hit* MainComponent::hitAt(juce::Point<int> p) const {
    for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
        if (it->region == 1 && !mainRect().contains(p)) continue;
        if (it->region == 2 && !sideList.contains(p)) continue;
        if (it->r.isEmpty()) continue;
        if (onScreen(*it).contains(p)) return &*it;
    }
    return nullptr;
}

// ---- what a card says ------------------------------------------------------------------------------------------------

MainComponent::RowState MainComponent::rowState(const ItemDef& it) const {
    const auto& p = Look::get().pal();
    RowState s;
    s.statusColour = p.sub;
    const Remote* r = remoteOf(it);
    const bool watched = it.source == "url" && it.detect != "manual";
    if (it.isFiles()) s.top = "r" + juce::String(it.rev);
    else if (r != nullptr && r->state == 1 && r->version.isNotEmpty()) s.top = shownVersion(r->version);
    else if (it.source == "url" && it.detect == "manual" && it.version.isNotEmpty()) s.top = shownVersion(it.version);
    else s.top = watched ? juce::String() : kDash;

    const auto iit = installed.find(it.id);
    const InstalledInfo* in = iit == installed.end() ? nullptr : &iit->second;

    bool available = false;
    if (it.isFiles()) available = r == nullptr || r->state != 2;
    else if (it.source == "url") available = it.link.isNotEmpty() && !(r != nullptr && r->state == 2 && r->error.contains("web page"));
    else available = r != nullptr && r->state == 1 && r->asset.isNotEmpty();
    if (!available) {
        if (r == nullptr || r->state == 0) s.status = "Checking" + kEllipsis;
        else if (r->error.contains("web page")) { s.status = "Link is a web page"; s.statusColour = p.redText; }
        else if (r->error == "no release") s.status = "No release yet";
        else if (r->error == "no installer for this system") s.status = "Not for this system";
        else if (r->error == "GitHub limit") s.status = "GitHub busy, try later";
        else s.status = "No answer";
        return s;
    }
    s.selectable = true;
    if (detecting || in == nullptr) { s.status = "Looking" + kEllipsis; return s; }
    if (!in->present) { s.status = "Not installed"; s.statusColour = p.accent; s.needed = true; return s; }

    // installed without Assembler (no record to compare with): up to date when it was put on this computer after
    // the newest file went online. (Older than that: Assembler can't tell, so it just says "Installed".)
    // (2026-12-13, PR #1. Never a false "Update": when in doubt it says "Installed".)
    const bool installedAfterOnline = in->since != juce::Time() && r != nullptr && r->state == 1 && r->fileDate != juce::Time()
                                      && in->since >= r->fileDate;
    const auto upToDate = [&] { s.status = "Up to date"; s.statusColour = p.green; s.check = true; return s; };
    // installed, but Assembler can't tell whether it is the newest: green as well (Bernd: everything that is there is green;
    // 2026-12-14, PR #8 - before, it was grey, e.g. Kilohearts)
    const auto installedHere = [&] { s.status = "Installed"; s.statusColour = p.green; s.check = true; return s; };

    bool update = false;
    if (it.isFiles()) {
        if (in->record.rev < it.rev) update = true;
        else if (r != nullptr && r->state == 1 && r->stamp.isNotEmpty() && in->record.stamp.isNotEmpty() && r->stamp != in->record.stamp) update = true;
    } else if (watched) {
        if (r != nullptr && r->state == 1 && r->stamp.isNotEmpty() && in->record.stamp.isNotEmpty() && r->stamp != in->record.stamp) update = true;
        else if (!in->record.exists && installedAfterOnline) return upToDate();
        else if (!in->record.exists || r == nullptr || r->state != 1) return installedHere();
    } else if (r != nullptr && r->state == 1 && r->version.isNotEmpty() && in->version.isNotEmpty() && newer(r->version, in->version)) update = true;
    // Why (2026-12-21, ReaPack wish): REAPER extensions remember which file they got ("platform darwin64"). When the Mac's
    // REAPER changed (Intel-only -> universal), the other file is needed: "Update". Only records with such a note count,
    // so SWS installed by older Assembler versions never shows a false "Update".
    else if (r != nullptr && r->state == 1 && r->stamp.startsWith("platform ") && in->record.stamp.startsWith("platform ")
             && r->stamp != in->record.stamp) update = true;
    else if (it.source == "url" && it.version.isNotEmpty() && in->version.isNotEmpty() && newer(it.version, in->version)) update = true;
    else if (in->version.isEmpty()) { if (installedAfterOnline) return upToDate(); return installedHere(); }

    if (update) { s.dot = true; s.statusColour = p.redText; s.needed = true; s.status = "Update"; return s; }
    s.status = "Up to date"; s.statusColour = p.green; s.check = true;
    return s;
}

juce::String MainComponent::beforeText(const ItemDef& it) const {
    const bool win = onWindows();
    const auto iit = installed.find(it.id);
    const bool present = iit != installed.end() && iit->second.present;
    if (it.isFiles()) return "Assembler saves a backup first (in a folder you choose), then copies the course files into REAPER.";
    if (it.installType == "dylib" || it.installType == "dll") return "Assembler copies it into your REAPER folder. Please quit REAPER first.";
    // (2026-12-21, Bernd's wish: say before the run that the plug-ins are installed by the student, not by Assembler)
    if (it.id == "kilohearts") return juce::String(win ? "" : "Your Mac asks for your password. ")
                                      + "Then the Kilohearts Installer opens. In it you install the plug-ins yourself, Assembler shows you how.";
    if (it.isPlugin() && snap.knownFor(it) != nullptr)
        return present && iit->second.version.isNotEmpty() ? "Replaces your version " + shownVersion(iit->second.version) + ". Takes a few seconds."
                                                           : juce::String("Installs in a few seconds.");
    if (it.isPlugin()) return "A small installer runs in the background.";
    return win ? it.name + " installs by itself. Windows asks for permission."
               : "Your Mac asks for your password. " + it.name + " installs by itself.";
}

juce::String MainComponent::removeText(const ItemDef& it) const {
    // (2026-12-22: Windows can ask too, see removeElevated in Runner.cpp)
    if (it.isPlugin()) return juce::String("Removes the plug-in. Your presets stay.") + (onWindows() ? " Windows may ask for permission." : "");
    if (it.installType == "dylib" || it.installType == "dll") return "Removes the extension from your REAPER folder.";
    if (it.isFiles()) return "Takes out the files and shortcuts Assembler added. Your own stay.";
    if (it.id == "kilohearts") return "Removes the installer app and its plug-ins. Your account stays.";
    return onWindows() ? "Runs its own uninstaller. Your settings stay. Windows asks for permission." : "Moves the app to the Trash. Your account stays.";
}

// ---- the green bar (Bernd's message, or a newer Assembler) -------------------------------------------------------------------

MainComponent::BarSpec MainComponent::barSpec() const {
    BarSpec b;
    if (barKind() == bernd) {
        b.bold = snap.manifest.message.title;
        b.rest = " " + snap.manifest.message.body;
        b.go = updatesWaiting() > 0; b.goLabel = "Update"; b.later = true; b.notes = snap.manifest.message.notes.isNotEmpty();
        return b;
    }
    if (barKind() != selfBar || !self) return b;
    const auto st = self->state();
    const juce::String v = shownVersion(self->tag());
    switch (st) {
        case SelfUpdate::downloading:
            b.bold = "Downloading Assembler " + v + kEllipsis; b.rest = " Please keep Assembler open.";
            b.progress = true; b.prog = juce::jmax(0.0, self->progress()); break;
        case SelfUpdate::installing:
            b.bold = "Updating Assembler to " + v + kEllipsis; b.rest = " Putting the new Assembler in place. See you in a second.";
            b.progress = true; b.indeterminate = true; break;
        case SelfUpdate::downloaded:
            b.bold = "Assembler " + v + " is downloaded."; b.rest = " Install it when you are ready.";
            b.go = true; b.goLabel = "Install now"; break;
        case SelfUpdate::failed:
            b.bold = "The update didn't work."; b.rest = " Reason: " + self->error() + ".";
            b.go = true; b.goLabel = "Try again"; b.later = true; b.notes = true; break;
        default:
            b.bold = "Assembler " + v + " is here!"; b.rest = " Update in one click.";
            b.go = true; b.goLabel = "Update now"; b.later = true; b.notes = true; break;
    }
    return b;
}

// ---- painting ----------------------------------------------------------------------------------------------------------

void MainComponent::paintCheckbox(juce::Graphics& g, juce::Rectangle<float> r, bool on, bool enabled, bool danger) {
    const auto& p = Look::get().pal();
    const float a = enabled ? 1.0f : 0.3f;
    const auto c = danger ? p.redText : p.accent;
    if (on) {
        g.setColour(c.withMultipliedAlpha(a));
        g.fillRoundedRectangle(r, r.getWidth() * 0.25f);
        drawCheck(g, r.reduced(r.getWidth() * 0.2f), juce::Colours::white.withMultipliedAlpha(a), juce::jmax(1.4f, r.getWidth() * 0.1f));
    } else {
        g.setColour(p.sub.withMultipliedAlpha(a));
        g.drawRoundedRectangle(r.reduced(0.75f), r.getWidth() * 0.25f, 1.5f);
    }
}

// a plain icon for items without their own: a box
static void drawBoxGlyph(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    const float k = juce::jmax(0.4f, r.getWidth() / 34.0f);
    const auto b = r.withSizeKeepingCentre(16 * k, 16 * k);
    const float x = b.getX(), y = b.getY();
    juce::Path p;
    p.startNewSubPath(x + 8 * k, y + 0.8f * k); p.lineTo(x + 14.5f * k, y + 4 * k); p.lineTo(x + 14.5f * k, y + 12 * k); p.lineTo(x + 8 * k, y + 15.2f * k);
    p.lineTo(x + 1.5f * k, y + 12 * k); p.lineTo(x + 1.5f * k, y + 4 * k); p.closeSubPath();
    p.startNewSubPath(x + 1.8f * k, y + 4.2f * k); p.lineTo(x + 8 * k, y + 7.4f * k); p.lineTo(x + 14.2f * k, y + 4.2f * k);
    p.startNewSubPath(x + 8 * k, y + 7.4f * k); p.lineTo(x + 8 * k, y + 15 * k);
    g.setColour(c);
    g.strokePath(p, juce::PathStrokeType(1.4f * k, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void MainComponent::paintThumb(juce::Graphics& g, const ItemDef& it, juce::Rectangle<float> r, float radius) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const auto icon = snap.icons.count(it.id) ? snap.icons.at(it.id) : juce::Image();
    if (icon.isValid()) {
        juce::Graphics::ScopedSaveState ss(g);
        juce::Path clip; clip.addRoundedRectangle(r, radius);
        g.reduceClipRegion(clip, {});
        g.setColour(juce::Colours::black);   // (an image is drawn with the opacity of the current colour)
        g.drawImage(icon, r, juce::RectanglePlacement::centred);
    } else {
        g.setColour(p.line);
        g.fillRoundedRectangle(r, radius);
        drawBoxGlyph(g, r, p.sub);
    }
    g.setColour(p.line);
    g.drawRoundedRectangle(r.reduced(0.5f), radius, 1.0f);
}

void MainComponent::paintCard(juce::Graphics& g, int index, juce::Rectangle<float> r) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const auto& it = snap.manifest.items[(size_t)index];
    const auto s = rowState(it);
    const bool choosing = mode == picking;
    const bool sel = cardClickable(it);
    const bool on = choosing && sel && isTicked(it);
    const bool rm = scope == rmScope && choosing;
    const bool hover = hoverKind == card && hoverIndex == index && sel;
    const auto accent = rm ? p.redText : p.accent;
    const float k = u;

    g.setColour(on ? accent.withAlpha(rm ? 0.07f : (L.isDark() ? 0.14f : 0.07f)) : hover ? p.accent.withAlpha(L.isDark() ? 0.08f : 0.05f) : p.bg);
    g.fillRoundedRectangle(r, 12 * k);
    // the frame: blue when ticked, red when there is an update, green when it is on this computer and needs nothing
    g.setColour(on ? accent : (choosing && s.dot) ? p.redText : (choosing && s.check) ? p.green : p.line);
    g.drawRoundedRectangle(r.reduced(0.75f), 12 * k, 1.5f);

    paintThumb(g, it, { r.getX() + 12 * k, r.getY() + 12 * k, 54 * k, 54 * k }, 13 * k);
    const float cb = juce::jmax(13.0f, 20 * k);
    paintCheckbox(g, { r.getRight() - 9 * k - cb, r.getY() + 9 * k, cb, cb }, on, sel, rm);

    g.setColour(p.ink);
    g.setFont(L.sans(juce::jmax(10.0f, 14 * k), 700));
    g.drawText(it.name, juce::Rectangle<float>(r.getX() + 12 * k, r.getY() + 72 * k, r.getWidth() - 20 * k, 20 * k), juce::Justification::centredLeft, true);
    g.setColour(p.sub);
    g.setFont(L.sans(juce::jmax(9.0f, 11.5f * k)));
    g.drawFittedText(it.what, juce::Rectangle<float>(r.getX() + 12 * k, r.getY() + 93 * k, r.getWidth() - 20 * k, 30 * k).toNearestInt(),
                     juce::Justification::topLeft, 2, 1.0f);

    // footer: status left, newest version right
    juce::String st = s.status;
    juce::Colour sc = s.statusColour;
    bool check = s.check, dot = s.dot;
    if (mode != picking && mode != confirm && runStatus.count(it.id)) {
        const auto& rs = runStatus.at(it.id);
        check = dot = false;
        switch (rs.phase) {
            case ItemStatus::waiting:     st = "Waiting"; sc = p.sub; break;
            case ItemStatus::downloading: st = "Downloading " + juce::String(juce::roundToInt(juce::jmax(0.0, rs.progress) * 100)) + "%"; sc = p.accent; break;
            case ItemStatus::installing:  st = runUninstall ? "Removing" + kEllipsis : "Working" + kEllipsis; sc = p.accent; break;
            case ItemStatus::done:        st = runUninstall ? "Removed" : "Done"; sc = p.green; check = true; break;
            case ItemStatus::failed:      st = "Didn't work"; sc = p.redText; break;
            case ItemStatus::cancelled:   st = "Cancelled"; sc = p.sub; break;
        }
    } else if (mode != picking && mode != confirm) { st = s.status; }
    const float fy = r.getBottom() - 8 * k - 18 * k, fh = 18 * k, fx = r.getX() + 12 * k;
    const auto sf = L.sans(juce::jmax(9.0f, 11.5f * k), 600);
    const bool showVer = k >= 0.72f && s.top.isNotEmpty();
    const auto mf = L.mono(juce::jmax(9.0f, 11.0f * k));
    const float vw = showVer ? textW(mf, s.top) + 2 : 0.0f;
    float x = fx;
    if (dot) { g.setColour(p.red); g.fillEllipse(x, fy + fh / 2 - 3.5f * k, 7 * k, 7 * k); x += 12 * k; }
    if (check) { drawCheck(g, { x, fy + fh / 2 - 5.5f * k, 12 * k, 11 * k }, sc, 1.6f); x += 16 * k; }
    g.setColour(sc);
    g.setFont(sf);
    g.drawText(st, juce::Rectangle<float>(x, fy, r.getRight() - 10 * k - vw - 4 - x, fh), juce::Justification::centredLeft, true);
    if (showVer) {
        g.setColour(p.sub);
        g.setFont(mf);
        g.drawText(s.top, juce::Rectangle<float>(r.getRight() - 10 * k - vw, fy, vw, fh), juce::Justification::centredRight, false);
    }
}

void MainComponent::paintBar(juce::Graphics& g, juce::Rectangle<int> r) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const auto b = barSpec();
    const auto box = r.toFloat();
    g.setColour(p.green.withAlpha(L.isDark() ? 0.12f : 0.08f));
    g.fillRoundedRectangle(box, 10.0f);
    g.setColour(p.green);
    g.drawRoundedRectangle(box.reduced(0.75f), 10.0f, 1.5f);
    // the buttons, right to left
    float right = (float)r.getRight() - 8;
    const int dy = HEADER - mainScrollY;
    for (auto& h : hits) {
        if (h.region != 1 || (h.kind != barGo && h.kind != barLater && h.kind != barNotes)) continue;
        const auto hr = h.r.toFloat();
        if (h.kind == barGo) {
            g.setColour((L.isDark() ? juce::Colour(0xff2f9a62) : juce::Colour(0xff2b8f5a)).withMultipliedAlpha(hoverKind == barGo ? 0.88f : 1.0f));
            g.fillRoundedRectangle(hr, 7.0f);
            g.setColour(juce::Colours::white);
            g.setFont(L.sans(13.0f, 700));
            g.drawText(b.goLabel, hr, juce::Justification::centred, false);
        } else if (h.kind == barLater) {
            g.setColour(hoverKind == barLater ? p.ink : p.sub);
            g.setFont(L.sans(13.0f, 600));
            // Bernd's message: Update or Cancel (a newer Assembler: Update or Later)
            g.drawText(barKind() == bernd ? "Cancel" : "Later", hr, juce::Justification::centred, false);
        } else {
            g.setColour(hoverKind == barNotes ? p.ink : p.green);
            g.setFont(L.sans(13.0f, 600));
            g.drawText("What's new", hr, juce::Justification::centred, false);
        }
        right = juce::jmin(right, hr.getX() - 4);
    }
    juce::ignoreUnused(dy);
    float pgW = 0;
    if (b.progress) {
        pgW = 150;
        const auto bar = juce::Rectangle<float>(box.getRight() - 16 - pgW, box.getCentreY() - 3, pgW, 6);
        g.setColour(p.barBg); g.fillRoundedRectangle(bar, 3);
        g.setColour(p.green);
        if (b.indeterminate) {
            const float ph = (float)((juce::Time::getMillisecondCounter() % 1100) / 1100.0);
            const float tri = ph < 0.5f ? ph * 2 : (1 - ph) * 2;
            g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * 0.4f).withX(bar.getX() + bar.getWidth() * 0.6f * tri), 3);
        } else g.fillRoundedRectangle(bar.withWidth((float)(bar.getWidth() * b.prog)), 3);
        right = bar.getX() - 12;
    }
    const float tx = box.getX() + 14, tw = right - tx - 8;
    const auto bf = L.sans(13.0f, 700), rf = L.sans(13.0f);
    const float bw = textW(bf, b.bold);
    g.setColour(p.ink);
    g.setFont(bf);
    g.drawText(b.bold, juce::Rectangle<float>(tx, box.getY(), juce::jmin(bw + 2, tw), box.getHeight()), juce::Justification::centredLeft, true);
    if (tw > bw + 20) {
        g.setFont(rf);
        g.drawText(b.rest, juce::Rectangle<float>(tx + bw, box.getY(), tw - bw, box.getHeight()), juce::Justification::centredLeft, true);
    }
}

void MainComponent::paintCards(juce::Graphics& g) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const auto mr = mainRect();
    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(mr);
    g.setOrigin(0, HEADER - mainScrollY);
    if (!barBox.isEmpty()) paintBar(g, barBox);
    for (auto& h : heads) {
        g.setColour(p.sub);
        g.setFont(L.sans(11.5f, 700));
        g.drawText(h.title, h.r.getX(), h.r.getY() + 9, h.r.getWidth(), 16, juce::Justification::centredLeft, true);
    }
    for (auto& b : boxes) paintCard(g, b.item, b.r);
    if (boxes.empty()) {
        const juce::String q = searchBox.getText().trim();
        g.setColour(p.ink);
        g.setFont(L.sans(16.0f, 700));
        const int cy = 90;
        if (!q.isEmpty()) {
            g.drawText("Nothing found for \"" + q + "\"", 0, cy, mr.getWidth(), 24, juce::Justification::centred, true);
            g.setColour(p.sub);
            g.setFont(L.sans(13.5f));
            g.drawText("Try a shorter word, or search by what it does, for example \"eq\", \"noise\" or \"shortcuts\".", 0, cy + 28, mr.getWidth(), 22, juce::Justification::centred, true);
        } else {
            g.setColour(p.sub);
            g.setFont(L.sans(13.5f));
            g.drawText(snap.loading || detecting ? "Looking for what is available" + kEllipsis
                       : snap.problem.isNotEmpty() ? snap.problem : juce::String("Nothing to show yet."), 40, cy, mr.getWidth() - 80, 44, juce::Justification::centred, true);
        }
    } else if (snap.problem.isNotEmpty() && mode == picking) {
        g.setColour(p.redText);
        g.setFont(L.sans(12.5f, 600));
        g.drawFittedText(snap.problem, PAD, mainContentH - 6, mr.getWidth() - 2 * PAD, 34, juce::Justification::centredLeft, 2);
    }
}

void MainComponent::paintHeader(juce::Graphics& g) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    if (auto* d = L.appIcon()) d->drawWithin(g, { (float)PAD, 16, 42, 42 }, juce::RectanglePlacement::centred, 1.0f);
    g.setColour(p.ink);
    g.setFont(L.sans(21.0f, 700));
    g.drawText("Assembler", 76, 16, 120, 42, juce::Justification::centredLeft, false);
    const bool canRefresh = mode != running && !offline;
    drawRefresh(g, refreshRect().toFloat(), (hoverKind == refresh && canRefresh ? p.ink : p.sub).withMultipliedAlpha(canRefresh ? 1.0f : 0.4f));
    // the search field
    const auto sr = searchRect().toFloat();
    const bool focus = searchBox.hasKeyboardFocus(true);
    g.setColour(focus ? p.accent : p.line);
    g.drawRoundedRectangle(sr.reduced(0.75f), 10.0f, 1.5f);
    {
        const auto c = (focus ? p.accent : p.sub);
        const float mx = sr.getX() + 12, my = sr.getCentreY();
        juce::Path m; m.addEllipse(mx, my - 7, 11, 11); m.startNewSubPath(mx + 9.5f, my + 3.5f); m.lineTo(mx + 14, my + 8);
        g.setColour(c);
        g.strokePath(m, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    if (searchBox.getText().isNotEmpty()) {
        const auto cx = juce::Rectangle<float>(sr.getRight() - 32, sr.getY() + 7, 24, 24);
        g.setColour(p.line); g.fillEllipse(cx);
        g.setColour(p.sub);
        const auto c = cx.getCentre();
        juce::Path x; x.startNewSubPath(c.x - 4, c.y - 4); x.lineTo(c.x + 4, c.y + 4); x.startNewSubPath(c.x + 4, c.y - 4); x.lineTo(c.x - 4, c.y + 4);
        g.strokePath(x, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    // the school: logo top right with its caption underneath
    const auto logo = L.logo();
    if (logo.isValid()) {
        const float h = 34.0f, w = h * (float)logo.getWidth() / (float)logo.getHeight();
        g.drawImage(logo, juce::Rectangle<float>((float)(getWidth() - PAD) - w, 11, w, h), juce::RectanglePlacement::centred);
    }
    g.setColour(p.sub);
    g.setFont(L.sans(11.0f));
    g.drawText("Audiotools Assembler for HTL Spengergasse", getWidth() - PAD - 300, 50, 300, 14, juce::Justification::centredRight, false);
    g.setColour(p.line);
    g.fillRect(0, HEADER - 1, getWidth(), 1);
}

void MainComponent::paintFooter(juce::Graphics& g) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const int fy = getHeight() - FOOTER;
    g.setColour(p.line);
    g.fillRect(0, fy, getWidth(), 1);
    g.setFont(L.sans(11.5f));
    g.setColour(p.sub);
    g.drawText("V " ADA_VERSION_SHOWN " - developed with AI assistance", PAD, fy + 1, 320, FOOTER - 1, juce::Justification::centredLeft, false);

    const juce::String school = "HTL Spengergasse";
    const float sw = textW(L.sans(11.5f), school);
    const float sx = (float)(getWidth() - PAD) - sw;
    g.setColour(hoverKind == site ? p.ink : p.sub);
    g.drawText(school, juce::Rectangle<float>(sx, (float)fy + 1, sw + 2, (float)FOOTER - 1), juce::Justification::centredLeft, false);
    for (auto& h : hits) if (h.kind == site) h.r = { (int)sx - 4, fy + 6, (int)sw + 8, 22 };

    juce::String txt;
    juce::Colour col = p.ink;
    enum { nothing, okMark, blink, ring, solid } style = nothing;
    bool clickable = false;
    if (self) {
        const juce::String v = shownVersion(self->tag());
        switch (self->state()) {
            case SelfUpdate::upToDate:    txt = "Assembler is up to date"; col = p.sub; style = okMark; break;
            case SelfUpdate::newerOut:    txt = "Assembler " + v + " is out"; style = blink; clickable = true; break;
            case SelfUpdate::downloading: txt = "Downloading " + v + kEllipsis + " " + juce::String(juce::roundToInt(juce::jmax(0.0, self->progress()) * 100)) + "%"; style = ring; break;
            case SelfUpdate::downloaded:  txt = v + " downloaded"; style = solid; clickable = true; break;
            case SelfUpdate::installing:  txt = "Installing " + v + kEllipsis; style = ring; break;
            case SelfUpdate::failed:      txt = "Update failed"; col = p.redText; style = solid; clickable = true; break;
            default: break;
        }
    }
    for (auto& h : hits) if (h.kind == updNote) h.r = {};
    if (txt.isEmpty()) return;
    const auto f = L.sans(11.5f, style == okMark ? 400 : 600);
    const float tw = textW(f, txt);
    const float mark = style == nothing ? 0.0f : 15.0f;
    const float tx = sx - 22 - tw;
    g.setColour(col);
    g.setFont(f);
    g.drawText(txt, juce::Rectangle<float>(tx, (float)fy + 1, tw + 2, (float)FOOTER - 1), juce::Justification::centredLeft, false);
    const float cy = (float)fy + FOOTER / 2.0f + 0.5f;
    if (style == okMark) drawCheck(g, { tx - mark, cy - 5.5f, 12, 11 }, p.green, 1.6f);
    else if (style == ring) { g.setColour(p.red); g.drawEllipse(tx - 13.0f, cy - 4.0f, 8, 8, 1.5f); }
    else if (style == solid || (style == blink && blinkOn)) { g.setColour(p.red); g.fillEllipse(tx - 13.0f, cy - 4.0f, 8, 8); }
    if (clickable) for (auto& h : hits) if (h.kind == updNote) h.r = { (int)(tx - mark - 4), fy + 6, (int)(tw + mark + 12), 22 };
}

void MainComponent::paint(juce::Graphics& g) {
    const auto& p = Look::get().pal();
    g.fillAll(p.bg);
    paintHeader(g);
    paintCards(g);
    // a thin scroll bar for the cards when more apps are added than fit
    const auto mr = mainRect();
    if (mainContentH > mr.getHeight() && mr.getHeight() > 0) {
        const float frac = (float)mr.getHeight() / (float)mainContentH;
        const float h = juce::jmax(30.0f, mr.getHeight() * frac);
        const float y = (float)mr.getY() + (mr.getHeight() - h) * ((float)mainScrollY / (float)juce::jmax(1, mainContentH - mr.getHeight()));
        g.setColour(p.sub.withAlpha(0.35f));
        g.fillRoundedRectangle((float)mr.getRight() - 8, y + 3, 4, h - 6, 2);
    }
    paintSide(g);
    paintFooter(g);
}

// ---- the side panel ------------------------------------------------------------------------------------------------------

void MainComponent::paintSide(juce::Graphics& g) {
    const auto& p = Look::get().pal();
    const auto sr = sideRect();
    g.setColour(p.line);
    g.fillRect(sr.getX(), sr.getY(), 1, sr.getHeight());
    sideContent(&g);
}

int MainComponent::currentQueueIndex() const {
    int firstWaiting = -1, last = 0;
    for (int i = 0; i < (int)runQueue.size(); i++) {
        const auto f = runStatus.find(runQueue[(size_t)i]);
        if (f == runStatus.end()) continue;
        if (f->second.phase == ItemStatus::downloading || f->second.phase == ItemStatus::installing) return i;
        if (f->second.phase == ItemStatus::waiting && firstWaiting < 0) firstWaiting = i;
        if (f->second.phase == ItemStatus::done || f->second.phase == ItemStatus::failed) last = i;
    }
    return firstWaiting >= 0 ? firstWaiting : last;
}

void MainComponent::sideContent(juce::Graphics* g) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const auto sr = sideRect();
    const int x0 = sr.getX(), px = x0 + PAD, pw = SIDE_W - 2 * PAD;
    const auto add = [&](juce::Rectangle<int> r, Kind k, int idx, int region = 0) { if (g == nullptr) hits.push_back({ r, k, idx, region }); };
    const bool rm = scope == rmScope, choosing = mode == picking, confirming = mode == confirm;
    const auto pk = picked();
    const int n = (int)pk.size();
    if (g == nullptr) stepKeys.clear();

    // is there anything the user could tick? (then "nothing picked" is their choice, not "up to date")
    bool anyEligible = false;
    for (auto i : allItems()) anyEligible = anyEligible || eligible(snap.manifest.items[(size_t)i]);

    int failed = 0;
    for (auto& [id, s] : runStatus) if (s.phase == ItemStatus::failed) failed++;

    // ---- the words on top
    juce::String ttl, lead;
    const auto mb = [&] { return juce::jmax(1, juce::roundToInt((double)pickedBytes() / (1024.0 * 1024.0))); };
    if (confirming) { ttl = "Remove " + juce::String(n) + (n == 1 ? " item" : " items") + " from this computer?"; lead = makePlan(true).backup ? "Assembler saves a backup first. Your presets, projects and settings stay." : "Your presets, projects and settings stay."; }
    else if (choosing && rm) { ttl = n ? juce::String(n) + (n == 1 ? " item" : " items") + " to uninstall" : juce::String("Pick what to remove");
                               lead = n ? "Your own settings and projects stay." : "Tick the installed items you want to remove."; }
    else if (choosing && !n && anyEligible && scope == selScope) { ttl = "Nothing picked";
                                              lead = "Tick what you want to install, or click Update all or Install all."; }
    else if (choosing && scope == updScope) { ttl = n ? juce::String(n) + (n == 1 ? " update" : " updates") + " ready" : juce::String("Everything is up to date");
                                              lead = n ? "Download about " + juce::String(mb()) + " MB" + kDot + "needs internet" : juce::String("No updates right now."); }
    else if (choosing) { ttl = n ? juce::String(n) + (n == 1 ? " item" : " items") + " ready to install" : juce::String("Everything is up to date");
                         lead = n ? "Download about " + juce::String(mb()) + " MB" + kDot + "needs internet" : juce::String("Nothing to do right now."); }
    else if (mode == running) { ttl = "Step " + juce::String(currentQueueIndex() + 1) + " of " + juce::String((int)runQueue.size());
                                lead = "Please keep Assembler open. You can watch what happens here."; }
    else if (mode == after) { ttl = runUninstall ? "Removed. Please restart REAPER." : "Installed. A few things are left.";
                              lead = runUninstall ? "REAPER keeps using what you removed until it starts again." : "Please do these steps in this order."; }
    else { ttl = failed ? "Some steps didn't work" : runUninstall ? "All removed" : "All done";
           lead = failed ? (seriousFailures() ? juce::String("Assembler wrote down every step in a log. Send it to support, so we can see what went wrong.")
                                              : juce::String("Next to each item it says what to do. If it still doesn't work, send the log to support."))
                         : runUninstall ? "Everything you picked was removed from this computer." : "Everything you picked is installed. Open your DAW and have fun."; }

    int y = sr.getY();
    if (choosing || showsResult()) {   // (the tabs also next to a result, none of them active: see cardClickable)
        y += 14;
        const char* names[] = { "Selected", "Update all", "Install all", "Uninstall" };
        const float segW = (float)pw / 4.0f;
        const juce::Rectangle<float> box((float)px, (float)y, (float)pw, 30.0f);
        if (g != nullptr) {
            g->setColour(p.line);
            g->drawRoundedRectangle(box.reduced(0.6f), 8.0f, 1.2f);
            juce::Graphics::ScopedSaveState ss(*g);
            juce::Path clip; clip.addRoundedRectangle(box.reduced(0.6f), 7.5f);
            g->reduceClipRegion(clip, {});
            for (int i = 0; i < 4; i++) {
                const juce::Rectangle<float> seg((float)px + i * segW, (float)y, segW, 30.0f);
                const bool act = choosing && (int)scope == i;
                if (act) { g->setColour(i == 3 ? p.redText : p.accent); g->fillRect(seg); }
                else if (i > 0 && !(choosing && (int)scope == i - 1)) { g->setColour(p.line); g->fillRect(seg.getX(), seg.getY(), 1.0f, seg.getHeight()); }
                g->setColour(act ? juce::Colours::white : hoverKind == scopeBtn && hoverIndex == i ? p.ink : p.sub);
                g->setFont(L.sans(12.0f, 700));
                g->drawText(names[i], seg, juce::Justification::centred, false);
            }
        }
        for (int i = 0; i < 4; i++) add({ px + (int)(i * segW), y, (int)segW, 30 }, scopeBtn, i);
        y += 30 + 14;
    } else y += 18;
    // "Untick all" on the right of the title, while something is picked (2026-12-14, PR #6)
    if (choosing && n > 0) {
        const juce::String ul = "Untick all";
        const int uw = (int)textW(L.sans(12.0f, 700), ul) + 8;
        const juce::Rectangle<int> ur(px + pw - uw, y, uw, 22);
        add(ur, untickAll, 0);
        if (g != nullptr) {
            g->setColour(hoverKind == untickAll ? p.ink : (rm ? p.redText : p.accent));
            g->setFont(L.sans(12.0f, 700));
            g->drawText(ul, ur, juce::Justification::centredRight, false);
        }
        y += (int)para(g, ttl, 17.0f, p.ink, (float)px, (float)y, (float)(pw - uw - 8), true) + 3;
    } else y += (int)para(g, ttl, 17.0f, p.ink, (float)px, (float)y, (float)pw, true) + 3;
    y += (int)para(g, lead, 12.5f, p.sub, (float)px, (float)y, (float)pw) + 12;
    // after errors: the log box, right under the title. Red, and blinking a few times, only for serious problems.
    // Why: PR #5 (2026-12-14, version 0.1.14 beta) added it so support gets the log; Bernd found the blinking distracting,
    // so PR #7 (same day, 0.1.16 beta) keeps it red and blinking only for serious failures, about 6 seconds.
    const bool logBox = mode == finished && failed > 0;
    const bool serious = logBox && seriousFailures() > 0;
    const juce::String logText = savedLog.existsAsFile() ? "Saved: " + savedLog.getFileName() : "To " + juce::String(kSupport);
    const int logBoxY = y, logBoxH = 14 + 18 + 18 + 10 + 34 + 14;
    if (logBox) y += logBoxH + 12;
    const int listTop = y;

    // ---- the block at the bottom (its height first)
    const juce::String goodText = "Assembler removes only what you picked. Your presets, projects and settings stay.";
    // Why (2026-12-22, Bernd's wish): removing always asked for a backup folder, there was no way to say no. Now the same
    // tick as for installing is here too (one setting for both), when something from REAPER's folder is picked.
    const bool rmBackup = choosing && rm && touchesReaper();
    const juce::String hintText = !n && choosing ? juce::String()
        : choosing ? (rm ? "Quit your DAW first. Assembler asks once more before it removes anything."
                         : "Quit your DAW first. Assembler installs one item after the other and tells you what to do.")
        : mode == after ? "You can close Assembler and come back to these steps later." : juce::String();
    const bool hasHint = choosing || mode == after;
    const int hintH = hasHint ? juce::jmax(32, (int)para(nullptr, hintText, 12.0f, p.sub, 0, 0, (float)pw)) : 0;
    int bh = 10 + 12 + 38 + 14;
    if (hasHint) bh += hintH + 8;
    // the optional license button, only while REAPER is installed and has no license yet (2026-12-21, request)
    // (and again when Bernd put in next year's license: "Update REAPER license", 2026-12-21, request)
    const bool licHere = choosing && !rm && reaperHere() && (!reaperActivated() || newLicenseWaiting());
    if (licHere) bh += 10 + 34;
    if (choosing && !rm) { if (anyChips()) bh += 10 + 18 + 26; if (anyFiles()) bh += 10 + 56 + (shortcutItems().empty() ? 0 : 42); }
    if (choosing && rm) bh += 10 + 18 + (int)para(nullptr, goodText, 12.5f, p.sub, 0, 0, (float)pw) + (rmBackup ? 8 + 28 : 0);
    const int by = juce::jmax(listTop + 60, sr.getBottom() - bh);

    int yy = by;
    if (licHere) {
        yy += 10;
        const juce::Rectangle<int> r(px, yy, pw, 34);
        add(r, licBtn, 0);
        if (g != nullptr) {
            g->setColour(p.line); g->drawRoundedRectangle(r.toFloat().reduced(0.6f), 8.0f, 1.2f);
            g->setColour(p.ink.withMultipliedAlpha(hoverKind == licBtn ? 0.8f : 1.0f));
            g->setFont(L.sans(13.5f, 700));
            g->drawText(newLicenseWaiting() ? "Update REAPER license" : "Enter REAPER license", r, juce::Justification::centred, false);
        }
        yy += 34;
    }
    const auto extraRow = [&](int i, const char* id, const char* title) {
        add({ px, yy, pw, 28 }, extra, i);
        if (g != nullptr) {
            paintCheckbox(*g, { (float)px, (float)yy + 4, 20, 20 }, extrasOn.count(id) && extrasOn.at(id), true, false);
            g->setColour(p.ink);
            g->setFont(L.sans(13.0f));
            g->drawText(title, px + 30, yy, pw - 30, 28, juce::Justification::centredLeft, true);
        }
        yy += 28;
    };
    if (choosing && !rm) {
        if (anyChips()) {
            yy += 10;
            if (g != nullptr) { g->setColour(p.sub); g->setFont(L.sans(11.5f, 700)); g->drawText("Plug-in formats", px, yy, pw, 18, juce::Justification::centredLeft, false); }
            yy += 18;
            const auto fh = formatsHere();
            int cx = px;
            for (int i = 0; i < fh.size(); i++) {
                const juce::Rectangle<int> r(cx, yy, 62, 26);
                add(r, chip, i);
                if (g != nullptr) {
                    const bool on = formats.count(fh[i]) > 0;
                    g->setColour(on ? p.accent : p.line);
                    g->drawRoundedRectangle(r.toFloat().reduced(0.6f), 7.0f, 1.2f);
                    if (on) { g->setColour(p.accent.withAlpha(L.isDark() ? 0.14f : 0.07f)); g->fillRoundedRectangle(r.toFloat().reduced(1.0f), 6.5f); }
                    g->setColour(on ? p.accent : p.sub);
                    g->setFont(L.sans(12.5f, 700));
                    g->drawText(formatLabel(fh[i]), r, juce::Justification::centred, false);
                }
                cx += 70;
            }
            yy += 26;
        }
        if (anyFiles()) {
            yy += 10;
            extraRow(0, "backup", "Back up my REAPER settings first");
            extraRow(1, "keepkeys", "Keep my own shortcuts when updating");
            if (!shortcutItems().empty()) {
                yy += 8;
                const juce::Rectangle<int> r(px, yy, pw, 34);
                add(r, updKeys, 0);
                if (g != nullptr) {
                    g->setColour(p.line); g->drawRoundedRectangle(r.toFloat().reduced(0.6f), 8.0f, 1.2f);
                    g->setColour(p.ink.withMultipliedAlpha(hoverKind == updKeys ? 0.8f : 1.0f));
                    g->setFont(L.sans(13.5f, 700));
                    // up to date: the button puts the same shortcuts in again, so it says so (2026-12-14, PR #10)
                    bool keysNew = false;
                    for (auto i : shortcutItems()) keysNew = keysNew || rowState(snap.manifest.items[(size_t)i]).needed;
                    g->drawText(keysNew ? "Update shortcuts now" : "Reinstall shortcuts", r, juce::Justification::centred, false);
                }
                yy += 34;
            }
        }
    } else if (choosing && rm) {
        yy += 10;
        if (g != nullptr) { g->setColour(p.sub); g->setFont(L.sans(11.5f, 700)); g->drawText("Good to know", px, yy, pw, 18, juce::Justification::centredLeft, false); }
        yy += 18;
        yy += (int)para(g, goodText, 12.5f, p.sub, (float)px, (float)yy, (float)pw);
        if (rmBackup) { yy += 8; extraRow(0, "backup", "Back up my REAPER settings first"); }
    }
    // the action area
    yy += 10;
    if (g != nullptr) { g->setColour(p.line); g->fillRect(x0 + 1, yy, SIDE_W - 1, 1); }
    yy += 12;
    if (hasHint) { para(g, hintText, 12.0f, p.sub, (float)px, (float)yy, (float)pw); yy += hintH + 8; }
    const auto button = [&](juce::Rectangle<int> r, const juce::String& label, int style, bool enabled, Kind k) {
        add(r, k, 0);
        if (g == nullptr) return;
        const auto fr = r.toFloat();
        const bool hov = hoverKind == k && enabled;
        if (style == 1) {
            g->setColour(p.line); g->drawRoundedRectangle(fr.reduced(0.6f), 8.0f, 1.2f);
            g->setColour(p.ink.withMultipliedAlpha(hov ? 0.8f : 1.0f));
        } else {
            g->setColour((style == 2 ? p.redText : p.accent).withMultipliedAlpha(enabled ? (hov ? 0.88f : 1.0f) : 0.35f));
            g->fillRoundedRectangle(fr, 8.0f);
            g->setColour(juce::Colours::white.withMultipliedAlpha(enabled ? 1.0f : 0.8f));
        }
        g->setFont(L.sans(14.0f, 700));
        g->drawText(label, r, juce::Justification::centred, false);
    };
    if (logBox) {
        const juce::Rectangle<float> box((float)px, (float)logBoxY, (float)pw, (float)logBoxH);
        const bool red = serious && !logHandled, lit = !red || logBlinks <= 0 || blinkOn;
        if (g != nullptr) {
            if (red) { g->setColour(p.red.withAlpha(L.isDark() ? 0.16f : 0.08f)); g->fillRoundedRectangle(box, 9.0f); }
            g->setColour(red ? p.redText.withAlpha(lit ? 1.0f : 0.35f) : p.line);
            g->drawRoundedRectangle(box.reduced(0.75f), 9.0f, red ? 1.8f : 1.2f);
            const float dy = (float)logBoxY + 14 + 5;
            if (!logHandled) { g->setColour((red ? p.red : p.sub).withAlpha(lit ? 1.0f : 0.25f)); g->fillEllipse((float)px + 14, dy, 9, 9); }
            else drawCheck(*g, { (float)px + 13, dy - 1, 12, 11 }, p.green, 1.6f);
            g->setColour(p.ink);
            g->setFont(L.sans(13.5f, 700));
            g->drawText("Log of what went wrong", px + 32, logBoxY + 14, pw - 46, 18, juce::Justification::centredLeft, true);
            g->setColour(p.sub);
            g->setFont(L.sans(12.0f));
            g->drawText(logText, px + 32, logBoxY + 14 + 18, pw - 46, 18, juce::Justification::centredLeft, true);
        }
        const int by2 = logBoxY + 14 + 18 + 18 + 10, bw = (pw - 28 - 10) / 2;
        const auto small = [&](juce::Rectangle<int> r, const juce::String& label, bool solid, Kind k) {
            add(r, k, 0);
            if (g == nullptr) return;
            const bool hov = hoverKind == k;
            if (solid) { g->setColour((serious ? p.redText : p.accent).withMultipliedAlpha(hov ? 0.88f : 1.0f)); g->fillRoundedRectangle(r.toFloat(), 8.0f); g->setColour(juce::Colours::white); }
            else { g->setColour(p.bg); g->fillRoundedRectangle(r.toFloat(), 8.0f); g->setColour(p.line); g->drawRoundedRectangle(r.toFloat().reduced(0.6f), 8.0f, 1.2f);
                   g->setColour(p.ink.withMultipliedAlpha(hov ? 0.8f : 1.0f)); }
            g->setFont(L.sans(13.0f, 700));
            g->drawText(label, r, juce::Justification::centred, false);
        };
        small({ px + 14, by2, bw, 34 }, "Save log" + kEllipsis.trimStart(), false, saveLog);
        small({ px + 14 + bw + 10, by2, bw, 34 }, "Send to support", true, mailLog);
    }
    const juce::Rectangle<int> full(px, yy, pw, 38);
    if (confirming) {
        const int hw = (pw - 10) / 2;
        button({ px, yy, hw, 38 }, "Cancel", 1, true, backBtn);
        button({ px + hw + 10, yy, hw, 38 }, "Uninstall", 2, true, goBtn);
    } else if (choosing) {
        const juce::String lbl = !n ? (rm ? "Nothing to uninstall" : scope == updScope ? "No updates" : anyEligible && scope == selScope ? "Nothing picked" : "Nothing to install")
            : rm ? "Uninstall " + juce::String(n) + (n == 1 ? " item" : " items")
            : scope == updScope ? "Update " + juce::String(n) + (n == 1 ? " item" : " items")
            : scope == allScope ? "Assemble all " + juce::String(n)
            : "Assemble " + juce::String(n) + (n == 1 ? " item" : " items");
        button(full, lbl, rm ? 2 : 0, n > 0, goBtn);
    } else if (mode == running) button(full, "Cancel", 1, true, goBtn);
    else if (mode == after) button(full, "Finish", 0, true, goBtn);
    else if (failed) {
        const int hw = (pw - 10) / 2;
        button({ px, yy, hw, 38 }, "Show files", 1, true, showFiles);
        button({ px + hw + 10, yy, hw, 38 }, "Back to the list", 0, true, goBtn);
    } else button(full, "Back to the list", 0, true, goBtn);

    // ---- the scrolling middle
    sideList = { x0 + 1, listTop, SIDE_W - 1, juce::jmax(0, by - listTop - 4) };
    if (g != nullptr) { g->saveState(); g->reduceClipRegion(sideList); g->setOrigin(0, -sideScrollY); }
    int cy = listTop;
    const auto itemOf = [&](const juce::String& id) -> const ItemDef* { return snap.item(id); };

    // one row: thumbnail, name, what it is, a word on the right
    const auto miniRow = [&](const ItemDef& it, const juce::String& detail, const juce::String& stText, juce::Colour stCol, bool check, bool now, juce::Colour detailCol, bool dim) {
        const float stW = stText.isNotEmpty() ? textW(L.sans(12.0f, 600), stText) + (check ? 17.0f : 0.0f) + 8.0f : 0.0f;
        const float tx = (float)px + 40, tw = (float)pw - 40 - stW;
        const float dh = detail.isEmpty() ? 0.0f : para(nullptr, detail, 12.0f, p.sub, 0, 0, tw);
        const int h = juce::jmax(46, (int)(8 + 17 + dh + 9));
        if (g != nullptr) {
            if (now) { g->setColour(p.accent.withAlpha(L.isDark() ? 0.14f : 0.07f)); g->fillRect(x0 + 1, cy, SIDE_W - 1, h); }
            else { g->setColour(p.line); g->fillRect(px, cy + h - 1, pw, 1); }
            paintThumb(*g, it, { (float)px, (float)cy + 8, 30, 30 }, 8.0f);
            g->setColour(dim ? p.sub : p.ink);
            g->setFont(L.sans(13.0f, 700));
            g->drawText(it.name, juce::Rectangle<float>(tx, (float)cy + 8, tw, 17), juce::Justification::centredLeft, true);
            if (detail.isNotEmpty()) para(g, detail, 12.0f, detailCol, tx, (float)cy + 25, tw);
            if (stText.isNotEmpty()) {
                g->setColour(stCol);
                g->setFont(L.sans(12.0f, 600));
                g->drawText(stText, juce::Rectangle<float>((float)(px + pw) - stW + 8, (float)cy + 8, stW - 8, 17), juce::Justification::centredRight, false);
                if (check) drawCheck(*g, { (float)(px + pw) - stW + 8 - 16, (float)cy + 11, 12, 11 }, stCol, 1.6f);
            }
        }
        cy += h;
    };

    if (choosing || confirming) {
        for (auto i : pk) {
            const auto& it = snap.manifest.items[(size_t)i];
            miniRow(it, (rm || confirming) ? removeText(it) : beforeText(it), {}, p.sub, false, false, p.sub, false);
        }
    } else if (mode == running) {
        const int ci = currentQueueIndex();
        const ItemDef* cur = ci >= 0 && ci < (int)runQueue.size() ? itemOf(runQueue[(size_t)ci]) : nullptr;
        if (cur != nullptr) {
            const auto f = runStatus.find(cur->id);
            const ItemStatus rs = f == runStatus.end() ? ItemStatus() : f->second;
            juce::String phase = "Waiting" + kEllipsis;
            double v = 0.0; bool busy = false;
            if (rs.phase == ItemStatus::downloading) { phase = "Downloading" + kEllipsis + (rs.progress >= 0 ? " " + juce::String(juce::roundToInt(rs.progress * 100)) + "%" : juce::String()); v = juce::jmax(0.0, rs.progress); }
            else if (rs.phase == ItemStatus::installing) { phase = runUninstall ? "Removing" + kEllipsis : "Installing" + kEllipsis; v = 1.0; busy = true; }
            else if (rs.phase == ItemStatus::done) { phase = runUninstall ? "Removed" : "Done"; v = 1.0; }
            const juce::String say = runUninstall ? removeText(*cur) : beforeText(*cur);
            const int sayH = (int)para(nullptr, say, 12.5f, p.ink, 0, 0, (float)(pw - 28));
            const int ch = 14 + 48 + 12 + 6 + 11 + 17 + sayH + 14;
            const int top = cy + 14;
            if (g != nullptr) {
                g->setColour(p.accent);
                g->drawRoundedRectangle(juce::Rectangle<float>((float)px, (float)top, (float)pw, (float)ch).reduced(0.75f), 12.0f, 1.5f);
                paintThumb(*g, *cur, { (float)px + 14, (float)top + 14, 48, 48 }, 11.0f);
                g->setColour(p.ink); g->setFont(L.sans(15.0f, 700));
                g->drawText(cur->name, px + 14 + 60, top + 14 + 5, pw - 28 - 60, 20, juce::Justification::centredLeft, true);
                g->setColour(p.accent); g->setFont(L.sans(12.5f, 600));
                g->drawText(phase, px + 14 + 60, top + 14 + 25, pw - 28 - 60, 17, juce::Justification::centredLeft, true);
                const juce::Rectangle<float> bar((float)px + 14, (float)top + 14 + 48 + 12, (float)pw - 28, 6);
                g->setColour(p.barBg); g->fillRoundedRectangle(bar, 3);
                g->setColour(p.accent); g->fillRoundedRectangle(bar.withWidth((float)(bar.getWidth() * v)), 3);
                if (busy) {
                    const float ph = (float)((juce::Time::getMillisecondCounter() % 1200) / 1200.0);
                    g->setColour(juce::Colours::white.withAlpha(0.45f));
                    g->fillRoundedRectangle(bar.withWidth(16).withX(bar.getX() + (bar.getWidth() - 16) * ph), 3);
                }
                g->setColour(p.sub); g->setFont(L.sans(11.5f, 700));
                g->drawText("WHAT HAPPENS", px + 14, top + 14 + 48 + 12 + 6 + 11, pw - 28, 16, juce::Justification::centredLeft, false);
                para(g, say, 12.5f, p.ink, (float)px + 14, (float)top + 14 + 48 + 12 + 6 + 11 + 17, (float)(pw - 28));
            }
            cy = top + ch + 12;
        }
        for (auto& id : runQueue) {
            const ItemDef* it = itemOf(id);
            if (it == nullptr) continue;
            const auto f = runStatus.find(id);
            const auto ph = f == runStatus.end() ? ItemStatus::waiting : f->second.phase;
            if (ph == ItemStatus::done) miniRow(*it, it->what, "Done", p.green, true, false, p.sub, false);
            else if (ph == ItemStatus::downloading || ph == ItemStatus::installing) miniRow(*it, it->what, "Now", p.accent, false, true, p.sub, false);
            else if (ph == ItemStatus::failed) miniRow(*it, f->second.note, "Didn't work", p.redText, false, false, p.redText, false);
            else if (ph == ItemStatus::cancelled) miniRow(*it, it->what, "Cancelled", p.sub, false, false, p.sub, true);
            else miniRow(*it, it->what, "Waiting", p.sub, false, false, p.sub, true);
        }
    } else if (mode == after) {
        std::vector<const ItemDef*> guided, packs;
        bool rea = false, scan = false;
        for (auto& id : runQueue) {
            const auto f = runStatus.find(id);
            const ItemDef* it = itemOf(id);
            if (it == nullptr || f == runStatus.end() || f->second.phase != ItemStatus::done) continue;
            if (!runUninstall && guideFor(id) != nullptr && (id != "kilohearts" || !khOpened)) guided.push_back(it);
            if (!runUninstall && it->isFiles() && configZipOf(*it) != nullptr) packs.push_back(it);
            if (it->isFiles() || it->installType == "dylib" || it->installType == "dll") rea = true;
            if (it->isPlugin()) scan = true;
        }
        if (scan) rea = true;   // new plug-ins: REAPER finds them when it starts again
        // the Kilohearts steps come first: its installer is the window that just opened (2026-12-21, Bernd's wish)
        if (khOpened && itemOf("kilohearts") != nullptr) guided.insert(guided.begin(), itemOf("kilohearts"));
        const auto step = [&](const juce::String& key, int number, const juce::String& title, const juce::String& detail, bool done) {
            const float th = para(nullptr, title, 13.0f, p.ink, 0, 0, (float)(pw - 32));
            const float dh = detail.isEmpty() ? 0.0f : para(nullptr, detail, 12.0f, p.sub, 0, 0, (float)(pw - 32));
            const int h = juce::jmax(22, (int)(th + dh)) + 10;
            // (only a list to read: a click doesn't tick a step, Bernd 2026-12-14, PR #11 - a step turned green when clicked)
            if (g == nullptr) stepKeys.push_back(key);
            else {
                const juce::Rectangle<float> c((float)px, (float)cy + 5, 22, 22);
                if (done) { g->setColour(p.green); g->fillEllipse(c); drawCheck(*g, c.reduced(5.5f), juce::Colours::white, 1.8f); }
                else { g->setColour(p.sub); g->drawEllipse(c.reduced(0.75f), 1.5f); g->setFont(L.sans(12.0f, 700)); g->drawText(juce::String(number), c, juce::Justification::centred, false); }
                para(g, title, 13.0f, done ? p.sub : p.ink, (float)px + 32, (float)cy + 5, (float)(pw - 32));
                if (detail.isNotEmpty()) para(g, detail, 12.0f, p.sub, (float)px + 32, (float)cy + 5 + th, (float)(pw - 32));
            }
            cy += h;
        };
        const auto groupHead = [&](const ItemDef* it, const juce::String& title) {
            cy += 14;
            if (g != nullptr) {
                const juce::Rectangle<float> t((float)px, (float)cy, 22, 22);
                if (it != nullptr) paintThumb(*g, *it, t, 6.0f);
                else { g->setColour(p.line); g->fillRoundedRectangle(t, 6.0f); drawBoxGlyph(*g, t, p.sub); }
                g->setColour(p.ink); g->setFont(L.sans(12.5f, 700));
                g->drawText(title, px + 30, cy, pw - 30, 22, juce::Justification::centredLeft, true);
            }
            cy += 24;
        };
        for (auto* it : guided) {
            const Guide& gd = *guideFor(it->id);
            groupHead(it, gd.title);
            for (int si = 0; si < (int)gd.steps.size(); si++) {
                const auto key = it->id + ":" + juce::String(si);
                const bool licDone = it->id == "reaper" && si == 1 && reaperActivated();
                const bool done = (doneKeys.count(key) && doneKeys.at(key)) || licDone || (gd.watch && si == (int)gd.steps.size() - 1 && foundKilohearts);
                step(key, si + 1, gd.steps[(size_t)si].first, gd.steps[(size_t)si].second, done);
                if (si == (int)gd.steps.size() - 2 && gd.open && false) {}
            }
            // REAPER without a license, and Soundly: the button that opens the help card (2026-12-21, request)
            const bool licNow = it->id == "reaper" && (!reaperActivated() || newLicenseWaiting());
            if (licNow || it->id == "soundly") {
                const juce::String bl = licNow ? (newLicenseWaiting() ? "Update REAPER license" : "Enter REAPER license") : "Activate Soundly";
                const Kind bk = licNow ? licBtn : soundlyBtn;
                const int bw = (int)textW(L.sans(12.5f, 700), bl) + 36;
                cy += 6;
                add({ px + 32, cy, bw, 30 }, bk, 0, 2);
                if (g != nullptr) {
                    const auto r = juce::Rectangle<float>((float)px + 32, (float)cy, (float)bw, 30);
                    g->setColour(p.accent);
                    g->drawRoundedRectangle(r.reduced(0.6f), 8.0f, 1.2f);
                    if (hoverKind == bk) { g->setColour(p.accent.withAlpha(0.07f)); g->fillRoundedRectangle(r.reduced(1.0f), 7.5f); }
                    g->setFont(L.sans(12.5f, 700));
                    g->drawText(bl, r, juce::Justification::centred, false);
                }
                cy += 30 + 4;
            }
            if (gd.open) {
                const int bw = (int)textW(L.sans(12.5f, 700), "Open " + gd.title) + 44;
                cy += 6;
                add({ px + 32, cy, bw, 30 }, openGuide, 0, 2);
                if (g != nullptr) {
                    const auto r = juce::Rectangle<float>((float)px + 32, (float)cy, (float)bw, 30);
                    g->setColour(p.accent);
                    g->drawRoundedRectangle(r.reduced(0.6f), 8.0f, 1.2f);
                    if (hoverKind == openGuide) { g->setColour(p.accent.withAlpha(0.07f)); g->fillRoundedRectangle(r.reduced(1.0f), 7.5f); }
                    g->setFont(L.sans(12.5f, 700));
                    g->drawText("Open " + gd.title, r.withTrimmedLeft(24), juce::Justification::centredLeft, false);
                    juce::Path o; o.startNewSubPath(r.getX() + 15, r.getCentreY() - 4); o.lineTo(r.getX() + 15, r.getCentreY() + 4); o.lineTo(r.getX() + 10, r.getCentreY() + 4);
                    o.lineTo(r.getX() + 10, r.getCentreY() - 4); o.closeSubPath();
                    g->strokePath(o, juce::PathStrokeType(1.3f));
                }
                cy += 30 + 4;
            }
            if (gd.watch) {
                if (g != nullptr) {
                    const float a = foundKilohearts ? 1.0f : 0.35f + 0.65f * (float)(0.5 + 0.5 * std::sin(juce::Time::getMillisecondCounter() / 410.0));
                    g->setColour((foundKilohearts ? p.green : p.accent).withAlpha(a));
                    g->fillEllipse((float)px + 32, (float)cy + 5.5f, 7, 7);
                    g->setColour(foundKilohearts ? p.green : p.sub);
                    g->setFont(L.sans(12.0f, foundKilohearts ? 600 : 400));
                    g->drawText(foundKilohearts ? "Found your Kilohearts plug-ins." : "Looking for your Kilohearts plug-ins" + kEllipsis, px + 46, cy, pw - 46, 18, juce::Justification::centredLeft, false);
                }
                cy += 22;
            }
        }
        for (auto* it : packs) {
            const FileDef* cf = configZipOf(*it);
            groupHead(it, it->name);
            const auto key = it->id + ":import";
            step(key + "1", 1, "In REAPER choose *Options, Import configuration...*", "Pick *" + cf->name + "*. Assembler put it in your REAPER Configurations folder.", doneKeys.count(key + "1") && doneKeys.at(key + "1"));
            step(key + "2", 2, "Confirm in REAPER's import window", "REAPER takes it from there.", doneKeys.count(key + "2") && doneKeys.at(key + "2"));
            configFile = resolveTarget(cf->target).getChildFile(cf->name);
            const int bw = (int)textW(L.sans(12.5f, 700), "Show the file") + 44;
            cy += 6;
            add({ px + 32, cy, bw, 30 }, showConfig, 0, 2);
            if (g != nullptr) {
                const auto r = juce::Rectangle<float>((float)px + 32, (float)cy, (float)bw, 30);
                g->setColour(p.accent);
                g->drawRoundedRectangle(r.reduced(0.6f), 8.0f, 1.2f);
                if (hoverKind == showConfig) { g->setColour(p.accent.withAlpha(0.07f)); g->fillRoundedRectangle(r.reduced(1.0f), 7.5f); }
                g->setFont(L.sans(12.5f, 700));
                g->drawText("Show the file", r.withTrimmedLeft(24), juce::Justification::centredLeft, false);
                juce::Path o; o.startNewSubPath(r.getX() + 15, r.getCentreY() - 4); o.lineTo(r.getX() + 15, r.getCentreY() + 4); o.lineTo(r.getX() + 10, r.getCentreY() + 4);
                o.lineTo(r.getX() + 10, r.getCentreY() - 4); o.closeSubPath();
                g->strokePath(o, juce::PathStrokeType(1.3f));
            }
            cy += 30 + 4;
        }
        if (rea || scan) {
            groupHead(snap.item("reaper"), "In REAPER");
            int num = 1;
            if (rea) step("rea", num++, "Restart REAPER", runUninstall ? "Quit REAPER and open it again." : "To apply the changes.", doneKeys.count("rea") && doneKeys.at("rea"));
            if (scan) step("scan", num++, runUninstall ? "Removed plug-ins still in the list? Do a VST3 rescan" : "Plug-ins missing? Do a VST3 rescan", rescanPath(), doneKeys.count("scan") && doneKeys.at("scan"));
        }
        if (guided.empty() && packs.empty() && !rea && !scan) cy += (int)para(g, "Nothing left to do.", 12.5f, p.sub, (float)px, (float)cy + 12, (float)pw) + 12;
    } else {
        for (auto& id : runQueue) {
            const ItemDef* it = itemOf(id);
            if (it == nullptr) continue;
            const auto f = runStatus.find(id);
            if (f == runStatus.end()) continue;
            const auto& rs = f->second;
            if (rs.phase == ItemStatus::done) miniRow(*it, rs.note.isNotEmpty() ? rs.note : runUninstall ? juce::String("Removed") : "Installed " + rowState(*it).top, "Done", p.green, true, false, p.sub, false);
            else if (rs.phase == ItemStatus::failed) miniRow(*it, rs.note, "Didn't work", p.redText, false, false, p.redText, false);
            else miniRow(*it, rs.note.isNotEmpty() ? rs.note : "Not done", "Cancelled", p.sub, false, false, p.sub, true);
        }
    }
    sideContentH = cy - listTop + 10;
    if (g != nullptr) {
        g->restoreState();
        if (sideContentH > sideList.getHeight() && sideList.getHeight() > 0) {
            const float frac = (float)sideList.getHeight() / (float)sideContentH;
            const float hh = juce::jmax(30.0f, sideList.getHeight() * frac);
            const float yy2 = (float)sideList.getY() + (sideList.getHeight() - hh) * ((float)sideScrollY / (float)juce::jmax(1, sideContentH - sideList.getHeight()));
            g->setColour(p.sub.withAlpha(0.35f));
            g->fillRoundedRectangle((float)sideList.getRight() - 6, yy2 + 3, 4, hh - 6, 2);
        }
    }
}

// ---- the "Almost done" note after a run ---------------------------------------------------------------------------------

// Why (Bernd's wish, 2026-12-14, PR #9, version 0.1.18 beta): before, this was the grey system alert "Almost done. Please
// do this now" with a warning icon. Now a card in Assembler's own look. Also shown after removing (2026-12-14, PR #11).
// the layer that carries the note: over everything, takes the mouse and the keys until "OK, I will"
struct NoteLayer final : juce::Component {
    explicit NoteLayer(MainComponent& o) : m(o) { setWantsKeyboardFocus(true); }
    void paint(juce::Graphics& g) override { m.paintNote(&g); }
    void mouseMove(const juce::MouseEvent& e) override {
        const bool hv = m.noteBtn.contains(e.getPosition());
        setMouseCursor(hv ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        if (hv != m.noteHover) { m.noteHover = hv; repaint(); }
    }
    void mouseExit(const juce::MouseEvent&) override { if (m.noteHover) { m.noteHover = false; repaint(); } }
    void mouseUp(const juce::MouseEvent& e) override { if (e.mouseWasClicked() && m.noteBtn.contains(e.getPosition())) m.closeNote(); }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override {}
    bool keyPressed(const juce::KeyPress& k) override {
        if (k == juce::KeyPress::returnKey || k == juce::KeyPress::escapeKey) m.closeNote();
        return true;
    }
    MainComponent& m;
};

// ---- the help cards: REAPER license, Soundly code ------------------------------------------------------------------------
// Rationale (2026-12-21, request): a card over the window in Assembler's own look, like the "Almost done" note, so it
// looks the same on macOS and Windows. Nobody has to use it: it only opens from the "Enter REAPER license" and
// "Activate Soundly" buttons, never by itself, so a student who already activated is never asked again.
// Rationale (2026-12-21, request, Bernd's decision): the license and the codes come locked in the manifest (Vault.h).
// The student types the Assembler password from Moodle once; Assembler keeps it on this computer, so next school
// year's license is offered with one click. Pasting the key itself stays possible (a link on the card), for a
// student with their own license or when Bernd hasn't put this year's license in yet.
struct HelpLayer final : juce::Component {
    // license: password -> saved; ready (the saved password opened it) -> saved; paste -> saved
    // soundly: password -> code; code; moodle (no vault)
    enum State { password, saved, ready, paste, code, moodle };

    HelpLayer(MainComponent& o, int k) : m(o), kind(k) {
        setWantsKeyboardFocus(true);
        keyBox.setBorder({});
        keyBox.onTextChange = [this] { if (problem.isNotEmpty()) { problem.clear(); place(); repaint(); } };
        keyBox.onReturnKey = [this] { if (st == password) go(); };
        // Why (2026-12-22, found with the dead buttons): the text box swallows Esc, so keyPressed below never saw it
        keyBox.onEscapeKey = [this] { m.closeHelp(); };
        addChildComponent(keyBox);
        const bool locked = !m.snap.manifest.vault.empty();
        if (kind == MainComponent::licenseHelp)
            st = m.unlockedOk && m.unlocked.reaper.isNotEmpty() ? ready : locked ? password : paste;
        else st = m.unlockedOk ? code : locked ? password : moodle;
        setState(st);
    }
    void setState(State s) {
        st = s;
        const bool pw = st == password, pasting = st == paste;
        keyBox.setMultiLine(pasting, true);
        keyBox.setReturnKeyStartsNewLine(pasting);
        keyBox.setScrollbarsShown(pasting);
        keyBox.setPasswordCharacter(pw ? (juce::juce_wchar)0x2022 : 0);
        keyBox.setIndents(pasting ? 10 : 12, pasting ? 8 : 9);
        keyBox.clear();
        look();
        place();
        if (keyBox.isVisible()) keyBox.grabKeyboardFocus();
        repaint();
    }
    void look() {
        const auto& L = Look::get();
        const auto& p = L.pal();
        keyBox.setFont(st == paste ? L.mono(12.0f) : L.sans(14.0f));
        keyBox.setColour(juce::TextEditor::textColourId, p.ink);
        keyBox.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        keyBox.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        keyBox.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
        keyBox.setColour(juce::TextEditor::highlightColourId, p.accent.withAlpha(0.3f));
        keyBox.setColour(juce::TextEditor::highlightedTextColourId, p.ink);
        keyBox.setColour(juce::CaretComponent::caretColourId, p.accent);
        keyBox.applyColourToAllText(p.ink, true);
        keyBox.setTextToShowWhenEmpty(st == paste ? "Paste your REAPER license key here" : "Assembler password", p.sub);
    }

    static constexpr int W = 540, PADX = 32;
    // Why (2026-12-22, bug: "Choose file", "Cancel" and "Activate" did nothing, Bernd on Windows; on the Mac it was the
    // same): measuring the card fills btns with places counted from the window's top left corner. paint() measured
    // again each time, so after the first drawing every click area lay away from its button. Now only place() measures,
    // keeps the result in cardArea and then puts the click areas in the right place; paint() only draws.
    juce::Rectangle<int> cardArea;
    juce::Rectangle<int> measureCard() const {
        const int w = juce::jmin(W, getWidth() - 80);
        const int h = juce::jmin(lay(nullptr, { 0, 0, w, 2000 }), getHeight() - 40);
        return { (getWidth() - w) / 2, (getHeight() - h) / 2, w, h };
    }

    struct Btn { juce::Rectangle<int> r; int id; };
    enum { bCancel = 1, bGo, bFile, bCopy, bOpen, bPaste, bBack };
    mutable std::vector<Btn> btns;

    juce::String year() const {
        const auto& lb = m.snap.manifest.vault.label;
        return lb.isNotEmpty() ? " for " + lb : juce::String();
    }

    // lays out (g == nullptr) or draws the card into r; returns its height
    int lay(juce::Graphics* g, juce::Rectangle<int> r) const {
        const auto& L = Look::get();
        const auto& p = L.pal();
        if (g == nullptr) btns.clear();
        const int x = r.getX() + PADX, tw = r.getWidth() - 2 * PADX;
        int y = r.getY() + 28;
        const bool lic = kind == MainComponent::licenseHelp;
        const ItemDef* it = m.snap.item(lic ? "reaper" : "soundly");
        const bool renew = lic && m.newLicenseWaiting();
        const juce::String title = lic ? (st == saved ? juce::String("REAPER is activated") : renew ? juce::String("New REAPER license") : juce::String("Activate REAPER"))
                                       : juce::String("Activate Soundly");
        const juce::String sub = lic ? (st == saved ? juce::String("Your license is saved on this computer.")
                                        : renew ? "Your teacher put in the license" + year() + "."
                                        : juce::String("Optional: only if REAPER still asks for a license."))
                                     : juce::String("Soundly takes the code in its own window.");
        if (g != nullptr) {
            const juce::Rectangle<float> ic((float)x, (float)y, 40, 40);
            if (it != nullptr) m.paintThumb(*g, *it, ic, 10.0f);
            else if (L.appIcon() != nullptr) L.appIcon()->drawWithin(*g, ic, juce::RectanglePlacement::centred, 1.0f);
            g->setColour(p.ink); g->setFont(L.sans(20.0f, 700));
            g->drawText(title, x + 54, y - 1, tw - 54, 24, juce::Justification::centredLeft, true);
            g->setColour(p.sub); g->setFont(L.sans(13.0f));
            g->drawText(sub, x + 54, y + 22, tw - 54, 18, juce::Justification::centredLeft, true);
        }
        y += 40 + 18;
        if (g != nullptr) { g->setColour(p.line); g->fillRect(x, y, tw, 1); }
        y += 18;

        // numbered steps, like the "Almost done" note
        const auto steps = [&](const std::vector<std::pair<juce::String, juce::String>>& list) {
            int num = 1;
            for (auto& s : list) {
                const float th = para(nullptr, s.first, 13.5f, p.ink, 0, 0, (float)(tw - 32));
                const float dh = s.second.isEmpty() ? 0.0f : para(nullptr, s.second, 12.5f, p.sub, 0, 0, (float)(tw - 32));
                if (g != nullptr) {
                    const juce::Rectangle<float> c((float)x, (float)y + 2, 22, 22);
                    g->setColour(p.accent); g->drawEllipse(c.reduced(0.75f), 1.5f);
                    g->setFont(L.sans(12.0f, 700)); g->drawText(juce::String(num), c, juce::Justification::centred, false);
                    para(g, s.first, 13.5f, p.ink, (float)x + 32, (float)y + 3, (float)(tw - 32));
                    if (dh > 0) para(g, s.second, 12.5f, p.sub, (float)x + 32, (float)y + 5 + th, (float)(tw - 32));
                }
                y += juce::jmax(24, (int)(th + dh) + 4) + 10;
                num++;
            }
        };
        const auto button = [&](juce::Rectangle<int> b, const juce::String& label, int style, int id) {
            if (g == nullptr) { btns.push_back({ b, id }); return; }
            const bool hov = hover == id;
            if (style == 1) {
                g->setColour(hov ? p.accent.darker(0.12f) : p.accent);
                g->fillRoundedRectangle(b.toFloat(), 9.0f);
                g->setColour(juce::Colours::white);
            } else if (style == 2) {   // a link: text only
                g->setColour(hov ? p.ink : p.accent);
                g->setFont(L.sans(12.5f, 700));
                g->drawText(label, b, juce::Justification::centredLeft, false);
                return;
            } else {
                g->setColour(p.line); g->drawRoundedRectangle(b.toFloat().reduced(0.6f), 9.0f, 1.2f);
                g->setColour(p.ink.withMultipliedAlpha(hov ? 0.75f : 1.0f));
            }
            g->setFont(L.sans(13.0f, 700));
            g->drawText(label, b, juce::Justification::centred, false);
        };
        const auto bw = [&](const juce::String& s) { return (int)textW(L.sans(13.0f, 700), s) + 48; };
        const auto lw = [&](const juce::String& s) { return (int)textW(L.sans(12.5f, 700), s) + 6; };
        const auto box = [&](int h) {
            boxArea = { x, y, tw, h };
            if (g != nullptr) {
                g->setColour(problem.isNotEmpty() ? p.redText : p.line);
                g->drawRoundedRectangle(boxArea.toFloat().reduced(0.6f), 9.0f, problem.isNotEmpty() ? 1.6f : 1.2f);
            }
            y += h + 8;
            if (problem.isNotEmpty()) y += (int)para(g, problem, 12.5f, p.redText, (float)x, (float)y, (float)tw) + 4;
        };
        // the buttons on the right: [second] [first]; the link (if any) on the left
        const auto foot = [&](const juce::String& first, int firstId, const juce::String& second, int secondId, const juce::String& link, int linkId) {
            const int w1 = juce::jmax(bw(first), 96);
            button({ r.getRight() - PADX - w1, y, w1, 38 }, first, 1, firstId);
            if (second.isNotEmpty()) { const int w2 = bw(second); button({ r.getRight() - PADX - w1 - 10 - w2, y, w2, 38 }, second, 0, secondId); }
            if (link.isNotEmpty()) button({ x, y, lw(link), 38 }, link, 2, linkId);
            y += 38 + 26;
        };
        const juce::String busyText = "Checking" + kEllipsis.trimStart();

        if (lic && st == saved) {
            steps({ { "Is REAPER open? Quit it and open it again", "REAPER reads the license when it starts." },
                    { "REAPER doesn't ask for a license any more", "Your settings, projects and shortcuts stay as they are." } });
            y += 8;
            foot("OK", bGo, {}, 0, {}, 0);
            return y - r.getY();
        }
        if (lic && st == ready) {
            steps({ { renew ? "Click *Update license*" : "Click *Activate*",
                      "Assembler puts the license" + year() + " where REAPER looks for it. Nothing else changes." },
                    { "Restart REAPER if it is open", "REAPER reads the license when it starts." } });
            y += 8;
            foot(busy ? busyText : renew ? juce::String("Update license") : juce::String("Activate"), bGo, "Cancel", bCancel, {}, 0);
            return y - r.getY();
        }
        if (st == password) {
            steps({ { "Type the Assembler password", lic ? "It is in your REAPER course on Moodle. You type it only once on this computer."
                                                         : "It is in your Soundly course on Moodle. You type it only once on this computer." },
                    { lic ? "Click *Activate*" : "Click *Show my code*",
                      lic ? "Assembler unlocks the license" + year() + " and saves it where REAPER looks for it."
                          : "Assembler shows the Soundly code that is meant for you." } });
            y += 2;
            box(42);
            y += 12;
            if (lic) foot(busy ? busyText : juce::String("Activate"), bGo, "Cancel", bCancel, "Paste a key instead", bPaste);
            else foot(busy ? busyText : juce::String("Show my code"), bGo, "Close", bCancel, {}, 0);
            return y - r.getY();
        }
        if (lic) {   // paste the key itself
            steps({ { "Copy your license key", "From the mail you got with your own license, or from Moodle. Copy the whole key." },
                    { "Paste it into the box and click *Activate*", "Assembler saves it where REAPER looks for it." } });
            y += 2;
            box(118);
            y += 4;
            y += (int)para(g, "Your key stays on this computer. Assembler sends it nowhere.", 12.0f, p.sub, (float)x, (float)y, (float)tw) + 18;
            const juce::String fl = "Choose file" + kEllipsis.trimStart();
            const int wf = bw(fl);
            button({ x, y, wf, 38 }, fl, 0, bFile);
            if (!m.snap.manifest.vault.empty()) {
                const juce::String bl = "Use the password";
                button({ x + wf + 16, y, lw(bl), 38 }, bl, 2, bBack);
            }
            foot("Activate", bGo, "Cancel", bCancel, {}, 0);
            return y - r.getY();
        }
        // Soundly: the steps, then the code (or where to find it)
        const juce::String c = m.unlocked.soundly;
        const bool show = st == code && c.isNotEmpty();
        steps({ { "Open *Soundly*", "Click *Open Soundly* below, or find it with your other apps." },
                { "Sign in with your Soundly account", "No account yet? Create a free one in the app." },
                { "Enter the activation code", show ? juce::String("Copy it here and paste it where Soundly asks for a code.")
                                              : st == code ? juce::String("There is no Soundly code for you this year yet. Ask your teacher.")
                                                           : juce::String("Your code is in your Soundly course on Moodle. Paste it where Soundly asks for a code.") } });
        if (show) {
            y += 2;
            const juce::String cl = copied ? juce::String("Copied") : juce::String("Copy code");
            const int wc = juce::jmax(bw("Copy code"), bw("Copied"));
            const juce::Rectangle<int> cb(x, y, tw, 52);
            if (g != nullptr) {
                g->setColour(p.line); g->drawRoundedRectangle(cb.toFloat().reduced(0.6f), 9.0f, 1.2f);
                g->setColour(p.sub); g->setFont(L.sans(11.5f, 700));
                g->drawText(m.unlocked.role == "teacher" ? "YOUR CODE (TEACHERS)" : "YOUR CODE", x + 16, y + 8, tw - wc - 40, 14, juce::Justification::centredLeft, false);
                g->setColour(p.ink); g->setFont(L.mono(15.0f));
                g->drawText(c, x + 16, y + 22, tw - wc - 40, 22, juce::Justification::centredLeft, true);
            }
            button({ cb.getRight() - 8 - wc, y + 8, wc, 36 }, cl, 0, bCopy);
            y += 52 + 12;
        }
        y += 12;
        foot("Open Soundly", bOpen, "Close", bCancel, {}, 0);
        return y - r.getY();
    }

    void paint(juce::Graphics& g) override {
        const auto& L = Look::get();
        const auto& p = L.pal();
        const auto r = cardArea;
        g.setColour(juce::Colours::black.withAlpha(L.isDark() ? 0.55f : 0.28f));
        g.fillAll();
        juce::DropShadow(juce::Colours::black.withAlpha(0.22f), 28, { 0, 8 }).drawForRectangle(g, r);
        g.setColour(p.bg);
        g.fillRoundedRectangle(r.toFloat(), 14.0f);
        g.setColour(p.line);
        g.drawRoundedRectangle(r.toFloat().reduced(0.5f), 14.0f, 1.0f);
        lay(&g, r);
    }
    void resized() override { place(); }
    void place() {
        cardArea = measureCard();
        boxArea = {};
        lay(nullptr, cardArea);   // (after measuring: this one says where the buttons and the text box really are)
        keyBox.setVisible(st == password || (kind == MainComponent::licenseHelp && st == paste));
        keyBox.setBounds(boxArea.reduced(2));
    }
    int btnAt(juce::Point<int> pt) const {
        for (auto& b : btns) if (b.r.contains(pt)) return b.id;
        return 0;
    }
    void mouseMove(const juce::MouseEvent& e) override {
        const int h = btnAt(e.getPosition());
        setMouseCursor(h ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        if (h != hover) { hover = h; repaint(); }
    }
    void mouseExit(const juce::MouseEvent&) override { if (hover) { hover = 0; repaint(); } }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override {}
    void mouseUp(const juce::MouseEvent& e) override {
        if (!e.mouseWasClicked()) return;
        switch (btnAt(e.getPosition())) {
            case bCancel: m.closeHelp(); return;
            case bGo: go(); return;
            case bFile: chooseFile(); return;
            case bPaste: problem.clear(); setState(paste); return;
            case bBack: problem.clear(); setState(password); return;
            case bCopy:
                juce::SystemClipboard::copyTextToClipboard(m.unlocked.soundly);
                copied = true; place(); repaint();
                return;
            case bOpen: if (m.testMode) m.testSoundlyAsked = true; else m.openSoundly(); return;
            default: return;
        }
    }
    bool keyPressed(const juce::KeyPress& k) override {
        if (k == juce::KeyPress::escapeKey) m.closeHelp();
        return true;
    }
    void go() {
        if (busy) return;
        if (st == saved) { m.closeHelp(); return; }
        if (st == ready) {
            if (m.applyUnlockedLicense(problem)) setState(saved);
            else { place(); repaint(); }
            return;
        }
        if (st == paste) { activatePasted(keyBox.getText()); return; }
        if (st == password) {
            const juce::String pw = keyBox.getText();
            if (pw.isEmpty()) { problem = "Please type the password first."; place(); repaint(); return; }
            // opening takes a moment on purpose (it makes guessing slow): in the background, the card says "Checking ..."
            busy = true; repaint();
            const Vault v = m.snap.manifest.vault;
            juce::Thread::launch([w = juce::Component::SafePointer<HelpLayer>(this), v, pw] {
                VaultValues vv;
                const bool ok = openVault(v, pw, vv);
                juce::MessageManager::callAsync([w, ok, vv, pw] { if (w != nullptr) w->opened(ok, vv, pw); });
            });
        }
    }
    void opened(bool ok, const VaultValues& vv, const juce::String& pw) {
        busy = false;
        if (!ok) { problem = "This password doesn't fit. Please check it on Moodle (capital letters count)."; place(); repaint(); return; }
        m.unlocked = vv; m.unlockedOk = true;
        settings().setValue("vault.password", pw);
        settings().saveIfNeeded();
        if (kind == MainComponent::soundlyHelp) { setState(code); m.relayout(); return; }
        if (vv.reaper.isEmpty()) { setState(paste); problem = "There is no REAPER license for you this year yet. Paste a key, or ask your teacher."; place(); repaint(); return; }
        if (m.applyUnlockedLicense(problem)) setState(saved);
        else { place(); repaint(); }
    }
    void activatePasted(const juce::String& text) {
        problem = writeReaperLicense(text);
        if (problem.isEmpty()) {
            // Why (2026-12-22, check of the whole app): the student's own key isn't one from Assembler any more, so next
            // year's class license is not offered in its place (the rule at newLicenseWaiting)
            settings().removeValue("license.applied");
            settings().saveIfNeeded();
            setState(saved);
            m.relayout();
        }
        else { place(); repaint(); }
    }
    // a reaper-license.rk the student saved from the mail: the same as pasting its text
    void chooseFile() {
        if (m.testMode) { m.testFileAsked = true; return; }   // (the click test: no real dialog)
        chooser = std::make_unique<juce::FileChooser>("Choose your REAPER license file",
                                                      juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Downloads"), "*.rk;*.txt");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [w = juce::Component::SafePointer<HelpLayer>(this)](const juce::FileChooser& fc) {
            if (w != nullptr) w->fileChosen(fc.getResult());
        });
    }
    void fileChosen(const juce::File& f) {
        if (!f.existsAsFile()) return;   // (the dialog was cancelled)
        if (f.getSize() > 64000) { problem = "This file is much bigger than a REAPER license file."; place(); repaint(); return; }
        keyBox.setText(f.loadFileAsString(), false);
        activatePasted(keyBox.getText());
    }

    MainComponent& m;
    int kind;
    State st = password;
    int hover = 0;
    bool copied = false, busy = false;
    juce::String problem;
    mutable juce::Rectangle<int> boxArea;
    juce::TextEditor keyBox;
    std::unique_ptr<juce::FileChooser> chooser;
};

static void restyleHelp(juce::Component* layer) {
    if (auto* h = dynamic_cast<HelpLayer*>(layer)) { h->look(); h->repaint(); }
}

void MainComponent::showHelp(int kind) {
    closeHelp();
    auto layer = std::make_unique<HelpLayer>(*this, kind);
    addAndMakeVisible(*layer);
    layer->setBounds(getLocalBounds());
    layer->toFront(true);
    auto* h = static_cast<HelpLayer*>(layer.get());
    helpLayer = std::move(layer);
    if (h->keyBox.isVisible()) h->keyBox.grabKeyboardFocus();
}

void MainComponent::closeHelp() {
    if (helpLayer == nullptr) return;
    removeChildComponent(helpLayer.get());
    // (deleted later: closeHelp is called from the layer's own mouse handler)
    juce::MessageManager::callAsync([c = std::shared_ptr<juce::Component>(helpLayer.release())] {});
    repaint();
}

void MainComponent::setTestHelp(int kind, const juce::String& pasted, int state, const juce::String& error) {
    showHelp(kind);
    auto* h = static_cast<HelpLayer*>(helpLayer.get());
    if (state >= 0) h->setState((HelpLayer::State)state);
    h->keyBox.setText(pasted, false);
    h->problem = error;
    if (state == HelpLayer::saved) setTestLicensed(true);   // saved: the button in the list is gone
    h->place();
}

std::vector<std::pair<int, juce::Rectangle<int>>> MainComponent::testHelpButtons() {
    std::vector<std::pair<int, juce::Rectangle<int>>> r;
    if (auto* h = static_cast<HelpLayer*>(helpLayer.get())) { h->place(); for (auto& b : h->btns) r.push_back({ b.id, b.r }); }
    return r;
}
juce::Rectangle<int> MainComponent::testHelpCard() const { auto* h = static_cast<HelpLayer*>(helpLayer.get()); return h != nullptr ? h->cardArea : juce::Rectangle<int>(); }
int MainComponent::testHelpState() const { auto* h = static_cast<HelpLayer*>(helpLayer.get()); return h != nullptr ? (int)h->st : -1; }
juce::String MainComponent::testHelpProblem() const { auto* h = static_cast<HelpLayer*>(helpLayer.get()); return h != nullptr ? h->problem : juce::String(); }
void MainComponent::testChosenFile(const juce::File& f) { if (auto* h = static_cast<HelpLayer*>(helpLayer.get())) h->fileChosen(f); }

juce::Point<int> MainComponent::testCard(const juce::String& id) const {
    for (auto& h : hits) if (h.kind == card && snap.manifest.items[(size_t)h.index].id == id) return onScreen(h).getCentre();
    return { -1, -1 };
}

juce::Point<int> MainComponent::testTab(int i) const {
    for (auto& h : hits) if (h.kind == scopeBtn && h.index == i) return onScreen(h).getCentre();
    return { -1, -1 };
}

juce::StringArray MainComponent::testPicked() const {
    juce::StringArray r;
    for (auto i : picked()) r.add(snap.manifest.items[(size_t)i].id);
    return r;
}

juce::StringArray MainComponent::testDeadHits() const {
    juce::StringArray bad;
    for (auto& h : hits) {
        const auto r = onScreen(h);
        // (what is scrolled out of view, the empty places in the footer: nothing to click there now)
        if (h.r.isEmpty() || (h.region == 1 && !mainRect().contains(r.getCentre())) || (h.region == 2 && !sideList.contains(r.getCentre()))) continue;
        const Hit* got = hitAt(r.getCentre());
        if (got != &h || !getLocalBounds().contains(r)) bad.add("kind " + juce::String((int)h.kind) + " index " + juce::String(h.index) + " at " + r.toString());
    }
    return bad;
}

bool MainComponent::reaperActivated() const { return testLicensed >= 0 ? testLicensed == 1 : reaperLicensed(); }

bool MainComponent::reaperHere() const {
    const ItemDef* it = snap.item("reaper");
    return it != nullptr && isInstalled(*it);
}

static juce::String keyHash(const juce::String& key) { return juce::SHA256(key.trim().toUTF8()).toHexString(); }

// Rationale (2026-12-21, request): "the licenses change every year" (Bernd). Assembler offers the new license only
// to students whose REAPER license came from Assembler (it remembers which one); a student with an own license is
// never asked, and neither is someone who already has this year's license.
bool MainComponent::newLicenseWaiting() const {
    if (testMode) return testNewLicense;
    if (!unlockedOk || unlocked.reaper.isEmpty() || !reaperActivated()) return false;
    const juce::String applied = settings().getValue("license.applied");
    if (applied.isEmpty()) return false;
    const juce::String now = keyHash(unlocked.reaper);
    return now != applied && keyHash(reaperLicenseFile().loadFileAsString()) != now;
}

bool MainComponent::applyUnlockedLicense(juce::String& problem) {
    problem = writeReaperLicense(unlocked.reaper);
    if (problem.isNotEmpty()) return false;
    settings().setValue("license.applied", keyHash(unlocked.reaper));
    settings().saveIfNeeded();
    relayout();
    return true;
}

// the password saved on this computer opens this year's vault in the background (it takes a moment on purpose)
void MainComponent::unlockWithSaved() {
    if (testMode || snap.manifest.vault.empty()) return;
    const juce::String pw = settings().getValue("vault.password");
    if (pw.isEmpty()) return;
    const Vault v = snap.manifest.vault;
    juce::Thread::launch([w = juce::WeakReference<MainComponent>(this), v, pw] {
        VaultValues vv;
        const bool ok = openVault(v, pw, vv);
        juce::MessageManager::callAsync([w, ok, vv] {
            if (w == nullptr) return;
            w->unlockedOk = ok;
            w->unlocked = ok ? vv : VaultValues();
            w->relayout();
        });
    });
}

void MainComponent::openSoundly() {
#if JUCE_MAC
    for (auto f : { juce::File("/Applications/Soundly.app"),
                    juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Applications/Soundly.app") })
        if (f.isDirectory()) { f.startAsProcess(); return; }
#elif JUCE_WINDOWS
    const auto local = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getSiblingFile("Local");
    for (auto f : { local.getChildFile("Programs/Soundly/Soundly.exe"),
                    juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory).getChildFile("Soundly/Soundly.exe"),
                    juce::File::getSpecialLocation(juce::File::globalApplicationsDirectoryX86).getChildFile("Soundly/Soundly.exe") })
        if (f.existsAsFile()) { f.startAsProcess(); return; }
    if (const auto f = startMenuEntry("Soundly"); f != juce::File()) { f.startAsProcess(); return; }
#endif
    // Why (2026-12-22, check of the whole app): when Soundly wasn't where Assembler looks, the button did nothing at all
    juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::InfoIcon)
        .withTitle("Assembler can't find Soundly")
        .withMessage(onWindows() ? "Please open Soundly from the Start menu." : "Please open Soundly from your Applications folder.")
        .withButton("OK", 1).withAssociatedComponent(this), nullptr);
}

void MainComponent::closeNote() {
    noteGroups.clear();
    noteHover = false;
    if (noteLayer != nullptr) noteLayer->setVisible(false);
    repaint();
}

void MainComponent::buildAfterNote() {
    noteGroups.clear();
    bool restart = false, scanPlugins = false;
    for (auto& id : runQueue) {
        const auto f = runStatus.find(id);
        const ItemDef* it = snap.item(id);
        if (f == runStatus.end() || f->second.phase != ItemStatus::done || it == nullptr) continue;
        if (const Guide* gd = guideFor(id); gd != nullptr && !runUninstall && (id != "kilohearts" || !khOpened)) {
            noteGroups.push_back({ id, gd->title, gd->steps });
            // REAPER has its license already (from before, or entered in Assembler): no need to ask (2026-12-21, request)
            if (id == "reaper" && reaperActivated() && noteGroups.back().steps.size() > 1) noteGroups.back().steps.pop_back();
        }
        if (it->isFiles() || it->installType == "dylib" || it->installType == "dll") restart = true;
        if (it->isPlugin()) scanPlugins = true;
    }
    // the Kilohearts Installer was opened after this run: its steps first, it is the window the student sees now
    // (2026-12-21, Bernd's wish; also after runs that didn't install Kilohearts, e.g. only updates)
    if (khOpened) if (const Guide* gd = guideFor("kilohearts"); gd != nullptr) noteGroups.insert(noteGroups.begin(), { "kilohearts", gd->title, gd->steps });
    if (restart || scanPlugins) {
        NoteGroup r { {}, "In REAPER", {} };
        if (runUninstall) {
            r.steps.push_back({ "Restart *REAPER*", "Quit REAPER and open it again, so it stops using what you removed." });
            if (scanPlugins)
                r.steps.push_back({ "Removed plug-ins still in the list after the restart?", "Do a VST3 rescan. " + rescanPath() });
        } else {
            r.steps.push_back({ "Restart *REAPER* to apply the changes", "Quit REAPER and open it again." });
            if (scanPlugins)
                r.steps.push_back({ "Can't find the new plug-ins after the restart?", "Do a VST3 rescan. " + rescanPath() });
        }
        noteGroups.push_back(r);
    }
    noteHover = false;
    if (noteGroups.empty()) return;
    if (noteLayer == nullptr) { noteLayer = std::make_unique<NoteLayer>(*this); addChildComponent(*noteLayer); }
    noteLayer->setBounds(getLocalBounds());
    noteLayer->setVisible(true);
    noteLayer->toFront(true);
    noteLayer->repaint();
}

// one column for a short note, two side by side when it has more than two groups (a first install of everything)
static int noteWidth(int groups, int winW) { return juce::jmin(groups > 2 ? 880 : 540, winW - 80); }

juce::Rectangle<int> MainComponent::noteRect() const {
    const int w = noteWidth((int)noteGroups.size(), getWidth());
    const int h = juce::jmin((int)const_cast<MainComponent*>(this)->paintNote(nullptr), getHeight() - 40);
    return { (getWidth() - w) / 2, (getHeight() - h) / 2, w, h };
}

float MainComponent::paintNote(juce::Graphics* g) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const int w = noteWidth((int)noteGroups.size(), getWidth());
    const int pad = 32, tw = w - 2 * pad, gap = 36;
    const int cols = noteGroups.size() > 2 ? 2 : 1;
    const int cw = cols == 2 ? (tw - gap) / 2 : tw;
    juce::Rectangle<int> r;
    if (g != nullptr) {
        r = noteRect();
        // the window behind goes quiet, the note is a white card like the rest of Assembler
        g->setColour(juce::Colours::black.withAlpha(L.isDark() ? 0.55f : 0.28f));
        g->fillAll();
        juce::DropShadow(juce::Colours::black.withAlpha(0.22f), 28, { 0, 8 }).drawForRectangle(*g, r);
        g->setColour(p.bg);
        g->fillRoundedRectangle(r.toFloat(), 14.0f);
        g->setColour(p.line);
        g->drawRoundedRectangle(r.toFloat().reduced(0.5f), 14.0f, 1.0f);
    }
    const int x = r.getX() + pad;
    int y = r.getY() + 28;
    // head: Assembler's icon, the title, one line below
    if (g != nullptr) {
        if (L.appIcon() != nullptr) L.appIcon()->drawWithin(*g, { (float)x, (float)y, 40, 40 }, juce::RectanglePlacement::centred, 1.0f);
        g->setColour(p.ink); g->setFont(L.sans(20.0f, 700));
        g->drawText("Almost done", x + 54, y - 1, tw - 54, 24, juce::Justification::centredLeft, true);
        g->setColour(p.sub); g->setFont(L.sans(13.0f));
        g->drawText("Please do these steps now. Assembler can't do them for you.", x + 54, y + 22, tw - 54, 18, juce::Justification::centredLeft, true);
    }
    y += 40 + 12;

    // one group: a line, the app's icon and name, the numbered steps; returns its height
    const auto group = [&](const NoteGroup& gr, int gx, int gy, bool draw) {
        int yy = gy + 12;
        if (draw) { g->setColour(p.line); g->fillRect(gx, yy, cw, 1); }
        yy += 14;
        if (draw) {
            const juce::Rectangle<float> t((float)gx, (float)yy, 22, 22);
            const ItemDef* it = snap.item(gr.id.isNotEmpty() ? gr.id : juce::String("reaper"));
            if (it != nullptr) paintThumb(*g, *it, t, 6.0f);
            else { g->setColour(p.line); g->fillRoundedRectangle(t, 6.0f); drawBoxGlyph(*g, t, p.sub); }
            g->setColour(p.ink); g->setFont(L.sans(13.5f, 700));
            g->drawText(gr.title, gx + 32, yy, cw - 32, 22, juce::Justification::centredLeft, true);
        }
        yy += 28;
        int num = 1;
        for (auto& st : gr.steps) {
            const float th = para(nullptr, st.first, 13.5f, p.ink, 0, 0, (float)(cw - 32));
            const float dh = st.second.isEmpty() ? 0.0f : para(nullptr, st.second, 12.5f, p.sub, 0, 0, (float)(cw - 32));
            if (draw) {
                const juce::Rectangle<float> c((float)gx, (float)yy + 2, 22, 22);
                g->setColour(p.accent); g->drawEllipse(c.reduced(0.75f), 1.5f);
                g->setFont(L.sans(12.0f, 700)); g->drawText(juce::String(num), c, juce::Justification::centred, false);
                para(g, st.first, 13.5f, p.ink, (float)gx + 32, (float)yy + 3, (float)(cw - 32));
                if (dh > 0) para(g, st.second, 12.5f, p.sub, (float)gx + 32, (float)yy + 5 + th, (float)(cw - 32));
            }
            yy += juce::jmax(24, (int)(th + dh) + 4) + 10;
            num++;
        }
        return yy - gy;
    };

    // two columns: the split that keeps the taller column as short as possible
    const int n = (int)noteGroups.size();
    std::vector<int> hs;
    for (auto& gr : noteGroups) hs.push_back(group(gr, 0, 0, false));
    int split = n;
    if (cols == 2) {
        int best = 1 << 30;
        for (int k = 1; k < n; k++) {
            int a = 0, b = 0;
            for (int i = 0; i < n; i++) (i < k ? a : b) += hs[(size_t)i];
            if (juce::jmax(a, b) < best) { best = juce::jmax(a, b); split = k; }
        }
    }
    int colH[2] = { 0, 0 };
    for (int i = 0; i < n; i++) {
        const int col = i < split ? 0 : 1;
        if (g != nullptr) group(noteGroups[(size_t)i], x + col * (cw + gap), y + colH[col], true);
        colH[col] += hs[(size_t)i];
    }
    y += juce::jmax(colH[0], colH[1]);

    // the button, right, in dmajorsound blue
    y += 14;
    const juce::String lbl = "OK, I will";
    const int bw = (int)textW(L.sans(13.0f, 700), lbl) + 48;
    if (g != nullptr) {
        noteBtn = { r.getRight() - pad - bw, y, bw, 38 };
        const auto b = noteBtn.toFloat();
        g->setColour(noteHover ? p.accent.darker(0.12f) : p.accent);
        g->fillRoundedRectangle(b, 9.0f);
        g->setColour(juce::Colours::white); g->setFont(L.sans(13.0f, 700));
        g->drawText(lbl, noteBtn, juce::Justification::centred, false);
    }
    y += 38 + 26;
    return (float)(y - r.getY());
}

// ---- mouse and keys ----------------------------------------------------------------------------------------------------------

void MainComponent::mouseMove(const juce::MouseEvent& e) {
    const Hit* h = hitAt(e.getPosition());
    const Kind k = h ? h->kind : none;
    const int i = h ? h->index : -1;
    bool clickable = h != nullptr;
    if (k == card && !cardClickable(snap.manifest.items[(size_t)i])) clickable = false;
    if (k == updNote && self && self->state() == SelfUpdate::upToDate) clickable = false;
    setMouseCursor(clickable ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    if (k != hoverKind || i != hoverIndex) { hoverKind = k; hoverIndex = i; repaint(); }
}

void MainComponent::mouseExit(const juce::MouseEvent&) { hoverKind = none; hoverIndex = -1; repaint(); }

void MainComponent::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    const auto pos = e.getPosition();
    const int delta = juce::roundToInt(w.deltaY * 160.0f);
    if (sideRect().contains(pos)) {
        if (sideContentH <= sideList.getHeight()) return;
        sideScrollY = juce::jlimit(0, sideContentH - sideList.getHeight(), sideScrollY - delta);
    } else if (mainRect().contains(pos)) {
        if (mainContentH <= mainRect().getHeight()) return;
        mainScrollY = juce::jlimit(0, mainContentH - mainRect().getHeight(), mainScrollY - delta);
    } else return;
    mouseMove(e);
    repaint();
}

bool MainComponent::keyPressed(const juce::KeyPress& k) {
    if ((k.getModifiers().isCommandDown() || k.getModifiers().isCtrlDown()) && (k.getTextCharacter() == 'f' || k.getTextCharacter() == 'F' || k.getKeyCode() == 'F')) {
        searchBox.grabKeyboardFocus();
        searchBox.selectAll();
        return true;
    }
    return false;
}

void MainComponent::setScope(Scope s) {
    scope = s;
    if (s == updScope) {
        for (auto i : allItems()) { const auto& it = snap.manifest.items[(size_t)i]; const auto st = rowState(it); ticked[it.id] = st.selectable && st.needed && isInstalled(it); touched.insert(it.id); }
    } else if (s == allScope) {
        for (auto i : allItems()) { const auto& it = snap.manifest.items[(size_t)i]; const auto st = rowState(it); ticked[it.id] = st.selectable && st.needed; touched.insert(it.id); }
    } else if (s == rmScope) rmTicked.clear();
    sideScrollY = 0;
    relayout();
}

// Why (2026-12-22, Bernd's wish: "ich will nicht immer auf Back to the list klicken"): after a run the tools and the tabs
// were blocked until the student clicked "Back to the list". Now a click on a tool, or on a tab, goes back by itself. The
// tool clicked is picked right away: for installing when something is to install, else for uninstalling. Nothing starts by
// that, the button below (and the question before removing) still comes. Only a run that is going on stays blocked.
bool MainComponent::cardClickable(const ItemDef& it) const {
    if (mode == picking) return eligible(it);
    if (!showsResult()) return false;
    const auto s = rowState(it);
    return (s.selectable && s.needed) || isInstalled(it);
}

void MainComponent::backToList(Scope s) {
    // back to the list: what the user picked stays picked (what is installed now drops out by itself),
    // what they left out stays out - also after a step that didn't work
    // (2026-12-14, PR #6: before, back to the list and the refresh button ticked every needed item again)
    mode = picking; runStatus.clear(); runQueue.clear(); doneKeys.clear(); rmTicked.clear();
    scope = s; sideScrollY = 0; runUninstall = false;
    recomputeDefaults(); relayout();
}

void MainComponent::toggleCard(int index) {
    if (index < 0 || index >= (int)snap.manifest.items.size()) return;
    const auto& it = snap.manifest.items[(size_t)index];
    if (showsResult()) {
        if (!cardClickable(it)) return;
        // after removing something, an installed tool is most likely the next one to remove
        const bool removing = runUninstall && isInstalled(it);
        const auto rs = rowState(it);
        const Scope s = !removing && rs.selectable && rs.needed ? selScope : rmScope;
        backToList(s);
        // picked, not toggled: a tool that didn't work is still ticked from before
        if (s == rmScope) rmTicked[it.id] = true; else { ticked[it.id] = true; touched.insert(it.id); }
        relayout();
        return;
    }
    if (mode != picking) return;
    if (!eligible(it)) return;
    if (scope == rmScope) rmTicked[it.id] = !(rmTicked.count(it.id) && rmTicked[it.id]);
    else {
        ticked[it.id] = !(ticked.count(it.id) && ticked[it.id]);
        touched.insert(it.id);
        scope = selScope;   // picking by hand: "Selected"
    }
    relayout();
}

void MainComponent::untickEverything() {
    if (mode != picking) return;
    if (scope == rmScope) rmTicked.clear();
    else {
        for (auto i : allItems()) { const auto& it = snap.manifest.items[(size_t)i]; ticked[it.id] = false; touched.insert(it.id); }
        scope = selScope;
    }
    relayout();
}

void MainComponent::mouseUp(const juce::MouseEvent& e) {
    const Hit* h = hitAt(e.getPosition());
    if (h == nullptr || !e.mouseWasClicked()) return;
    const bool menu = e.mods.isPopupMenu();
    const Kind kind = h->kind;
    const int idx = h->index;
    switch (kind) {
        case qicon: {
            auto& L = Look::get();
            L.setMode((Look::Mode)(((int)L.mode() + 1) % 3));
            applyLook();
            repaint();
            break;
        }
        case refresh:
            if (mode != running && catalog) { catalog->refresh(); detect(); }   // (what the user ticked or unticked stays)
            break;
        case searchClear: searchBox.setText({}, true); searchBox.grabKeyboardFocus(); break;
        case card:
            if (mode != picking && (menu || !showsResult())) break;
            if (menu) showCardMenu(idx); else toggleCard(idx);
            break;
        case scopeBtn:
            if (showsResult()) backToList((Scope)idx);
            if (mode == picking) setScope((Scope)idx);
            break;
        case chip: {
            if (mode != picking) break;
            const juce::String f = formatsHere()[idx];
            if (formats.count(f)) {
                int onHere = 0;
                for (auto& x : formatsHere()) if (formats.count(x)) onHere++;
                if (onHere > 1) formats.erase(f);   // at least one format stays on
            } else formats.insert(f);
            juce::StringArray all;
            for (auto& x : formats) all.add(x);
            settings().setValue("formats", all.joinIntoString(","));
            settings().saveIfNeeded();
            repaint();
            break;
        }
        case extra: {
            if (mode != picking) break;
            const juce::String id = idx == 0 ? "backup" : "keepkeys";
            extrasOn[id] = !(extrasOn.count(id) && extrasOn[id]);
            settings().setValue("extra." + id, extrasOn[id]);
            settings().saveIfNeeded();
            repaint();
            break;
        }
        case goBtn:
            if (mode == picking) {
                if (picked().empty()) break;
                if (scope == rmScope) { mode = confirm; sideScrollY = 0; relayout(); }
                else startRun(false);
            } else if (mode == confirm) startRun(true);
            else if (mode == running) runner.cancel();
            else if (mode == after) { mode = finished; sideScrollY = 0; relayout(); }
            else if (mode == finished) backToList(selScope);
            break;
        case untickAll: untickEverything(); break;
        case licBtn: showHelp(licenseHelp); break;
        case soundlyBtn: showHelp(soundlyHelp); break;
        case updKeys: {
            if (mode != picking) break;
            const auto items = shortcutItems();
            if (items.empty()) break;
            ticked.clear(); forced.clear();
            for (auto i : items) { const auto& it = snap.manifest.items[(size_t)i]; ticked[it.id] = true; touched.insert(it.id); forced.insert(it.id); }
            scope = selScope;
            startRun(false);
            forced.clear();
            break;
        }
        case backBtn: if (mode == confirm) { mode = picking; relayout(); } break;
        case showConfig:
            if (configFile.existsAsFile()) configFile.revealToUser(); else configFile.getParentDirectory().revealToUser();
            break;
        case saveLog: saveLogAs(); break;
        case mailLog: mailLogToSupport(); break;
        case showFiles: {
            const juce::File f = workFolder();
            if (f.isDirectory()) f.revealToUser(); else logFile().revealToUser();
            break;
        }
        // (no longer reached since 2026-12-14, PR #11: the steps have no click area any more; see the step lambda)
        case stepBtn:
            if (idx >= 0 && idx < (int)stepKeys.size()) { const auto k = stepKeys[(size_t)idx]; doneKeys[k] = !(doneKeys.count(k) && doneKeys[k]); repaint(); }
            break;
        case openGuide: {
            const juce::File f = kiloheartsInstaller();
            if (f.exists()) f.startAsProcess();
            break;
        }
        case updNote:
            if (!self) break;
            if (menu) showUpdateMenu();
            else if (self->state() == SelfUpdate::newerOut || self->state() == SelfUpdate::failed || self->state() == SelfUpdate::downloaded) self->install();
            break;
        case site: openUrl(kSchool); break;
        case barGo:
            if (barKind() == bernd) {
                for (auto i : allItems()) { const auto& it = snap.manifest.items[(size_t)i]; const auto s = rowState(it); if (s.selectable && s.needed) { ticked[it.id] = true; touched.insert(it.id); } }
                scope = selScope;
                startRun(false);
            } else if (self) self->install();
            break;
        case barLater:
            if (barKind() == bernd) {
                messageLater = true;
                settings().setValue("message.later", messageKey());
                settings().saveIfNeeded();
            } else selfLater = true;
            relayout();
            break;
        case barNotes:
            if (barKind() == bernd) showNotes();
            else if (self) openUrl(self->page());
            break;
        default: break;
    }
}

void MainComponent::showCardMenu(int index) {
    if (index < 0 || index >= (int)snap.manifest.items.size()) return;
    const ItemDef it = snap.manifest.items[(size_t)index];
    const Remote* r = remoteOf(it);
    const juce::String page = r != nullptr ? r->page : juce::String();
    juce::PopupMenu m;
    m.addItem(1, "What's new", page.isNotEmpty());
    m.addItem(2, "Open manual", it.manual.isNotEmpty());
    if (it.isFiles()) m.addItem(3, "Show where the files went", readRecord(it.id).files.size() > 0);
    // (2026-12-21, request: the license and code help also from the card, for students who skipped it after the install)
    if (it.id == "reaper") m.addItem(4, newLicenseWaiting() ? "Update REAPER license" + kEllipsis : reaperActivated() ? "REAPER license (already entered)" : "Enter REAPER license" + kEllipsis,
                                     reaperHere() && (!reaperActivated() || newLicenseWaiting()));
    if (it.id == "soundly") m.addItem(5, "Activate Soundly" + kEllipsis, isInstalled(it));
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(),
                    [w = juce::WeakReference<MainComponent>(this), it, page](int choice) {
        if (w == nullptr) return;
        if (choice == 1) w->openUrl(page);
        if (choice == 2) w->openUrl(it.manual);
        if (choice == 3) { const auto rec = readRecord(it.id); if (rec.files.size() > 0) juce::File(rec.files[0]).revealToUser(); }
        if (choice == 4) w->showHelp(licenseHelp);
        if (choice == 5) w->showHelp(soundlyHelp);
    });
}

// the right-click menu on Assembler's own update note
void MainComponent::showUpdateMenu() {
    if (!self) return;
    const auto st = self->state();
    if (st == SelfUpdate::downloading || st == SelfUpdate::installing || st == SelfUpdate::upToDate || st == SelfUpdate::asking) return;
    juce::PopupMenu m;
    const bool got = st == SelfUpdate::downloaded;
    if (got) {
        m.addItem(1, "Install now");
        m.addItem(2, onWindows() ? "Show in Explorer" : "Show in Finder");
    } else {
        m.addItem(3, "Download and install");
        m.addItem(4, "Download only (install later)");
    }
    m.addSeparator();
    if (!got) m.addItem(5, "Download to folder" + kEllipsis);
    m.addItem(6, "What's new (release page)");
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(),
                    [w = juce::WeakReference<MainComponent>(this)](int choice) {
        if (w == nullptr || !w->self) return;
        const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
        const juce::File downloads = home.getChildFile("Downloads");
        switch (choice) {
            case 1: case 3: w->self->install(); break;
            case 2: w->self->downloadedFile().revealToUser(); break;
            case 4: w->self->downloadOnly(downloads.isDirectory() ? downloads : home); break;
            case 5: {
                w->chooser = std::make_unique<juce::FileChooser>("Download Assembler to", downloads.isDirectory() ? downloads : home, "");
                w->chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                        [w](const juce::FileChooser& fc) {
                    if (w == nullptr || !w->self) return;
                    const auto f = fc.getResult();
                    if (f.isDirectory()) w->self->downloadOnly(f);
                });
                break;
            }
            case 6: w->openUrl(w->self->page()); break;
            default: break;
        }
    });
}

void MainComponent::openUrl(const juce::String& u) const {
    if (httpsUrl(u)) juce::URL(u).launchInDefaultBrowser();
}

void MainComponent::showNotes() {
    const juce::String n = snap.manifest.message.notes;
    if (httpsUrl(n)) { openUrl(n); return; }
    juce::AlertWindow::showAsync(juce::MessageBoxOptions()
        .withIconType(juce::MessageBoxIconType::InfoIcon)
        .withTitle(snap.manifest.message.title)
        .withMessage(n)
        .withButton("OK", 1).withAssociatedComponent(this), nullptr);
}

// ---- runs --------------------------------------------------------------------------------------------------------------------

bool MainComponent::touchesReaper() const {
    for (auto i : picked()) {
        const auto& it = snap.manifest.items[(size_t)i];
        if (it.isFiles() || it.installType == "dylib" || it.installType == "dll") return true;
    }
    return false;
}

Plan MainComponent::makePlan(bool uninstall) const {
    Plan pl;
    bool reaperStuff = false;
    for (auto i : picked()) {
        const auto& it = snap.manifest.items[(size_t)i];
        PlanItem p;
        p.item = it;
        if (auto* r = remoteOf(it)) p.remote = *r;
        if (it.source == "url" && p.remote.asset.isEmpty()) p.remote.asset = it.link;
        if (it.source == "url" && it.detect == "manual" && p.remote.version.isEmpty()) p.remote.version = it.version;
        if (auto iit = installed.find(it.id); iit != installed.end()) p.before = iit->second;
        if (const KnownTool* k = snap.knownFor(it)) {
            p.known = *k;
            p.isKnown = true;
            for (auto& [f, c] : k->formats) { p.choices.addIfNotAlreadyThere(c); if (formats.count(f)) p.on.addIfNotAlreadyThere(c); }
            for (auto& c : k->always) { p.choices.addIfNotAlreadyThere(c); p.on.addIfNotAlreadyThere(c); }
            if (!uninstall && k->plugin) {
                bool anyFormat = false;
                for (auto& [f, c] : k->formats) anyFormat = anyFormat || formats.count(f) > 0;
                if (!anyFormat) continue;   // (none of the picked formats exists for this plug-in here)
            }
        }
        reaperStuff = reaperStuff || it.isFiles() || it.installType == "dylib" || it.installType == "dll";
        pl.items.push_back(p);
    }
    pl.uninstall = uninstall;
    // (2026-12-22, Bernd's wish: the tick counts when removing too; before, removing always made a backup)
    pl.backup = reaperStuff && extrasOn.count("backup") && extrasOn.at("backup");
    pl.keepOwnKeys = !extrasOn.count("keepkeys") || extrasOn.at("keepkeys");
    return pl;
}

void MainComponent::startRun(bool uninstall) {
    if (testMode || runner.isRunning()) return;
    Plan pl = makePlan(uninstall);
    if (pl.items.empty()) return;
    if (pl.backup) {
        // the student asked for a backup: they say where it goes (the folder used last time is
        // offered first). Without "Back up my REAPER settings first" ticked there is no backup and no question.
        // (asking for the folder: 2026-12-09, version 0.1.8 beta; no question without the tick: 2026-12-14, PR #10)
        const juce::File last(settings().getValue("backup.dir", ""));
        const juce::File docs = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
        const juce::File start = last.isDirectory() ? last : docs;
        chooser = std::make_unique<juce::FileChooser>("Where should Assembler save your backup? (Pick a folder)", start, "");
        chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                             [w = juce::WeakReference<MainComponent>(this), pl](const juce::FileChooser& fc) {
            if (w == nullptr) return;
            const auto f = fc.getResult();
            if (!f.isDirectory()) {
                juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::InfoIcon)
                    // (2026-12-22, check of the whole app: before, it said "installed" also when removing)
                    .withTitle(pl.uninstall ? "Nothing was removed" : "Nothing was installed")
                    .withMessage("Assembler needs a folder for your backup first. Please try again and pick one.")
                    .withButton("OK", 1).withAssociatedComponent(w.get()), nullptr);
                return;
            }
            settings().setValue("backup.dir", f.getFullPathName());
            settings().saveIfNeeded();
            w->beginRun(pl, f);
        });
        return;
    }
    beginRun(pl, juce::File());
}

// Why the plan comes along (2026-12-22, bug): it used to be made again here, after the student picked the backup folder.
// By then the "forced" mark of "Reinstall shortcuts" was gone, so with "Back up my REAPER settings first" ticked (the
// default) and up-to-date shortcuts nothing happened. Now the run is what the student clicked.
void MainComponent::beginRun(Plan pl, const juce::File& backupDir) {
    if (testMode || runner.isRunning()) return;
    pl.backupDir = backupDir;
    if (pl.items.empty()) return;
    runQueue.clear();
    for (auto& it : pl.items) runQueue.push_back(it.item.id);
    runUninstall = pl.uninstall;
    doneKeys.clear();
    foundKilohearts = false;
    khOpened = false;
    mode = running;
    runStatus.clear();
    sideScrollY = 0;
    runner.start(pl);
    runStatus = runner.status();
    relayout();
}

void MainComponent::runFinished() {
    if (mode != running) return;
    runStatus = runner.status();
    int bad = 0;
    bool afterStuff = false;
    for (auto& id : runQueue) {
        const auto f = runStatus.find(id);
        if (f == runStatus.end()) continue;
        if (f->second.phase == ItemStatus::failed) bad++;
        const ItemDef* it = snap.item(id);
        if (f->second.phase == ItemStatus::done && it != nullptr)
            afterStuff = afterStuff || (!runUninstall && guideFor(id) != nullptr) || it->isFiles() || it->isPlugin() || it->installType == "dylib" || it->installType == "dll";
    }
    // Why (2026-12-21, Bernd's wish): the Kilohearts plug-ins can only be installed and updated in the Kilohearts
    // Installer, Assembler can't do it. So when the installer is on this computer, Assembler opens it after every run
    // that went through (updates or installs, also when Kilohearts itself wasn't in the run), and the "Almost done"
    // note shows the steps. Not after removing, and not after a run with errors: then the log and the fixes come first.
    khOpened = false;
    if (const ItemDef* kh = snap.item("kilohearts"); !runUninstall && bad == 0 && kh != nullptr && kh->here && kh->visible) {
        const juce::File app = kiloheartsInstaller();
        if (app.exists()) khOpened = app.startAsProcess();
    }
    if (khOpened) afterStuff = true;
    mode = bad > 0 || !afterStuff ? finished : after;
    logHandled = false; savedLog = juce::File();
    logBlinks = mode == finished && seriousFailures() > 0 ? 8 : 0;   // about 6 seconds, then the box stays still
    // what the students still have to do by hand: a note over the window, the list on the side is easy to overlook
    if (mode == after) buildAfterNote();
    sideScrollY = 0;
    detect();
    juce::WeakReference<MainComponent> weak(this);
    juce::Timer::callAfterDelay(6000, [weak] { if (weak != nullptr && !weak->runner.isRunning()) weak->detect(); });
    relayout();
}

// ---- the log after errors ---------------------------------------------------------------------------------------------

int MainComponent::seriousFailures() const {
    // what a student fixes alone (Assembler already says how): no internet, a broken download, REAPER still open,
    // admin rights, removing an app in Windows Settings. Everything else is a case for support.
    // (2026-12-14, PR #7: Bernd wants the log box calm for problems the student can fix alone)
    int n = 0;
    for (auto& [id, st] : runStatus) {
        if (st.phase != ItemStatus::failed) continue;
        const auto& w = st.note;
        const bool own = w.startsWithIgnoreCase("Download failed") || w.containsIgnoreCase("try again")
                      || w.containsIgnoreCase("Windows Settings") || w.containsIgnoreCase("administrator rights");
        if (!own) n++;
    }
    return n;
}

juce::File MainComponent::logCopyName() const {
    return juce::File::getSpecialLocation(juce::File::userDesktopDirectory)
        .getChildFile("Assembler-log-" + juce::Time::getCurrentTime().formatted("%Y-%m-%d-%H%M") + ".txt");
}

bool MainComponent::writeLogCopy(const juce::File& to) const {
    // a few lines on top, so support knows which computer and which run it is; then the whole log
    juce::String head;
    head << "Assembler " << ADA_VERSION_SHOWN << " log, saved " << juce::Time::getCurrentTime().formatted("%Y-%m-%d %H:%M") << "\n"
         << "Computer: " << juce::SystemStats::getOperatingSystemName() << ", " << juce::SystemStats::getCpuModel() << "\n";
    for (auto& id : runQueue) {
        const auto f = runStatus.find(id);
        if (f != runStatus.end() && f->second.phase == ItemStatus::failed) head << "Didn't work: " << id << ": " << f->second.note << "\n";
    }
    head << "----------------------------------------------------------------\n";
    const juce::String body = logFile().existsAsFile() ? logFile().loadFileAsString() : juce::String("(the log file is missing: " + logPlace() + ")\n");
    return to.replaceWithText(head + body, false, false, "\n");
}

void MainComponent::saveLogAs() {
    juce::WeakReference<MainComponent> weak(this);
    chooser = std::make_unique<juce::FileChooser>("Save the Assembler log", logCopyName(), "*.txt");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                         [weak](const juce::FileChooser& fc) {
        if (weak == nullptr) return;
        auto f = fc.getResult();
        if (f == juce::File()) return;
        if (!f.hasFileExtension("txt")) f = f.withFileExtension("txt");
        if (weak->writeLogCopy(f)) { weak->savedLog = f; weak->logHandled = true; f.revealToUser(); }
        else juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::WarningIcon)
                 .withTitle("The log couldn't be saved").withMessage("Please pick another folder, for example your Desktop.")
                 .withButton("OK", 1).withAssociatedComponent(weak.get()), nullptr);
        weak->repaint();
    });
}

void MainComponent::mailLogToSupport() {
    // a mail link can't carry a file: Assembler saves the log on the desktop, shows it, and opens a prepared mail;
    // the student drags the file into the mail. The mail also carries the last lines of the log, in case they forget.
    // (2026-12-14, PR #5, version 0.1.14 beta)
    if (!savedLog.existsAsFile()) {
        const auto f = logCopyName();
        if (writeLogCopy(f)) savedLog = f;
    }
    juce::String failedList, tail;
    for (auto& id : runQueue) {
        const auto f = runStatus.find(id);
        const ItemDef* it = snap.item(id);
        if (f != runStatus.end() && f->second.phase == ItemStatus::failed)
            failedList << "- " << (it != nullptr ? it->name : id) << ": " << f->second.note << "\n";
    }
    juce::StringArray lines;
    lines.addLines(logFile().loadFileAsString());
    lines.removeEmptyStrings();
    for (int i = lines.size() - 1, n = 0; i >= 0 && n < 1200; i--) {
        if (lines[i].contains("---- run with")) { tail = lines[i] + "\n" + tail; break; }
        tail = lines[i] + "\n" + tail;
        n += lines[i].length();
    }
    juce::String link;
    // Why the loop (2026-12-22, check of the whole app): Windows opens links only up to about 2000 characters, and spaces and
    // line breaks count three times in a mail link. A longer mail would not open at all: the oldest log lines go until it fits.
    for (;;) {
        juce::String body;
        body << "Hello,\n\nsome steps in Assembler didn't work:\n" << failedList << "\n"
             << (savedLog.existsAsFile() ? "The whole log is attached: " + savedLog.getFileName() + " (on my Desktop).\n\n"
                                         : "Please find the log here: " + logPlace() + "\n\n")
             << "Assembler " << ADA_VERSION_SHOWN << ", " << juce::SystemStats::getOperatingSystemName() << "\n\n"
             << "The last lines of the log:\n" << tail;
        const juce::String subject = "Assembler " + juce::String(ADA_VERSION_SHOWN) + ": installation problem";
        link = "mailto:" + juce::String(kSupport) + "?subject=" + juce::URL::addEscapeChars(subject, true)
                                + "&body=" + juce::URL::addEscapeChars(body.replace("\n", "\r\n"), true);
        if (link.length() <= 2000 || tail.isEmpty()) break;
        tail = tail.fromFirstOccurrenceOf("\n", false, false);
    }
    if (savedLog.existsAsFile()) savedLog.revealToUser();
    const bool opened = juce::URL(link).launchInDefaultBrowser();
    logHandled = true;
    repaint();
    const juce::String where = savedLog.existsAsFile() ? "The log is saved on your Desktop:\n" + savedLog.getFileName() : "The log is here:\n" + logPlace();
    juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(juce::MessageBoxIconType::InfoIcon)
        .withTitle(opened ? "Please attach the log to the mail" : "Please send the log by mail")
        .withMessage(opened ? where + "\n\nYour mail program opens with a mail to " + juce::String(kSupport)
                              + ". Drag the log file into the mail, then send it."
                            : where + "\n\nAssembler couldn't open your mail program. Please write to " + juce::String(kSupport)
                              + " and attach this file.")
        .withButton("OK", 1).withAssociatedComponent(this), nullptr);
}

void MainComponent::timerCallback() {
    if (++blinkTicks >= 7) {
        blinkTicks = 0; blinkOn = !blinkOn;
        if (logBlinks > 0 && --logBlinks == 0) blinkOn = true;
        if ((self && self->state() == SelfUpdate::newerOut) || (mode == finished && !logHandled)) repaint();
    }
    const bool selfBusy = self && (self->state() == SelfUpdate::downloading || self->state() == SelfUpdate::installing);
    if (mode == running || selfBusy) repaint();
    if (mode == after) {
        // the Kilohearts Installer puts its plug-ins in the plug-in folders by itself: Assembler looks for them
        if (!foundKilohearts && ++watchTicks >= 20) {
            watchTicks = 0;
            for (bool user : { false, true })
                for (auto& [f, d] : pluginFolders(user)) if (d.getChildFile("Kilohearts").isDirectory()) foundKilohearts = true;
        }
        repaint();
    }
}

} // namespace ada

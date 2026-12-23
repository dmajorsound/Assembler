// See MainComponent.h: what is shown and picked, where everything is, mouse and keys.
// Layout and colors follow the approved landscape preview (Assembler, 2026-12-04), which follows Collector.
#include "MainComponent.h"
#include "Guides.h"
#include "Util.h"

namespace ada {

static constexpr float UMIN = 0.56f, UMAX = 1.3f, CARD_W = 152.0f, CARD_H = 156.0f, CARD_GAP = 10.0f, CAT_GAP = 18.0f;
static constexpr const char* kSchoolPage = "https://www.spengergasse.at/";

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
        if (!threadShouldExit()) cb(std::move(r));
    }
    const Catalog::Snapshot snap;
    const Done cb;
};
} // namespace

// ---- setup -----------------------------------------------------------------------------------------------------------

MainComponent::MainComponent(bool off) : offline(off) {
    setOpaque(true);
    setWantsKeyboardFocus(true);
    for (auto& f : juce::StringArray::fromTokens(settings().getValue("formats", "vst3,au,clap"), ",", ""))
        if (f.isNotEmpty()) formats.insert(f);
    backupFirst = settings().getBoolValue("extra.backup", true);
    keepOwnKeys = settings().getBoolValue("extra.keepkeys", true);

    searchBox.setMultiLine(false);
    searchBox.setReturnKeyStartsNewLine(false);
    searchBox.setIndents(0, 0);
    searchBox.setBorder({});
    searchBox.addListener(this);
    addAndMakeVisible(searchBox);
    applyLook();

    licenses.onChange = [this] { relayout(); };
    licenses.refresh();
    if (!offline) {
        catalog = std::make_unique<Catalog>();
        catalog->onChange = [this] { catalogChanged(); };
        snap = catalog->snapshot();
        licenses.setVault(snap.manifest.vault);
        self = std::make_unique<SelfUpdate>();
        self->onChange = [this] { selfUpdateChanged(); };
        self->onQuitForUpdate = [this] { if (onQuitForUpdate) onQuitForUpdate(); };
        detect();
    }
    runner.onChange = [this] { statusNews = true; };   // (shown by the timer)
    runner.onFinished = [this] { runFinished(); };
    juce::Desktop::getInstance().addDarkModeSettingListener(this);
    setSize(juce::jlimit(kMinW, kMaxW, settings().getIntValue("win.w", kDefaultW)), juce::jlimit(kMinH, kMaxH, settings().getIntValue("win.h", kDefaultH)));
    startTimer(100);
}

MainComponent::~MainComponent() {
    juce::Desktop::getInstance().removeDarkModeSettingListener(this);
    stopTimer();
    settings().saveIfNeeded();   // (the size of the window)
    detector.reset();
}

// (the search field's blue frame is drawn here, not by the field)
void MainComponent::focusOfChildComponentChanged(FocusChangeType) { repaint(searchRect().expanded(2)); }

void MainComponent::applyLook() {
    styleTextBox(searchBox, Look::get().sans(14.0f), "Search tools and plug-ins");
    if (helpLayer != nullptr) helpLayer->restyle();
}

void MainComponent::resized() {
    if (noteLayer != nullptr) noteLayer->setBounds(getLocalBounds());
    if (helpLayer != nullptr) helpLayer->setBounds(getLocalBounds());
    // (only noted here: the settings file saves itself a moment later. Before 2026-12-23 it was written to disk for every
    // step while the student dragged the window's corner)
    if (!testMode && getWidth() >= kMinW) { settings().setValue("win.w", getWidth()); settings().setValue("win.h", getHeight()); }
    relayout();
}

void MainComponent::catalogChanged() {
    auto fresh = catalog->snapshot();
    const bool listChanged = snap.manifest.revision != fresh.manifest.revision || snap.manifest.items.size() != fresh.manifest.items.size();
    snap = std::move(fresh);
    if (listChanged) detect();
    licenses.setVault(snap.manifest.vault);
    relayout();
}

void MainComponent::detect() {
    if (offline) return;
    detecting = installed.empty();
    detector.reset();
    detector = std::make_unique<Detector>(snap, [w = juce::WeakReference<MainComponent>(this)](std::map<juce::String, InstalledInfo> r) {
        juce::MessageManager::callAsync([w, r = std::move(r)] {
            if (w == nullptr) return;
            w->installed = r;
            w->detecting = false;
            w->relayout();
        });
    });
}

// ---- the items -------------------------------------------------------------------------------------------------------

std::vector<int> MainComponent::allItems() const {
    std::vector<int> r;
    for (int i = 0; i < (int)snap.manifest.items.size(); i++)
        if (itemAt(i).visible && itemAt(i).here) r.push_back(i);
    return r;
}

bool MainComponent::matchesQuery(const ItemDef& it) const {
    const juce::String q = searchBox.getText().trim().toLowerCase();
    if (q.isEmpty()) return true;
    const juce::String hay = (it.name + " " + it.what + " " + it.group + " " + tagsFor(it)).toLowerCase();
    for (auto& w : juce::StringArray::fromTokens(q, " ", "")) if (w.isNotEmpty() && !hay.contains(w)) return false;
    return true;
}

std::vector<MainComponent::Section> MainComponent::sections() const {
    std::vector<Section> out;
    for (auto i : allItems()) {
        const auto& it = itemAt(i);
        if (!matchesQuery(it)) continue;
        auto s = std::find_if(out.begin(), out.end(), [&](const Section& x) { return x.title == it.group; });
        if (s == out.end()) s = out.insert(out.end(), { it.group, {} });
        s->items.push_back(i);
    }
    // REAPER, Soundly, Plug-ins, Tools first; sections Bernd adds follow in their own order
    static const juce::StringArray first { "REAPER", "Soundly", "Plug-ins", "Tools" };
    const auto rank = [](const Section& s) { const int k = first.indexOf(s.title, true); return k < 0 ? first.size() : k; };
    std::stable_sort(out.begin(), out.end(), [&](const Section& a, const Section& b) { return rank(a) < rank(b); });
    return out;
}

std::vector<int> MainComponent::shortcutItems() const {
    std::vector<int> r;
    for (auto i : allItems()) {
        const auto& it = itemAt(i);
        if (it.isFiles() && std::any_of(it.files.begin(), it.files.end(), [](const FileDef& f) { return f.mode == "merge"; })) r.push_back(i);
    }
    return r;
}

bool MainComponent::anyFiles() const {
    for (auto i : allItems()) if (itemAt(i).goesIntoReaper()) return true;
    return false;
}

bool MainComponent::anyChips() const {
    for (auto i : allItems()) if (itemAt(i).isPlugin() && snap.knownFor(itemAt(i)) != nullptr) return true;
    return false;
}

const Remote* MainComponent::remoteOf(const ItemDef& it) const {
    const auto f = snap.remote.find(it.id);
    return f == snap.remote.end() ? nullptr : &f->second;
}

juce::Image MainComponent::iconOf(const juce::String& id) const {
    const auto f = snap.icons.find(id);
    return f == snap.icons.end() ? juce::Image() : f->second;
}

bool MainComponent::isInstalled(const ItemDef& it) const {
    const auto f = installed.find(it.id);
    return f != installed.end() && f->second.present;
}

ItemState MainComponent::stateOf(const ItemDef& it) const {
    const auto f = installed.find(it.id);
    return itemState(it, remoteOf(it), f == installed.end() ? nullptr : &f->second, detecting);
}

juce::StringArray MainComponent::formatsHere() {
#if JUCE_WINDOWS
    return { "vst3", "clap" };
#else
    return { "vst3", "au", "clap" };
#endif
}

juce::String MainComponent::beforeText(const ItemDef& it) const {
    const bool win = onWindows();
    if (it.isFiles()) return "Assembler saves a backup first (in a folder you choose), then copies the course files into REAPER.";
    if (it.isExtensionFile()) return "Assembler copies it into your REAPER folder. Please quit REAPER first.";
    // (2026-12-21, Bernd's wish: say before the run that the plug-ins are installed by the student, not by Assembler)
    if (it.id == "kilohearts") return juce::String(win ? "" : "Your Mac asks for your password. ")
                                      + "Then the Kilohearts Installer opens. In it you install the plug-ins yourself, Assembler shows you how.";
    if (it.isPlugin() && snap.knownFor(it) != nullptr) {
        const auto f = installed.find(it.id);
        const juce::String version = f != installed.end() && f->second.present ? f->second.version : juce::String();
        return version.isNotEmpty() ? "Replaces your version " + shownVersion(version) + ". Takes a few seconds." : juce::String("Installs in a few seconds.");
    }
    if (it.isPlugin()) return "A small installer runs in the background.";
    return win ? it.name + " installs by itself. Windows asks for permission."
               : "Your Mac asks for your password. " + it.name + " installs by itself.";
}

juce::String MainComponent::removeText(const ItemDef& it) {
    // (2026-12-22: Windows can ask too, see removeElevated in RunnerRemove.cpp)
    if (it.isPlugin()) return juce::String("Removes the plug-in. Your presets stay.") + (onWindows() ? " Windows may ask for permission." : "");
    if (it.isExtensionFile()) return "Removes the extension from your REAPER folder.";
    if (it.isFiles()) return "Takes out the files and shortcuts Assembler added. Your own stay.";
    if (it.id == "kilohearts") return "Removes the installer app and its plug-ins. Your account stays.";
    return onWindows() ? "Runs its own uninstaller. Your settings stay. Windows asks for permission." : "Moves the app to the Trash. Your account stays.";
}

// ---- what the user picked ----------------------------------------------------------------------------------------------

bool MainComponent::eligible(const ItemDef& it) const { return scope == rmScope ? isInstalled(it) : stateOf(it).canInstall(); }

std::vector<int> MainComponent::picked() const {
    std::vector<int> r;
    for (auto i : allItems()) {
        const auto& it = itemAt(i);
        if (isTicked(it) && (eligible(it) || (scope != rmScope && forced.count(it.id) > 0))) r.push_back(i);
    }
    return r;
}

juce::int64 MainComponent::pickedBytes() const {
    juce::int64 b = 0;
    for (auto i : picked()) if (auto* r = remoteOf(itemAt(i))) b += r->size;
    return b;
}

bool MainComponent::touchesReaper() const {
    for (auto i : picked()) if (itemAt(i).goesIntoReaper()) return true;
    return false;
}

int MainComponent::updatesWaiting() const {
    int n = 0;
    for (auto i : allItems()) if (stateOf(itemAt(i)).canInstall()) n++;
    return n;
}

void MainComponent::setScope(Scope s) {
    scope = s;
    if (s == rmScope) rmTicked.clear();
    else if (s == updScope || s == allScope) {
        ticked.clear();
        for (auto i : allItems())
            if (stateOf(itemAt(i)).canInstall() && (s == allScope || isInstalled(itemAt(i)))) ticked.insert(itemAt(i).id);
    }
    sideScrollY = 0;
    relayout();
}

// Why (2026-12-22, Bernd's wish: "ich will nicht immer auf Back to the list klicken"): after a run the tools and the tabs
// were blocked until the student clicked "Back to the list". Now a click on a tool, or on a tab, goes back by itself. The
// tool clicked is picked right away: for installing when something is to install, else for uninstalling. Nothing starts by
// that, the button below (and the question before removing) still comes. Only a run that is going on stays blocked.
bool MainComponent::cardClickable(const ItemDef& it) const {
    if (mode == picking) return eligible(it);
    return showsResult() && (stateOf(it).canInstall() || isInstalled(it));
}

void MainComponent::backToList(Scope s) {
    // back to the list: what the user picked stays picked (what is installed now drops out by itself),
    // what they left out stays out - also after a step that didn't work
    // (2026-12-14, PR #6: before, back to the list and the refresh button ticked every needed item again)
    mode = picking; runStatus.clear(); runQueue.clear(); rmTicked.clear();
    scope = s; sideScrollY = 0; runUninstall = false;
    relayout();
}

void MainComponent::toggleCard(int index) {
    const auto& it = itemAt(index);
    if (!cardClickable(it)) return;
    if (showsResult()) {
        // after removing something, an installed tool is most likely the next one to remove
        const bool removing = runUninstall && isInstalled(it);
        const Scope s = !removing && stateOf(it).canInstall() ? selScope : rmScope;
        backToList(s);
        // picked, not toggled: a tool that didn't work is still ticked from before
        (s == rmScope ? rmTicked : ticked).insert(it.id);
    } else {
        auto& set = scope == rmScope ? rmTicked : ticked;
        if (set.erase(it.id) == 0) set.insert(it.id);
        if (scope != rmScope) scope = selScope;   // picking by hand: "Selected"
    }
    relayout();
}

void MainComponent::untickEverything() {
    if (mode != picking) return;
    if (scope == rmScope) rmTicked.clear();
    else { ticked.clear(); scope = selScope; }
    relayout();
}

void MainComponent::toggleFormat(const juce::String& format) {
    if (mode != picking) return;
    if (formats.count(format) > 0) {
        int onHere = 0;
        for (auto& f : formatsHere()) onHere += (int)formats.count(f);
        if (onHere > 1) formats.erase(format);   // at least one format stays on
    } else formats.insert(format);
    juce::StringArray all;
    for (auto& f : formats) all.add(f);
    settings().setValue("formats", all.joinIntoString(","));
    settings().saveIfNeeded();
    repaint();
}

void MainComponent::toggleExtra(Extra e) {
    if (mode != picking) return;
    bool& on = e == backupExtra ? backupFirst : keepOwnKeys;
    on = !on;
    settings().setValue(e == backupExtra ? "extra.backup" : "extra.keepkeys", on);
    settings().saveIfNeeded();
    repaint();
}

// ---- the green bar (Bernd's message, or a newer Assembler) -------------------------------------------------------------------

MainComponent::BarKind MainComponent::barKind() const {
    if (mode != picking) return noBar;
    if (self && !selfLater && self->state() != SelfUpdate::asking && self->state() != SelfUpdate::upToDate) return selfBar;
    // Bernd's message is about updates: it shows only while something is still to update on this computer
    // (Bernd's wish, 2026-12-14, PR #10: the bar showed even when everything was up to date)
    if (snap.manifest.message.show && !messageLater && !messageHidden() && updatesWaiting() > 0) return bernd;
    return noBar;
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

MainComponent::BarSpec MainComponent::barSpec() const {
    BarSpec b;
    const BarKind kind = barKind();
    if (kind == bernd) {
        const auto& message = snap.manifest.message;
        b.bold = message.title; b.rest = " " + message.body;
        b.go = true; b.goLabel = "Update"; b.later = true; b.notes = message.notes.isNotEmpty();
        return b;
    }
    if (kind != selfBar) return b;
    const juce::String v = shownVersion(self->tag());
    switch (self->state()) {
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

void MainComponent::barClicked(Kind k) {
    const bool fromBernd = barKind() == bernd;
    if (k == barGo && fromBernd) {
        for (auto i : allItems()) if (stateOf(itemAt(i)).canInstall()) ticked.insert(itemAt(i).id);
        scope = selScope;
        startRun(false);
    } else if (k == barGo) {
        if (self) self->install();
    } else if (k == barLater) {
        if (fromBernd) {
            messageLater = true;
            settings().setValue("message.later", messageKey());
            settings().saveIfNeeded();
        } else selfLater = true;
        relayout();
    } else if (fromBernd) showNotes();
    else if (self) openUrl(self->page());
}

// ---- where everything is -----------------------------------------------------------------------------------------------

juce::Rectangle<int> MainComponent::mainRect() const { return { 0, HEADER, getWidth() - SIDE_W, getHeight() - HEADER - FOOTER }; }
juce::Rectangle<int> MainComponent::sideRect() const { return { getWidth() - SIDE_W, HEADER, SIDE_W, getHeight() - HEADER - FOOTER }; }
juce::Rectangle<int> MainComponent::refreshRect() const { return { 190, 23, 28, 28 }; }
juce::Rectangle<int> MainComponent::searchRect() const {
    const int left = 234, right = getWidth() - PAD - 250 - 20;
    return { left, 18, juce::jlimit(180, 480, right - left), 38 };
}

void MainComponent::relayout() {
    layout();
    repaint();
}

void MainComponent::repaintHit(Kind k, int index) {
    for (auto& h : hits) if (h.kind == k && h.index == index) repaint(onScreen(h).expanded(2));
}

void MainComponent::layout() {
    hits.clear();
    layoutHeader();
    layoutCards();
    layoutBar();
    layoutSide();
    layoutFooter();
}

void MainComponent::layoutHeader() {
    hits.push_back({ { PAD, 16, 42, 42 }, qicon, 0, fixedPart });
    hits.push_back({ refreshRect(), refresh, 0, fixedPart });
    const auto sr = searchRect();
    searchBox.setBounds(sr.getX() + 36, sr.getY() + 6, sr.getWidth() - 36 - 36, sr.getHeight() - 12);
    if (searchBox.getText().isNotEmpty()) hits.push_back({ { sr.getRight() - 32, sr.getY() + 7, 24, 24 }, searchClear, 0, fixedPart });
}

// the categories side by side as long as they fit, as big as possible without scrolling
void MainComponent::layoutCards() {
    const auto mr = mainRect();
    const int availW = mr.getWidth() - 2 * PAD;
    barBox = barKind() != noBar && !detecting ? juce::Rectangle<int>(PAD, 12, availW, 44) : juce::Rectangle<int>();
    const int top = barBox.isEmpty() ? 0 : 12 + 44 + 4;
    const auto secs = sections();
    const auto place = [&](float scale) -> int {   // returns the height
        boxes.clear(); heads.clear();
        const float cw = CARD_W * scale, ch = CARD_H * scale;
        float x = 0; int y = top; int rowH = 0;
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
    cardScale = juce::jmax(UMIN, juce::jmin(UMAX, (float)(availW - 40) / (5.0f * CARD_W)));
    mainContentH = place(cardScale);
    for (int i = 0; i < 8 && mainContentH > mr.getHeight() && cardScale > UMIN + 0.0005f; i++) {
        cardScale = juce::jmax(UMIN, cardScale * juce::jmin((float)mr.getHeight() / (float)mainContentH, 0.985f));
        mainContentH = place(cardScale);
    }
    mainScrollY = juce::jlimit(0, juce::jmax(0, mainContentH - mr.getHeight()), mainScrollY);
    for (auto& b : boxes) hits.push_back({ b.r.toNearestInt(), card, b.item, cardsPart });
}

// the buttons in the green bar, right to left
void MainComponent::layoutBar() {
    if (barBox.isEmpty()) return;
    const auto b = barSpec();
    int right = barBox.getRight() - 8;
    const auto button = [&](bool shown, Kind k, int w) {
        if (!shown) return;
        hits.push_back({ { right - w, barBox.getY() + 8, w, 28 }, k, 0, cardsPart });
        right -= w + 4;
    };
    button(b.go, barGo, 110);
    button(b.later, barLater, 52);
    button(b.notes, barNotes, 90);
}

void MainComponent::layoutFooter() {
    const int y = getHeight() - FOOTER + 6;
    const auto school = schoolRect();
    hits.push_back({ { (int)school.getX() - 4, y, (int)school.getWidth() + 8, 22 }, site, 0, fixedPart });
    if (const auto note = footerNote(); note.clickable)
        hits.push_back({ { (int)(note.place.getX() - 15 - 4), y, (int)(note.place.getWidth() + 15 + 12), 22 }, updNote, 0, fixedPart });
}

juce::Rectangle<int> MainComponent::onScreen(const Hit& h) const {
    if (h.region == cardsPart) return h.r.translated(0, HEADER - mainScrollY);
    if (h.region == sidePart) return h.r.translated(0, -sideScrollY);
    return h.r;
}

const MainComponent::Hit* MainComponent::hitAt(juce::Point<int> p) const {
    for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
        if (it->region == cardsPart && !mainRect().contains(p)) continue;
        if (it->region == sidePart && !sideList.contains(p)) continue;
        if (onScreen(*it).contains(p)) return &*it;
    }
    return nullptr;
}

// ---- mouse and keys ----------------------------------------------------------------------------------------------------------

void MainComponent::mouseMove(const juce::MouseEvent& e) {
    const Hit* h = hitAt(e.getPosition());
    const Kind k = h ? h->kind : none;
    const int i = h ? h->index : -1;
    const bool clickable = h != nullptr && (k != card || cardClickable(itemAt(i)));
    setMouseCursor(clickable ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    hoverOver(k, i);
}

void MainComponent::mouseExit(const juce::MouseEvent&) { hoverOver(none, -1); }

void MainComponent::hoverOver(Kind k, int index) {
    if (k == hoverKind && index == hoverIndex) return;
    repaintHit(hoverKind, hoverIndex);
    hoverKind = k; hoverIndex = index;
    repaintHit(k, index);
}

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
    const auto mods = k.getModifiers();
    const auto ch = juce::CharacterFunctions::toLowerCase(k.getTextCharacter());
    if ((mods.isCommandDown() || mods.isCtrlDown()) && (ch == 'f' || k.getKeyCode() == 'F')) {
        searchBox.grabKeyboardFocus();
        searchBox.selectAll();
        return true;
    }
    return false;
}

void MainComponent::mouseUp(const juce::MouseEvent& e) {
    const Hit* h = hitAt(e.getPosition());
    if (h == nullptr || !e.mouseWasClicked()) return;
    const bool menu = e.mods.isPopupMenu();
    const int index = h->index;   // (h itself is gone as soon as a click makes a new layout)
    switch (const Kind kind = h->kind) {
        case qicon:       cycleLook(); break;
        case refresh:     if (mode != running && catalog) { catalog->refresh(); detect(); } break;   // (what the user ticked or unticked stays)
        case searchClear: searchBox.setText({}, true); searchBox.grabKeyboardFocus(); break;
        case card:
            if (!menu) toggleCard(index);
            else if (mode == picking) showCardMenu(index);
            break;
        case scopeBtn:
            if (showsResult()) backToList((Scope)index);
            if (mode == picking) setScope((Scope)index);
            break;
        case chip:        toggleFormat(formatsHere()[index]); break;
        case extra:       toggleExtra((Extra)index); break;
        case untickAll:   untickEverything(); break;
        case goBtn:       go(); break;
        case backBtn:     if (mode == confirm) { mode = picking; relayout(); } break;
        case updKeys:     reinstallShortcuts(); break;
        case licBtn:      showHelp(HelpLayer::license); break;
        case soundlyBtn:  showHelp(HelpLayer::soundly); break;
        case openGuide:   if (const auto app = kiloheartsInstaller(); app.exists()) app.startAsProcess(); break;
        case saveLog:     saveLogAs(); break;
        case mailLog:     mailLogToSupport(); break;
        case showFiles:   (workFolder().isDirectory() ? workFolder() : logFile()).revealToUser(); break;
        case updNote:     if (menu) showUpdateMenu(); else installSelf(); break;
        case site:        openUrl(kSchoolPage); break;
        case barGo: case barLater: case barNotes: barClicked(kind); break;
        case none: break;
    }
}

// ---- clicks that open something ------------------------------------------------------------------------------------------

// the Assembler icon: System -> Dark -> Light
void MainComponent::cycleLook() {
    auto& L = Look::get();
    L.setMode((Look::Mode)(((int)L.mode() + 1) % 3));
    applyLook();
    repaint();
}

void MainComponent::go() {
    switch (mode) {
        case picking:
            if (picked().empty()) return;
            if (scope != rmScope) { startRun(false); return; }
            mode = confirm; sideScrollY = 0; relayout();
            return;
        case confirm:  startRun(true); return;
        case running:  runner.cancel(); return;
        case after:    mode = finished; sideScrollY = 0; relayout(); return;
        case finished: backToList(selScope); return;
    }
}

void MainComponent::showCardMenu(int index) {
    const ItemDef it = itemAt(index);
    const Remote* r = remoteOf(it);
    const juce::String page = r != nullptr ? r->page : juce::String();
    enum { notes = 1, manual, files, license, soundlyCode };
    juce::PopupMenu m;
    m.addItem(notes, "What's new", page.isNotEmpty());
    m.addItem(manual, "Open manual", it.manual.isNotEmpty());
    if (it.isFiles()) m.addItem(files, "Show where the files went", readRecord(it.id).files.size() > 0);
    // (2026-12-21, request: the license and code help also from the card, for students who skipped it after the install)
    if (it.id == "reaper") m.addItem(license, licenseWanted() ? licenseLabel() + kEllipsis : "REAPER license (already entered)", reaperHere() && licenseWanted());
    if (it.id == "soundly") m.addItem(soundlyCode, "Activate Soundly" + kEllipsis, isInstalled(it));
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(),
                    [w = juce::WeakReference<MainComponent>(this), it, page](int choice) {
        if (w == nullptr) return;
        if (choice == notes) openUrl(page);
        if (choice == manual) openUrl(it.manual);
        if (choice == files) { const auto rec = readRecord(it.id); if (rec.files.size() > 0) juce::File(rec.files[0]).revealToUser(); }
        if (choice == license) w->showHelp(HelpLayer::license);
        if (choice == soundlyCode) w->showHelp(HelpLayer::soundly);
    });
}

void MainComponent::installSelf() {
    if (!self) return;
    const auto st = self->state();
    if (st == SelfUpdate::newerOut || st == SelfUpdate::failed || st == SelfUpdate::downloaded) self->install();
}

// the right-click menu on Assembler's own update note
void MainComponent::showUpdateMenu() {
    if (!self) return;
    enum { install = 1, reveal, downloadLater, downloadTo, notes };
    juce::PopupMenu m;
    if (self->state() == SelfUpdate::downloaded) {
        m.addItem(install, "Install now");
        m.addItem(reveal, onWindows() ? "Show in Explorer" : "Show in Finder");
        m.addSeparator();
    } else {
        m.addItem(install, "Download and install");
        m.addItem(downloadLater, "Download only (install later)");
        m.addSeparator();
        m.addItem(downloadTo, "Download to folder" + kEllipsis);
    }
    m.addItem(notes, "What's new (release page)");
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(),
                    [w = juce::WeakReference<MainComponent>(this)](int choice) {
        if (w == nullptr) return;
        const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
        const juce::File downloads = home.getChildFile("Downloads"), start = downloads.isDirectory() ? downloads : home;
        switch (choice) {
            case install:       w->self->install(); break;
            case reveal:        w->self->downloadedFile().revealToUser(); break;
            case downloadLater: w->self->downloadOnly(start); break;
            case downloadTo:
                w->chooser = std::make_unique<juce::FileChooser>("Download Assembler to", start, "");
                w->chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                        [w](const juce::FileChooser& fc) {
                    if (w != nullptr && fc.getResult().isDirectory()) w->self->downloadOnly(fc.getResult());
                });
                break;
            case notes:         openUrl(w->self->page()); break;
            default: break;
        }
    });
}

void MainComponent::openUrl(const juce::String& u) {
    if (httpsUrl(u)) juce::URL(u).launchInDefaultBrowser();
}

void MainComponent::showNotes() {
    const auto& message = snap.manifest.message;
    if (httpsUrl(message.notes)) openUrl(message.notes); else tell(message.title, message.notes);
}

void MainComponent::tell(const juce::String& title, const juce::String& message, juce::MessageBoxIconType icon) {
    juce::AlertWindow::showAsync(juce::MessageBoxOptions().withIconType(icon).withTitle(title).withMessage(message)
        .withButton("OK", 1).withAssociatedComponent(this), nullptr);
}

void MainComponent::openSoundly() {
    if (const auto app = soundlyApp(); app != juce::File()) { app.startAsProcess(); return; }
    // Why (2026-12-22, check of the whole app): when Soundly wasn't where Assembler looks, the button did nothing at all
    tell("Assembler can't find Soundly", onWindows() ? "Please open Soundly from the Start menu." : "Please open Soundly from your Applications folder.");
}

// ---- the cards over the window -------------------------------------------------------------------------------------------

bool MainComponent::reaperHere() const {
    const ItemDef* it = snap.item("reaper");
    return it != nullptr && isInstalled(*it);
}

void MainComponent::showOver(juce::Component& layer) {
    addAndMakeVisible(layer);
    layer.setBounds(getLocalBounds());
    layer.toFront(true);
}

void MainComponent::showHelp(HelpLayer::Kind kind) {
    closeOver(helpLayer);
    helpLayer = std::make_unique<HelpLayer>(kind, licenses, iconOf(kind == HelpLayer::license ? "reaper" : "soundly"));
    helpLayer->onClose = [this] { closeOver(helpLayer); };
    helpLayer->onChange = [this] { relayout(); };
    helpLayer->onOpenSoundly = [this] { if (testMode) testSoundlyAsked = true; else openSoundly(); };
    helpLayer->onChooseFile = [this] { if (testMode) testFileAsked = true; return testMode; };
    showOver(*helpLayer);
    helpLayer->focusTextBox();
}

// ---- ten times a second --------------------------------------------------------------------------------------------------

// Why only parts of the window are drawn (2026-12-23, Bernd's wish: make it faster): before, the whole window was drawn ten
// times a second during a run, in the steps after it and while Assembler updated itself, and once more for every piece of a
// download. Now only what moves is drawn again.
void MainComponent::timerCallback() {
    if (++blinkTicks >= 7) {
        blinkTicks = 0; blinkOn = !blinkOn;
        if (mode == finished && logBlinks > 0) {
            if (--logBlinks == 0) blinkOn = true;
            repaint(sideRect());
        }
        if (self && self->state() == SelfUpdate::newerOut) repaintFooter();
    }
    if (self && (self->state() == SelfUpdate::downloading || self->state() == SelfUpdate::installing)) { repaintBar(); repaintFooter(); }
    if (mode == running) { showRunStatus(); repaint(sideRect()); }
    if (mode == after && !foundKilohearts && watchesKilohearts()) {
        // the Kilohearts Installer puts its plug-ins in the plug-in folders by itself: Assembler looks for them
        if (++watchTicks >= 20) { watchTicks = 0; foundKilohearts = !kiloheartsFolders().isEmpty(); }
        repaint(sideRect());   // (the dot next to "Looking for your Kilohearts plug-ins")
    }
    // the license can also be entered in REAPER itself: every 2 seconds is soon enough (see Licenses::refresh)
    if (mode != running && ++licenseTicks >= 20) {
        licenseTicks = 0;
        if (licenses.refresh()) relayout();
    }
}

// what the run did since the last look: only the cards where something changed are drawn again
void MainComponent::showRunStatus() {
    if (!std::exchange(statusNews, false)) return;
    const auto before = std::exchange(runStatus, runner.status());
    for (auto& b : boxes) {
        const auto& id = itemAt(b.item).id;
        const auto was = before.find(id);
        const auto is = runStatus.find(id);
        if (is == runStatus.end()) continue;
        if (was == before.end() || was->second.phase != is->second.phase || !juce::exactlyEqual(was->second.progress, is->second.progress))
            repaint(b.r.getSmallestIntegerContainer().translated(0, HEADER - mainScrollY).getIntersection(mainRect()));
    }
}

// (a download reports its progress very often: the timer draws that, a new layout is only needed for a new state)
void MainComponent::selfUpdateChanged() {
    if (self->state() == selfState) return;
    selfState = self->state();
    relayout();
}

} // namespace ada

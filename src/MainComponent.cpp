// See MainComponent.h. Layout and colors follow the approved preview (ADA app preview, 2026-12-03), which follows Collector.
#include "MainComponent.h"
#include "Look.h"
#include "Util.h"
#include "Net.h"

namespace ada {

// ---- sizes (logical pixels) ----------------------------------------------------------------------------------------
static constexpr int W = 620, PAD = 20, HEADER = 74, SECTION = 32, ROW = 56, CHIPS = 36, EXTRA = 30,
                     ACTION = 64, FOOTER = 34, PROBLEM = 40, CHECK_COL = 70, UPDATE_BOX = 124;

static const juce::String kDash = juce::String(juce::CharPointer_UTF8("\xe2\x80\x93"));
static const juce::String kDot = juce::String(juce::CharPointer_UTF8(" \xc2\xb7 "));
static const juce::String kEllipsis = juce::String(juce::CharPointer_UTF8(" \xe2\x80\xa6"));
static constexpr const char* kSchool = "https://www.spengergasse.at/";

// the school's logo top right in the header (36 high), and the refresh arrow left of it
static juce::Rectangle<float> headerLogoBox() {
    const auto logo = Look::get().logo();
    const float h = 36.0f, w = logo.isValid() ? h * (float)logo.getWidth() / (float)logo.getHeight() : 0.0f;
    return { (float)(W - PAD) - w, (float)(HEADER - h) / 2.0f, w, h };
}
static juce::Rectangle<int> refreshBox() { return { (int)headerLogoBox().getX() - 24 - 28, 23, 28, 28 }; }

static juce::String verText(const juce::String& v) { return v.isEmpty() ? kDash : shownVersion(v); }
static juce::String formatLabel(const juce::String& f) { return f == "vst3" ? "VST3" : f == "au" ? "AU" : f == "clap" ? "CLAP" : f.toUpperCase(); }
static juce::String formatHint(const juce::String& f) {
    if (f == "vst3") return "VST3: for REAPER, Nuendo, Cubase and most other DAWs.";
    if (f == "au") return "Audio Unit: for Logic Pro, GarageBand and other hosts that use Audio Units.";
    return "CLAP: for REAPER, Bitwig Studio and other DAWs that support CLAP.";
}
static float textW(const juce::Font& f, const juce::String& s) { return juce::GlyphArrangement::getStringWidth(f, s); }

// ---- a small detector thread: what is installed ----------------------------------------------------------------------
namespace {
struct Detector final : juce::Thread {
    using Done = std::function<void(std::map<juce::String, InstalledInfo>)>;
    Detector(Catalog::Snapshot s, Done done) : juce::Thread("ADA detect"), snap(std::move(s)), cb(std::move(done)) { startThread(juce::Thread::Priority::normal); }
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
} // namespace

// ---- setup -----------------------------------------------------------------------------------------------------------

MainComponent::MainComponent(bool off) : offline(off) {
    setOpaque(true);
    const juce::String f = settings().getValue("formats", "vst3,au,clap");
    for (auto& x : juce::StringArray::fromTokens(f, ",", "")) if (x.isNotEmpty()) formats.insert(x);
    extrasOn["backup"] = settings().getBoolValue("extra.backup", true);
    extrasOn["keepkeys"] = settings().getBoolValue("extra.keepkeys", true);
    if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        maxH = juce::jmax(480, (int)(d->userBounds.getHeight() * 0.9) - 40);
    if (!offline) {
        catalog = std::make_unique<Catalog>();
        catalog->onChange = [this] { catalogChanged(); };
        snap = catalog->snapshot();
        self = std::make_unique<SelfUpdate>();
        self->onChange = [this] { relayout(); };
        self->onQuitForUpdate = [this] { if (onQuitForUpdate) onQuitForUpdate(); };
        detect();
    }
    runner.onChange = [this] { runStatus = runner.status(); runLine = runner.current(); repaint(); };
    runner.onFinished = [this] {
        if (mode != running) return;
        mode = finished;
        runStatus = runner.status();
        int ok = 0, bad = 0;
        bool reaper = false;
        for (auto& [id, s] : runStatus) {
            if (s.phase == ItemStatus::done) ok++; else if (s.phase == ItemStatus::failed) bad++;
            if (const ItemDef* it = snap.item(id)) reaper = reaper || it->isFiles() || it->kind == "extension";
        }
        doneLine = bad == 0 ? (ok > 0 ? (reaper ? "All done. Restart REAPER, then rescan your plug-ins." : "All done. Rescan your plug-ins in your DAW.")
                                      : "Nothing was changed.")
                            : juce::String(bad) + (bad == 1 ? " step didn't work. " : " steps didn't work. ") + "Details: " + logPlace();
        detect();
        juce::WeakReference<MainComponent> weak(this);
        juce::Timer::callAfterDelay(6000, [weak] { if (weak != nullptr && !weak->runner.isRunning()) weak->detect(); });
        relayout();
    };
    juce::Desktop::getInstance().addDarkModeSettingListener(this);
    relayout();
    startTimer(100);
}

MainComponent::~MainComponent() {
    juce::Desktop::getInstance().removeDarkModeSettingListener(this);
    stopTimer();
    detector.reset();
}

void MainComponent::setTestState(const Catalog::Snapshot& s, const std::map<juce::String, InstalledInfo>& inst, int m,
                                 const std::map<juce::String, ItemStatus>& run, const juce::String& line, int maxHeight) {
    testMode = true;
#if JUCE_LINUX
    if (std::getenv("ADA_TEST_UPDATE") != nullptr && !self) self = std::make_unique<SelfUpdate>();
#endif
    snap = s; installed = inst; detecting = false;
    mode = (Mode)m; runStatus = run; runLine = line;
    if (maxHeight > 0) maxH = maxHeight;
    if (mode == finished) doneLine = "1 step didn't work. Details: " + logPlace();
    recomputeDefaults();
    relayout();
}

void MainComponent::catalogChanged() {
    const bool listChanged = snap.manifest.revision != catalog->snapshot().manifest.revision || snap.manifest.items.size() != catalog->snapshot().manifest.items.size();
    snap = catalog->snapshot();
    if (listChanged) detect();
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

// a row is ticked by itself when the item is missing or has an update - unless Bernd said so, or the user changed it
void MainComponent::recomputeDefaults() {
    for (auto i : shownItems()) {
        const auto& it = snap.manifest.items[(size_t)i];
        if (touched.count(it.id)) continue;
        const auto s = rowState(it);
        ticked[it.id] = s.selectable && s.needed && it.preselect;
    }
}

// ---- what is shown ---------------------------------------------------------------------------------------------------

std::vector<int> MainComponent::shownItems() const {
    std::vector<int> r;
    for (auto& s : sections()) for (auto i : s.items) r.push_back(i);
    return r;
}

std::vector<MainComponent::Section> MainComponent::sections() const {
    std::vector<Section> out;
    for (int i = 0; i < (int)snap.manifest.items.size(); i++) {
        const auto& it = snap.manifest.items[(size_t)i];
        if (!it.visible || !it.here) continue;
        Section* s = nullptr;
        for (auto& x : out) if (x.title == it.group) s = &x;
        if (s == nullptr) { out.push_back({ it.group, {} }); s = &out.back(); }
        s->items.push_back(i);
    }
    return out;
}

const Remote* MainComponent::remoteOf(const ItemDef& it) const {
    const auto f = snap.remote.find(it.id);
    return f == snap.remote.end() ? nullptr : &f->second;
}

juce::StringArray MainComponent::formatsHere() const {
#if JUCE_WINDOWS
    return { "vst3", "clap" };
#else
    return { "vst3", "au", "clap" };
#endif
}

bool MainComponent::anyFiles() const {
    for (auto i : shownItems()) {
        const auto& it = snap.manifest.items[(size_t)i];
        if (it.isFiles() || it.installType == "dylib" || it.installType == "dll") return true;
    }
    return false;
}

bool MainComponent::anyChips() const {
    for (auto i : shownItems()) if (snap.manifest.items[(size_t)i].isPlugin() && snap.knownFor(snap.manifest.items[(size_t)i]) != nullptr) return true;
    return false;
}

int MainComponent::pickedCount() const {
    int n = 0;
    for (auto i : shownItems()) {
        const auto& it = snap.manifest.items[(size_t)i];
        if (ticked.count(it.id) && ticked.at(it.id) && rowState(it).selectable) n++;
    }
    return n;
}

juce::int64 MainComponent::pickedBytes() const {
    juce::int64 b = 0;
    for (auto i : shownItems()) {
        const auto& it = snap.manifest.items[(size_t)i];
        if (ticked.count(it.id) && ticked.at(it.id) && rowState(it).selectable)
            if (auto* r = remoteOf(it)) b += r->size;
    }
    return b;
}

MainComponent::BannerKind MainComponent::banner() const {
    if (mode == running) return noBanner;
    if (snap.manifest.message.show && !messageLater) return bernd;
    if (self && !selfLater) {
        const auto st = self->state();
        if (st == SelfUpdate::newerOut || st == SelfUpdate::downloading || st == SelfUpdate::installing || st == SelfUpdate::failed) return selfUpdate;
    }
    return noBanner;
}

// ---- layout ----------------------------------------------------------------------------------------------------------

void MainComponent::layout() {
    hits.clear();
    hits.push_back({ { PAD, 16, 42, 42 }, qicon, 0, false });
    hits.push_back({ refreshBox(), refresh, 0, false });
    // the part that scrolls (y from its top)
    int y = 0;
    if (banner() != noBanner) {
        const int by = y + 16 + 58;
        hits.push_back({ { W - PAD - 16 - 132, by, 132, 36 }, bannerUpdate, 0, true });
        hits.push_back({ { W - PAD - 16 - 132 - 10 - 86, by, 86, 36 }, bannerLater, 0, true });
        if (banner() == selfUpdate || snap.manifest.message.notes.isNotEmpty())
            hits.push_back({ { PAD + 16 + 56, by + 8, 90, 22 }, bannerNotes, 0, true });
        y += UPDATE_BOX;
    }
    for (auto& s : sections()) {
        y += SECTION;
        for (auto i : s.items) { hits.push_back({ { 0, y, W, ROW }, row, i, true }); y += ROW; }
    }
    if (snap.problem.isNotEmpty() && mode == picking) y += PROBLEM;
    if (mode == picking) {
        if (anyChips()) {
            y += SECTION;
            int x = PAD;
            const auto fh = formatsHere();
            for (int i = 0; i < fh.size(); i++) {
                const int w = (int)textW(Look::get().sans(12.5f, 700), formatLabel(fh[i])) + 26;
                hits.push_back({ { x, y + 4, w, 26 }, chip, i, true });
                x += w + 8;
            }
            y += CHIPS;
        }
        if (anyFiles()) {
            y += SECTION;
            for (int i = 0; i < 2; i++) { hits.push_back({ { PAD - 6, y, W - 2 * PAD + 12, EXTRA }, extra, i, true }); y += EXTRA; }
        }
        y += 8;
    } else y += 44;   // the note under the rows while installing
    contentH = y;

    const int fixed = HEADER + ACTION + FOOTER;
    viewH = (maxH > 0 && contentH + fixed > maxH) ? maxH - fixed : contentH;
    scrollY = juce::jlimit(0, juce::jmax(0, contentH - viewH), scrollY);
    const int ay = HEADER + viewH;
    hits.push_back({ { W - PAD - 170, ay + 14, 170, 36 }, button, 0, false });
    hits.push_back({ { W - PAD - 150, ay + ACTION + 6, 150, 22 }, site, 0, false });
    hits.push_back({ { W - PAD - 150 - 150, ay + ACTION + 6, 146, 22 }, updateNote, 0, false });
}

void MainComponent::relayout() {
    layout();
    const int h = HEADER + viewH + ACTION + FOOTER;
    if (getHeight() != h || getWidth() != W) setSize(W, h);
    repaint();
}

juce::Rectangle<int> MainComponent::onScreen(const Hit& h) const { return h.scrolls ? h.r.translated(0, HEADER - scrollY) : h.r; }

const MainComponent::Hit* MainComponent::hitAt(juce::Point<int> p) const {
    const bool inView = p.y >= HEADER && p.y < HEADER + viewH;
    for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
        if (it->scrolls && !inView) continue;
        if (onScreen(*it).contains(p)) return &*it;
    }
    return nullptr;
}

// ---- what a row says ---------------------------------------------------------------------------------------------------

MainComponent::RowState MainComponent::rowState(const ItemDef& it) const {
    const auto& p = Look::get().pal();
    RowState s;
    s.statusColour = p.sub;
    s.hereColour = p.sub;
    const Remote* r = remoteOf(it);
    const bool watched = it.source == "url" && it.detect != "manual";
    if (it.isFiles()) s.top = "r" + juce::String(it.rev);
    else if (r != nullptr && r->state == 1 && r->version.isNotEmpty()) s.top = verText(r->version);
    else if (it.source == "url" && it.detect == "manual" && it.version.isNotEmpty()) s.top = verText(it.version);
    else s.top = watched ? juce::String() : kDash;

    const auto iit = installed.find(it.id);
    const InstalledInfo* in = iit == installed.end() ? nullptr : &iit->second;
    if (detecting || in == nullptr) s.here = "Looking for it on this computer" + kEllipsis;
    else if (!in->present) s.here = "Not on this computer";
    else {
        juce::StringArray f;
        for (auto& x : in->formats) f.add(formatLabel(x));
        s.here = "Installed" + (in->version.isNotEmpty() ? " " + shownVersion(in->version) : juce::String())
               + (f.isEmpty() ? juce::String() : kDot + f.joinIntoString(", "));
        s.hereColour = p.ink.withAlpha(0.75f);
    }

    if (mode != picking && runStatus.count(it.id)) {
        const auto& rs = runStatus.at(it.id);
        switch (rs.phase) {
            case ItemStatus::waiting:     s.status = rs.progress >= 1.0 ? "Downloaded, waiting" : "Waiting"; break;
            case ItemStatus::downloading: s.status = rs.progress >= 0 ? "Downloading" + kEllipsis + " " + juce::String(juce::roundToInt(rs.progress * 100)) + "%" : "Downloading" + kEllipsis; break;
            case ItemStatus::installing:  s.status = (it.isFiles() ? "Copying" : "Installing") + kEllipsis; s.statusColour = p.accent; break;
            case ItemStatus::done:        s.status = rs.note.isNotEmpty() ? rs.note : juce::String("Done"); s.statusColour = p.green; s.check = true; break;
            case ItemStatus::failed:      s.status = rs.note.isNotEmpty() ? rs.note : juce::String("Didn't work"); s.statusColour = p.redText; break;
            case ItemStatus::cancelled:   s.status = rs.note.isNotEmpty() ? rs.note : juce::String("Cancelled"); break;
        }
        return s;
    }
    if (mode != picking) { s.status = "Not part of this run"; return s; }

    // can it be installed at all?
    bool available = false;
    if (it.isFiles()) available = r == nullptr || r->state != 2;
    else if (it.source == "url") available = it.link.isNotEmpty() && !(r != nullptr && r->state == 2 && r->error.contains("web page"));
    else available = r != nullptr && r->state == 1 && r->asset.isNotEmpty();
    if (!available) {
        if (r == nullptr || r->state == 0) s.status = "Checking" + kEllipsis;
        else if (r->error.contains("web page")) { s.status = "The link opens a web page, not a file"; s.statusColour = p.redText; }
        else if (r->error == "no release") s.status = "No release yet";
        else if (r->error == "no installer for this system") s.status = "No installer for this system";
        else s.status = "No answer from GitHub";
        return s;
    }
    s.selectable = true;
    if (detecting || in == nullptr) { s.status = "Checking" + kEllipsis; return s; }
    if (!in->present) { s.status = "Not installed"; s.statusColour = p.accent; s.needed = true; return s; }

    bool update = false;
    if (it.isFiles()) {
        if (in->record.rev < it.rev) { update = true; s.from = "r" + juce::String(in->record.rev); s.to = "r" + juce::String(it.rev); }
        else if (r != nullptr && r->state == 1 && r->stamp.isNotEmpty() && in->record.stamp.isNotEmpty() && r->stamp != in->record.stamp) {
            s.dot = true; s.statusColour = p.redText; s.needed = true;
            s.status = "New files from Bernd";
            return s;
        }
    } else if (watched) {
        if (r != nullptr && r->state == 1 && r->stamp.isNotEmpty() && in->record.stamp.isNotEmpty() && r->stamp != in->record.stamp) {
            s.dot = true; s.statusColour = p.redText; s.needed = true;
            s.status = "New download at the link";
            return s;
        }
        if (!in->record.exists || r == nullptr || r->state != 1) { s.status = "Installed"; return s; }
    } else if (r != nullptr && r->state == 1 && r->version.isNotEmpty() && in->version.isNotEmpty() && newer(r->version, in->version)) {
        update = true; s.from = verText(in->version); s.to = verText(r->version);
    } else if (it.source == "url" && it.version.isNotEmpty() && in->version.isNotEmpty() && newer(it.version, in->version)) {
        update = true; s.from = verText(in->version); s.to = verText(it.version);
    } else if (in->version.isEmpty()) { s.status = "Installed"; return s; }

    if (update) {
        s.dot = true; s.arrow = true; s.statusColour = p.redText; s.needed = true;
        s.status = "Update";
        return s;
    }
    s.status = "Up to date"; s.statusColour = p.green; s.check = true;
    return s;
}

// ---- painting ----------------------------------------------------------------------------------------------------------

void MainComponent::paintCheckbox(juce::Graphics& g, juce::Rectangle<float> r, bool on, bool enabled) {
    const auto& p = Look::get().pal();
    const float a = enabled ? 1.0f : 0.35f;
    if (on) {
        g.setColour(p.accent.withMultipliedAlpha(a));
        g.fillRoundedRectangle(r, 4.5f);
        drawCheck(g, r.reduced(3.5f), juce::Colours::white.withMultipliedAlpha(a), 2.0f);
    } else {
        g.setColour(p.sub.withMultipliedAlpha(a));
        g.drawRoundedRectangle(r.reduced(0.75f), 4.5f, 1.5f);
    }
}

// a plain icon for items without their own: a box (like the admin page's)
static void drawBoxGlyph(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c) {
    const auto b = r.withSizeKeepingCentre(16, 16);
    const float x = b.getX(), y = b.getY();
    juce::Path p;
    p.startNewSubPath(x + 8, y + 0.8f); p.lineTo(x + 14.5f, y + 4); p.lineTo(x + 14.5f, y + 12); p.lineTo(x + 8, y + 15.2f);
    p.lineTo(x + 1.5f, y + 12); p.lineTo(x + 1.5f, y + 4); p.closeSubPath();
    p.startNewSubPath(x + 1.8f, y + 4.2f); p.lineTo(x + 8, y + 7.4f); p.lineTo(x + 14.2f, y + 4.2f);
    p.startNewSubPath(x + 8, y + 7.4f); p.lineTo(x + 8, y + 15);
    g.setColour(c);
    g.strokePath(p, juce::PathStrokeType(1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void MainComponent::paintRow(juce::Graphics& g, int index, juce::Rectangle<int> r) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const auto& it = snap.manifest.items[(size_t)index];
    const auto s = rowState(it);
    if (hoverKind == row && hoverIndex == index && mode == picking && s.selectable) {
        g.setColour(p.accent.withAlpha(L.isDark() ? 0.08f : 0.05f));
        g.fillRect(r);
    }
    g.setColour(p.line);
    g.fillRect(r.getX(), r.getBottom() - 1, r.getWidth(), 1);

    // icon
    const auto iconR = juce::Rectangle<float>((float)PAD, (float)r.getY() + 11.0f, 34.0f, 34.0f);
    const auto icon = snap.icons.count(it.id) ? snap.icons.at(it.id) : juce::Image();
    if (icon.isValid()) g.drawImage(icon, iconR, juce::RectanglePlacement::centred);
    else {
        g.setColour(p.line.withAlpha(L.isDark() ? 1.0f : 0.7f));
        g.fillRoundedRectangle(iconR, 8.0f);
        drawBoxGlyph(g, iconR, p.sub);
    }

    // line 1: name and what it is; line 2: what is on this computer
    const int textX = PAD + 34 + 12;
    const int right = W - PAD - CHECK_COL - 12;
    const int nameW = right - 125 - textX;
    const auto nameFont = L.sans(15.0f, 700);
    const float nw = juce::jmin((float)nameW, textW(nameFont, it.name) + 2);
    g.setColour(p.ink);
    g.setFont(nameFont);
    g.drawText(it.name, juce::Rectangle<float>((float)textX, (float)r.getY() + 9, nw, 20), juce::Justification::centredLeft, true);
    g.setColour(p.sub);
    g.setFont(L.sans(12.5f));
    g.drawText(it.what, juce::Rectangle<float>((float)textX + nw + 8, (float)r.getY() + 10, (float)nameW - nw - 8, 20), juce::Justification::centredLeft, true);
    g.setColour(s.hereColour);
    g.setFont(L.sans(12.5f));
    g.drawText(s.here, textX, r.getY() + 29, nameW + 40, 17, juce::Justification::centredLeft, true);

    // newest version (top) and status (below), right-aligned
    if (s.top.isNotEmpty()) {
        const auto mf = L.mono(13.0f);
        const float vw = textW(mf, s.top);
        g.setColour(p.ink);
        g.setFont(mf);
        g.drawText(s.top, juce::Rectangle<float>((float)right - vw - 2, (float)r.getY() + 10, vw + 2, 18), juce::Justification::centredRight, false);
        if (mode == picking && s.top.length() > 1) {
            g.setColour(p.sub);
            g.setFont(L.sans(11.5f));
            g.drawText("newest", juce::Rectangle<float>((float)right - vw - 2 - 60, (float)r.getY() + 10, 54, 18), juce::Justification::centredRight, false);
        }
    } else if (mode == picking) {
        g.setColour(p.sub);
        g.setFont(L.sans(11.5f));
        g.drawText("from the vendor", juce::Rectangle<float>((float)right - 120, (float)r.getY() + 10, 120, 18), juce::Justification::centredRight, false);
    }
    const auto font = L.sans(12.0f, 600);
    g.setFont(font);
    const int sy = r.getY() + 29;
    if (s.arrow) {
        const juce::String a = s.status + " " + s.from, b = s.to;
        const float wa = textW(font, a), wb = textW(font, b);
        float x = (float)right - wb;
        g.setColour(s.statusColour);
        g.drawText(b, juce::Rectangle<float>(x, (float)sy, wb + 2, 17), juce::Justification::centredLeft, false);
        x -= 18;
        drawArrowRight(g, { x + 3, (float)sy + 3, 12, 11 }, s.statusColour);
        x -= wa + 2;
        g.drawText(a, juce::Rectangle<float>(x, (float)sy, wa + 2, 17), juce::Justification::centredLeft, false);
        if (s.dot) { g.setColour(p.red); g.fillEllipse(x - 12, (float)sy + 5.5f, 7, 7); }
    } else {
        const float ws = textW(font, s.status);
        const float maxW = (float)(right - textX - 150);
        const float w = juce::jmin(ws + 2, maxW);
        g.setColour(s.statusColour);
        g.drawText(s.status, juce::Rectangle<float>((float)right - w, (float)sy, w, 17), juce::Justification::centredRight, true);
        if (s.check) drawCheck(g, { (float)right - w - 16, (float)sy + 3, 12, 11 }, s.statusColour, 1.6f);
        if (s.dot) { g.setColour(p.red); g.fillEllipse((float)right - w - 12, (float)sy + 5.5f, 7, 7); }
    }

    // the right column: checkbox while picking, progress bar while running
    const auto col = juce::Rectangle<float>((float)(W - PAD - CHECK_COL), (float)r.getY(), (float)CHECK_COL, (float)ROW);
    if (mode == picking) {
        const bool on = ticked.count(it.id) && ticked.at(it.id);
        paintCheckbox(g, { col.getRight() - 19, col.getCentreY() - 9.5f, 19, 19 }, on && s.selectable, s.selectable);
    } else if (runStatus.count(it.id)) {
        const auto& rs = runStatus.at(it.id);
        double v = rs.phase == ItemStatus::downloading ? juce::jmax(0.0, rs.progress)
                 : (rs.phase == ItemStatus::done || rs.phase == ItemStatus::installing || rs.progress >= 1.0) ? 1.0 : 0.0;
        if (rs.phase == ItemStatus::failed || rs.phase == ItemStatus::cancelled) v = 0.0;
        const auto bar = juce::Rectangle<float>(col.getX(), col.getCentreY() - 3, col.getWidth(), 6);
        g.setColour(p.barBg);
        g.fillRoundedRectangle(bar, 3);
        g.setColour(rs.phase == ItemStatus::done ? p.green : p.accent);
        if (v > 0) g.fillRoundedRectangle(bar.withWidth((float)(bar.getWidth() * v)), 3);
        if (rs.phase == ItemStatus::installing) {
            const float ph = (float)((juce::Time::getMillisecondCounter() % 1200) / 1200.0);
            g.setColour(juce::Colours::white.withAlpha(0.45f));
            g.fillRoundedRectangle(bar.withWidth(16).withX(bar.getX() + (bar.getWidth() - 16) * ph), 3);
        }
    }
}

void MainComponent::paintOverview(juce::Graphics& g, int y) {
    // how many are installed, how many are up to date, how many have an update
    const auto& L = Look::get();
    const auto& p = L.pal();
    int inst = 0, upd = 0, ok = 0;
    for (auto i : shownItems()) {
        const auto& it = snap.manifest.items[(size_t)i];
        const auto iit = installed.find(it.id);
        if (iit == installed.end() || !iit->second.present) continue;
        inst++;
        const auto s = rowState(it);
        if (s.needed) upd++; else if (s.check) ok++;
    }
    const auto f = L.sans(11.5f, 700);
    const juce::String a = juce::String(inst) + " installed", b = juce::String(ok) + " up to date",
                       c = upd == 1 ? juce::String("1 update") : juce::String(upd) + " updates";
    const juce::String sep = juce::String(juce::CharPointer_UTF8("   \xc2\xb7   "));
    const float wc = textW(f, c), ws = textW(f, sep), wb = textW(f, b), wa = textW(f, a);
    float x = (float)(W - PAD) - wc;
    const float ty = (float)y + 12;
    g.setFont(f);
    g.setColour(upd > 0 ? p.redText : p.sub);
    g.drawText(c, juce::Rectangle<float>(x, ty, wc + 2, 16), juce::Justification::centredLeft, false);
    if (upd > 0) { g.setColour(p.red); g.fillEllipse(x - 11, ty + 4.5f, 7, 7); x -= 12; }
    x -= ws; g.setColour(p.sub); g.drawText(sep, juce::Rectangle<float>(x, ty, ws + 2, 16), juce::Justification::centredLeft, false);
    x -= wb; g.setColour(ok > 0 ? p.green : p.sub); g.drawText(b, juce::Rectangle<float>(x, ty, wb + 2, 16), juce::Justification::centredLeft, false);
    x -= ws; g.setColour(p.sub); g.drawText(sep, juce::Rectangle<float>(x, ty, ws + 2, 16), juce::Justification::centredLeft, false);
    x -= wa; g.setColour(p.ink); g.drawText(a, juce::Rectangle<float>(x, ty, wa + 2, 16), juce::Justification::centredLeft, false);
}

void MainComponent::paintHeader(juce::Graphics& g) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    if (auto* d = L.adaIcon()) d->drawWithin(g, { (float)PAD, 16, 42, 42 }, juce::RectanglePlacement::centred, 1.0f);
    g.setColour(p.ink);
    g.setFont(L.sans(21.0f, 700));
    g.drawText("ADA", PAD + 56, 15, 300, 26, juce::Justification::centredLeft, false);
    g.setColour(p.sub);
    g.setFont(L.sans(12.5f));
    g.drawText("Audiotools Deployment Assistant", PAD + 56, 40, 330, 18, juce::Justification::centredLeft, false);
    const auto logo = L.logo();
    if (logo.isValid()) g.drawImage(logo, headerLogoBox(), juce::RectanglePlacement::centred);
    const bool canRefresh = mode != running && !offline;
    drawRefresh(g, refreshBox().toFloat(), (hoverKind == refresh && canRefresh ? p.ink : p.sub).withMultipliedAlpha(canRefresh ? 1.0f : 0.4f));
    g.setColour(p.line);
    g.fillRect(0, HEADER - 1, W, 1);
}

void MainComponent::paintContent(juce::Graphics& g) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    int y = 0;
    if (banner() != noBanner) { paintBanner(g, { PAD, y + 16, W - 2 * PAD, UPDATE_BOX - 16 }); y += UPDATE_BOX; }

    bool first = true;
    for (auto& s : sections()) {
        g.setColour(p.sub);
        g.setFont(L.sans(11.5f, 700));
        g.drawText(s.title, PAD, y + 12, 260, 16, juce::Justification::centredLeft, true);
        if (first && mode == picking && !detecting) paintOverview(g, y);
        first = false;
        y += SECTION;
        for (auto i : s.items) { paintRow(g, i, { 0, y, W, ROW }); y += ROW; }
    }
    if (snap.problem.isNotEmpty() && mode == picking) {
        g.setColour(p.redText);
        g.setFont(L.sans(12.5f, 600));
        g.drawFittedText(snap.problem, PAD, y + 4, W - 2 * PAD, PROBLEM - 8, juce::Justification::centredLeft, 2);
        y += PROBLEM;
    }

    if (mode == picking) {
        if (anyChips()) {
            g.setColour(p.sub);
            g.setFont(L.sans(11.5f, 700));
            g.drawText("Plug-in formats", PAD, y + 12, 200, 16, juce::Justification::centredLeft, false);
            y += SECTION;
            const auto fh = formatsHere();
            int lastX = PAD;
            for (auto& h : hits) {
                if (h.kind != chip) continue;
                const juce::String f = fh[h.index];
                const bool on = formats.count(f) > 0;
                const auto r = h.r.toFloat();
                g.setColour(on ? p.accent : p.line);
                g.drawRoundedRectangle(r.reduced(0.6f), 7.0f, 1.2f);
                if (on) { g.setColour(p.accent.withAlpha(L.isDark() ? 0.14f : 0.07f)); g.fillRoundedRectangle(r.reduced(1.0f), 6.5f); }
                g.setColour(on ? p.accent : p.sub);
                g.setFont(L.sans(12.5f, 700));
                g.drawText(formatLabel(f), h.r, juce::Justification::centred, false);
                lastX = h.r.getRight();
            }
            juce::StringArray plugins;
            for (auto i : shownItems()) {
                const auto& it = snap.manifest.items[(size_t)i];
                if (it.isPlugin() && snap.knownFor(it) != nullptr) plugins.add(it.name);
            }
            g.setColour(p.sub);
            g.setFont(L.sans(12.0f));
            g.drawText("for " + plugins.joinIntoString(", "), lastX + 12, y + 4, W - PAD - lastX - 12, 26, juce::Justification::centredLeft, true);
            y += CHIPS;
        }
        if (anyFiles()) {
            g.setColour(p.sub);
            g.setFont(L.sans(11.5f, 700));
            g.drawText("Extras", PAD, y + 12, 200, 16, juce::Justification::centredLeft, false);
            y += SECTION;
            const char* titles[] = { "Back up my REAPER settings first", "Keep my own shortcuts when updating" };
            const char* ids[] = { "backup", "keepkeys" };
            for (int i = 0; i < 2; i++) {
                const bool on = extrasOn.count(ids[i]) && extrasOn.at(ids[i]);
                paintCheckbox(g, { (float)PAD, (float)y + 6.0f, 18, 18 }, on, true);
                g.setColour(p.ink);
                g.setFont(L.sans(13.5f));
                g.drawText(titles[i], PAD + 30, y, W - 2 * PAD - 30 - 110, EXTRA, juce::Justification::centredLeft, true);
                y += EXTRA;
            }
        }
    } else {
        g.setColour(p.sub);
        g.setFont(L.sans(13.0f));
        g.drawText(mode == running ? "Quit your DAW first. ADA installs one item after the other." : doneLine,
                   PAD, y + 6, W - 2 * PAD, 30, juce::Justification::centredLeft, true);
    }
}

void MainComponent::paintActionBar(juce::Graphics& g, int y) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    g.setColour(p.line);
    g.fillRect(0, y, W, 1);
    juce::String left;
    if (hoverKind != none && hoverKind != button)
        for (auto& h : hits) if (h.kind == hoverKind && h.index == hoverIndex) left = hintFor(h);
    if (left.isEmpty()) {
        if (mode == running) left = runLine;
        else if (mode == finished) left = {};
        else if (pickedCount() > 0) {
            const double mb = (double)pickedBytes() / (1024.0 * 1024.0);
            left = mb >= 1.0 ? "Download about " + juce::String(juce::roundToInt(mb)) + " MB" + kDot + "needs internet"
                             : juce::String("Needs internet");
        } else if (!detecting && !snap.loading) left = "Everything is up to date.";
    }
    g.setColour(p.sub);
    g.setFont(L.sans(12.0f));
    g.drawFittedText(left, PAD, y + 8, W - 2 * PAD - 186, ACTION - 16, juce::Justification::centredLeft, 3, 1.0f);
    for (auto& h : hits) {
        if (h.kind != button) continue;
        juce::String label;
        bool primary = true, enabled = true;
        if (mode == running) { label = "Cancel"; primary = false; }
        else if (mode == finished) label = "Done";
        else {
            const int n = pickedCount();
            label = n == 1 ? "Install 1 item" : n > 1 ? "Install " + juce::String(n) + " items" : "Nothing to install";
            enabled = n > 0;
        }
        const auto r = h.r.toFloat();
        if (primary) {
            g.setColour(p.accent.withMultipliedAlpha(enabled ? (hoverKind == button ? 0.88f : 1.0f) : 0.35f));
            g.fillRoundedRectangle(r, 8.0f);
            g.setColour(juce::Colours::white.withMultipliedAlpha(enabled ? 1.0f : 0.8f));
        } else {
            g.setColour(p.line);
            g.drawRoundedRectangle(r.reduced(0.6f), 8.0f, 1.2f);
            g.setColour(p.ink);
        }
        g.setFont(L.sans(14.0f, 700));
        g.drawText(label, h.r, juce::Justification::centred, false);
    }
}

void MainComponent::paintFooter(juce::Graphics& g, juce::Rectangle<int> r) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    g.setColour(p.line);
    g.fillRect(r.getX(), r.getY(), r.getWidth(), 1);
    g.setFont(L.sans(11.5f));
    g.setColour(p.sub);
    g.drawText("V " ADA_VERSION_SHOWN " - developed with AI assistance", PAD, r.getY() + 1, 300, r.getHeight() - 1, juce::Justification::centredLeft, false);
    // the school at the right edge (its logo sits in the header, top right)
    const juce::String school = "HTL Spengergasse";
    g.setColour(hoverKind == site ? p.ink : p.sub);
    const float sw = textW(L.sans(11.5f), school);
    const float sx = (float)(W - PAD) - sw;
    g.drawText(school, juce::Rectangle<float>(sx, (float)r.getY() + 1, sw + 2, (float)r.getHeight() - 1), juce::Justification::centredLeft, false);
    for (auto& h : hits) if (h.kind == site) h.r = juce::Rectangle<int>((int)sx, r.getY() + 6, (int)(W - PAD - sx), 22);

    // ADA's own update note, exactly like in the tools: light red dot, blinking, left of the school's name
    juce::String txt;
    SelfUpdate::State st = SelfUpdate::upToDate;
    if (self) {
        st = self->state();
        const juce::String v = shownVersion(self->tag());
        switch (st) {
            case SelfUpdate::newerOut:    txt = "ADA " + v + " is out"; break;
            case SelfUpdate::downloading: txt = "Downloading " + v + kEllipsis + " " + juce::String(juce::roundToInt(juce::jmax(0.0, self->progress()) * 100)) + "%"; break;
            case SelfUpdate::installing:  txt = "Installing " + v + kEllipsis; break;
            case SelfUpdate::failed:      txt = "Update failed"; break;
            default: break;
        }
    }
    for (auto& h : hits) if (h.kind == updateNote) h.r = {};
    if (txt.isNotEmpty()) {
        const float tw = textW(L.sans(11.5f), txt);
        const float tx = sx - 22 - tw;
        g.setColour(p.redText);
        g.drawText(txt, juce::Rectangle<float>(tx, (float)r.getY() + 1, tw + 2, (float)r.getHeight() - 1), juce::Justification::centredLeft, false);
        const juce::Rectangle<float> dot(tx - 12, (float)r.getCentreY() - 3.5f, 7, 7);
        if (st == SelfUpdate::downloading || st == SelfUpdate::installing) { g.setColour(p.red); g.drawEllipse(dot.expanded(0.5f), 1.4f); }
        else if (blinkOn || st == SelfUpdate::failed) { g.setColour(p.red); g.fillEllipse(dot); }
        for (auto& h : hits) if (h.kind == updateNote) h.r = juce::Rectangle<int>((int)dot.getX() - 4, r.getY() + 6, (int)(tw + 20), 22);
    }
}

void MainComponent::paint(juce::Graphics& g) {
    const auto& p = Look::get().pal();
    g.fillAll(p.bg);
    paintHeader(g);
    {
        juce::Graphics::ScopedSaveState ss(g);
        g.reduceClipRegion(0, HEADER, W, viewH);
        g.setOrigin(0, HEADER - scrollY);
        paintContent(g);
    }
    if (contentH > viewH && viewH > 0) {
        // a thin scroll bar at the right edge
        const float frac = (float)viewH / (float)contentH;
        const float h = juce::jmax(30.0f, viewH * frac);
        const float y = HEADER + (viewH - h) * ((float)scrollY / (float)juce::jmax(1, contentH - viewH));
        g.setColour(p.sub.withAlpha(0.35f));
        g.fillRoundedRectangle((float)W - 7, y + 3, 4, h - 6, 2);
        // a line under the header and a soft edge show that there's more
        g.setColour(p.line);
        if (scrollY > 0) g.fillRect(0, HEADER, W, 1);
    }
    paintActionBar(g, HEADER + viewH);
    paintFooter(g, { 0, HEADER + viewH + ACTION, W, FOOTER });
}

// ---- hints (the line left of the button shows what the mouse points at - no pop-ups) ---------------------------------

juce::String MainComponent::hintFor(const Hit& h) const {
    switch (h.kind) {
        case qicon:   return "Click to switch the look: System, Dark or Light (now: " + Look::get().modeName() + ").";
        case refresh: return "Look again for the newest versions.";
        case row: {
            if (h.index < 0 || h.index >= (int)snap.manifest.items.size() || mode != picking) return {};
            const auto& it = snap.manifest.items[(size_t)h.index];
            juce::String more;
            if (it.isFiles()) more = " ADA copies Bernd's files into REAPER's folders.";
            else if (it.source == "url") more = " ADA downloads it from the vendor's website.";
            return "Click to pick or unpick " + it.name + "." + more + " Right-click: more.";
        }
        case chip: return formatHint(formatsHere()[h.index]) + " Applies to the dmajorsound plug-ins.";
        case extra:
            return h.index == 0 ? "Before Bernd's files go in, ADA saves your REAPER settings as a zip in Documents/ADA Backups."
                                : "When Bernd's shortcuts use a key you have set up yourself, your own shortcut stays.";
        case updateNote:
            if (!self) return {};
            if (self->state() == SelfUpdate::failed) return "The update didn't work: " + self->error() + ". Click to try again.";
            return "ADA " + shownVersion(self->tag()) + " is out. Click to download and install it - ADA starts again by itself.";
        case site: return "Open spengergasse.at.";
        case bannerUpdate:
            return banner() == bernd ? "Picks everything that is new or has an update, and installs it."
                                     : "Downloads the new ADA and puts it in place. ADA starts again by itself.";
        case bannerLater: return "Hide this until ADA starts again.";
        case bannerNotes: return banner() == bernd ? "What Bernd changed." : "Open the release page: what's new in this version.";
        default: return {};
    }
}

// ---- mouse -------------------------------------------------------------------------------------------------------------

void MainComponent::mouseMove(const juce::MouseEvent& e) {
    const Hit* h = hitAt(e.getPosition());
    const Kind k = h ? h->kind : none;
    const int i = h ? h->index : -1;
    bool clickable = h != nullptr && (k != row || mode == picking);
    if (k == updateNote && (!self || (self->state() != SelfUpdate::newerOut && self->state() != SelfUpdate::failed))) clickable = false;
    setMouseCursor(clickable ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    if (k != hoverKind || i != hoverIndex) { hoverKind = k; hoverIndex = i; repaint(); }
}

void MainComponent::mouseExit(const juce::MouseEvent&) { hoverKind = none; hoverIndex = -1; repaint(); }

void MainComponent::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    if (contentH <= viewH) return;
    const int before = scrollY;
    scrollY = juce::jlimit(0, contentH - viewH, scrollY - juce::roundToInt(w.deltaY * 160.0f));
    if (scrollY != before) { mouseMove(e); repaint(); }
}

void MainComponent::mouseUp(const juce::MouseEvent& e) {
    const Hit* h = hitAt(e.getPosition());
    if (h == nullptr || !e.mouseWasClicked()) return;
    const bool menu = e.mods.isPopupMenu();
    switch (h->kind) {
        case qicon: {
            auto& L = Look::get();
            L.setMode((Look::Mode)(((int)L.mode() + 1) % 3));
            repaint();
            break;
        }
        case refresh:
            if (mode != running && catalog) { touched.clear(); catalog->refresh(); detect(); }
            break;
        case row:
            if (mode != picking) break;
            if (menu) showRowMenu(h->index); else toggleRow(h->index);
            break;
        case chip: {
            if (mode != picking) break;
            const juce::String f = formatsHere()[h->index];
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
            const juce::String id = h->index == 0 ? "backup" : "keepkeys";
            extrasOn[id] = !(extrasOn.count(id) && extrasOn[id]);
            settings().setValue("extra." + id, extrasOn[id]);
            settings().saveIfNeeded();
            repaint();
            break;
        }
        case button:
            if (mode == running) runner.cancel();
            else if (mode == finished) { mode = picking; runStatus.clear(); touched.clear(); recomputeDefaults(); relayout(); }
            else startInstall();
            break;
        case updateNote:
            if (self && !menu) self->install();
            break;
        case site: openUrl(kSchool); break;
        case bannerUpdate:
            if (banner() == bernd) { tickEverythingNeeded(); startInstall(); }
            else if (self && (self->state() == SelfUpdate::newerOut || self->state() == SelfUpdate::failed)) self->install();
            break;
        case bannerLater:
            if (banner() == bernd) messageLater = true; else selfLater = true;
            relayout();
            break;
        case bannerNotes:
            if (banner() == bernd) showNotes();
            else if (self) openUrl(self->page());
            break;
        default: break;
    }
}

void MainComponent::toggleRow(int index) {
    if (index < 0 || index >= (int)snap.manifest.items.size()) return;
    const auto& it = snap.manifest.items[(size_t)index];
    if (!rowState(it).selectable) return;
    ticked[it.id] = !(ticked.count(it.id) && ticked[it.id]);
    touched.insert(it.id);
    repaint();
}

void MainComponent::tickEverythingNeeded() {
    for (auto i : shownItems()) {
        const auto& it = snap.manifest.items[(size_t)i];
        const auto s = rowState(it);
        if (s.selectable && s.needed) { ticked[it.id] = true; touched.insert(it.id); }
    }
}

void MainComponent::showRowMenu(int index) {
    if (index < 0 || index >= (int)snap.manifest.items.size()) return;
    const ItemDef it = snap.manifest.items[(size_t)index];
    const Remote* r = remoteOf(it);
    const juce::String page = r != nullptr ? r->page : juce::String();
    juce::PopupMenu m;
    m.addItem(1, "What's new", page.isNotEmpty());
    m.addItem(2, "Open manual", it.manual.isNotEmpty());
    if (it.isFiles()) m.addItem(3, "Show where the files went", readRecord(it.id).files.size() > 0);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition(),
                    [w = juce::WeakReference<MainComponent>(this), it, page](int choice) {
        if (w == nullptr) return;
        if (choice == 1) w->openUrl(page);
        if (choice == 2) w->openUrl(it.manual);
        if (choice == 3) { const auto rec = readRecord(it.id); if (rec.files.size() > 0) juce::File(rec.files[0]).revealToUser(); }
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

// ---- starting a run --------------------------------------------------------------------------------------------------

Plan MainComponent::makePlan() const {
    Plan pl;
    bool reaperStuff = false;
    for (auto i : shownItems()) {
        const auto& it = snap.manifest.items[(size_t)i];
        if (!(ticked.count(it.id) && ticked.at(it.id)) || !rowState(it).selectable) continue;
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
            if (k->plugin) {
                bool anyFormat = false;
                for (auto& [f, c] : k->formats) anyFormat = anyFormat || formats.count(f) > 0;
                if (!anyFormat) continue;   // (none of the picked formats exists for this plug-in here)
            }
        }
        reaperStuff = reaperStuff || it.isFiles() || it.installType == "dylib" || it.installType == "dll";
        pl.items.push_back(p);
    }
    pl.backup = reaperStuff && extrasOn.count("backup") && extrasOn.at("backup");
    pl.keepOwnKeys = !extrasOn.count("keepkeys") || extrasOn.at("keepkeys");
    return pl;
}

void MainComponent::startInstall() {
    if (testMode || runner.isRunning()) return;
    const Plan pl = makePlan();
    if (pl.items.empty()) return;
    mode = running;
    runStatus.clear();
    runner.start(pl);
    runStatus = runner.status();
    relayout();
}

// ---- the big message ---------------------------------------------------------------------------------------------------

void MainComponent::paintBanner(juce::Graphics& g, juce::Rectangle<int> r) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const auto box = r.toFloat();
    if (L.isDark()) { g.setColour(p.accent.withAlpha(0.12f)); g.fillRoundedRectangle(box, 12.0f); }
    g.setColour(p.accent);
    g.drawRoundedRectangle(box.reduced(0.75f), 12.0f, 1.5f);
    if (auto* d = L.adaIcon()) d->drawWithin(g, { box.getX() + 16, box.getY() + 18, 44, 44 }, juce::RectanglePlacement::centred, 1.0f);
    const int tx = r.getX() + 16 + 56, tw = r.getWidth() - 16 - 56 - 16;
    const BannerKind kind = banner();
    juce::String title, body, action = "Update now";
    bool busy = false;
    double prog = 0.0;
    if (kind == bernd) {
        title = snap.manifest.message.title;
        body = snap.manifest.message.body;
        int needed = 0;
        for (auto i : shownItems()) { const auto s = rowState(snap.manifest.items[(size_t)i]); if (s.selectable && s.needed) needed++; }
        if (needed == 0) action = {};
    } else {
        const auto st = self->state();
        const juce::String v = shownVersion(self->tag());
        busy = st == SelfUpdate::downloading || st == SelfUpdate::installing;
        prog = st == SelfUpdate::installing ? 1.0 : juce::jmax(0.0, self->progress());
        switch (st) {
            case SelfUpdate::downloading:
                title = "Updating ADA to " + v + kEllipsis;
                body = "Downloading " + juce::String(juce::roundToInt(prog * 100)) + "%. ADA starts again by itself when it's done.";
                break;
            case SelfUpdate::installing: title = "Updating ADA to " + v + kEllipsis; body = "Putting the new ADA in place. See you in a second."; break;
            case SelfUpdate::failed: title = "The update didn't work"; body = "Reason: " + self->error() + ". Try again, or get it from the release page."; action = "Try again"; break;
            default: title = "Good news: ADA " + v + " is here!"; body = "One click and ADA updates itself and starts again. What you installed stays as it is."; break;
        }
    }
    g.setColour(p.ink);
    g.setFont(L.sans(18.0f, 700));
    g.drawText(title, tx, r.getY() + 12, tw, 24, juce::Justification::centredLeft, true);
    g.setColour(p.ink.withAlpha(0.8f));
    g.setFont(L.sans(13.0f));
    g.drawFittedText(body, tx, r.getY() + 36, tw, 18, juce::Justification::centredLeft, 1, 0.9f);
    for (auto& h : hits) {
        if (h.kind == bannerNotes) {
            g.setColour(hoverKind == bannerNotes ? p.ink : p.accent);
            g.setFont(L.sans(13.0f, 600));
            g.drawText("What's new", h.r, juce::Justification::centredLeft, false);
        }
        if (h.kind == bannerLater && !busy) {
            g.setColour(hoverKind == bannerLater ? p.ink : p.sub);
            g.setFont(L.sans(14.0f, 600));
            g.drawText("Later", h.r, juce::Justification::centred, false);
        }
        if (h.kind == bannerUpdate) {
            const auto b = h.r.toFloat();
            if (busy) {
                const auto bar = b.withSizeKeepingCentre(b.getWidth(), 6);
                g.setColour(p.barBg); g.fillRoundedRectangle(bar, 3);
                g.setColour(p.accent); g.fillRoundedRectangle(bar.withWidth((float)(bar.getWidth() * prog)), 3);
            } else if (action.isNotEmpty()) {
                g.setColour(p.accent.withMultipliedAlpha(hoverKind == bannerUpdate ? 0.88f : 1.0f));
                g.fillRoundedRectangle(b, 8.0f);
                g.setColour(juce::Colours::white);
                g.setFont(L.sans(14.0f, 700));
                g.drawText(action, h.r, juce::Justification::centred, false);
            }
        }
    }
}

void MainComponent::timerCallback() {
    if (++blinkTicks >= 7) { blinkTicks = 0; blinkOn = !blinkOn; if (self && self->state() == SelfUpdate::newerOut) repaint(); }
    if (mode == running || (self && (self->state() == SelfUpdate::downloading || self->state() == SelfUpdate::installing))) repaint();
}

} // namespace ada

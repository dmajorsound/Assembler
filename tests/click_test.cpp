// Not shipped: draws Assembler's window, then clicks its buttons like a student does, and checks that something happens.
// Runs in the build on Linux, macOS and Windows (the window code is the same, the fonts and the file paths are not).
// Why (2026-12-22, bug): Bernd reported from Windows that "Choose file", "Cancel" and "Activate" on the "Activate REAPER"
// card did nothing. The snapshot test only looked at pictures, so nobody noticed.
#include "MainComponent.h"
#include "Look.h"
#include <cstdio>
#include <cstdlib>

using namespace ada;

static int bad = 0;
static void check(bool ok, const juce::String& what) {
    if (!ok) bad++;
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.toRawUTF8());
}

// a click at a point of the window, through whatever lies on top there (after drawing the window, like on screen)
static void click(MainComponent& c, juce::Point<int> p) {
    c.createComponentSnapshot(c.getLocalBounds());
    juce::Component* t = c.getComponentAt(p);
    if (t == nullptr) return;
    const auto q = t->getLocalPoint(&c, p).toFloat();
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent e(juce::Desktop::getInstance().getMainMouseSource(), q, juce::ModifierKeys::leftButtonModifier,
                             juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                             juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, t, t, now, q, now, 1, false);
    t->mouseMove(e);
    c.createComponentSnapshot(c.getLocalBounds());   // (the hover colour draws the window again before the click arrives)
    t->mouseDown(e);
    t->mouseUp(e);
}

// Why (2026-12-23): only the parts of the window that changed are drawn again. So that nothing old stays on the screen, the
// test moves the mouse over the whole window and compares: old picture + the parts drawn again = the whole window drawn new.
struct DirtyParts final : juce::CachedComponentImage {
    explicit DirtyParts(juce::RectangleList<int>& l) : list(l) {}
    void paint(juce::Graphics&) override {}
    bool invalidateAll() override { list.add(0, 0, 10000, 10000); return true; }
    bool invalidate(const juce::Rectangle<int>& area) override { list.add(area); return true; }
    void releaseResources() override {}
    juce::RectangleList<int>& list;
};

// (a step of 2 of 255 is allowed: colors at the edge of a part drawn again can be rounded differently, nobody sees that)
static bool same(const juce::Image& a, const juce::Image& b) {
    const juce::Image::BitmapData x(a, juce::Image::BitmapData::readOnly), y(b, juce::Image::BitmapData::readOnly);
    for (int row = 0; row < x.height; row++) {
        const auto *p = x.getLinePointer(row), *q = y.getLinePointer(row);
        for (int i = 0; i < x.width * x.pixelStride; i++) if (std::abs(p[i] - q[i]) > 2) return false;
    }
    return true;
}

static void checkHover(MainComponent& c, const juce::String& name) {
    const float scale = 2.0f;   // (whole pixels, like on a Retina screen)
    juce::RectangleList<int> dirty;
    c.setCachedComponentImage(new DirtyParts(dirty));
    const auto draw = [&](juce::Image& img, const juce::RectangleList<int>& parts) {
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(scale));
        if (g.reduceClipRegion(parts)) c.paintEntireComponent(g, false);
    };
    const auto blank = [&] { return juce::Image(juce::Image::RGB, (int)((float)c.getWidth() * scale), (int)((float)c.getHeight() * scale), true); };
    juce::Image screen = blank();
    draw(screen, c.getLocalBounds());
    int changes = 0, wrong = 0, whole = 0;
    for (int y = 10; y < c.getHeight(); y += 20)
        for (int x = 10; x < c.getWidth(); x += 30) {
            dirty.clear();
            const juce::Point<float> p((float)x, (float)y);
            const auto now = juce::Time::getCurrentTime();
            c.mouseMove({ juce::Desktop::getInstance().getMainMouseSource(), p, {}, juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                          juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, &c, &c, now, p, now, 1, false });
            if (dirty.isEmpty()) continue;
            changes++;
            if (dirty.containsRectangle(c.getLocalBounds())) whole++;
            draw(screen, dirty);
            juce::Image fresh = blank();
            draw(fresh, c.getLocalBounds());
            if (!same(screen, fresh)) { wrong++; screen = fresh; }
        }
    check(changes > 5 && wrong == 0 && whole == 0, "hover: only the changed parts are drawn, and nothing old stays: " + name + " (" + juce::String(changes) + " changes, " + juce::String(wrong) + " wrong)");
    c.setCachedComponentImage(nullptr);
}

static ItemDef mk(const char* id, const char* name, const char* source, const char* type) {
    ItemDef d;
    d.id = id; d.name = name; d.what = "x"; d.group = "REAPER"; d.kind = "app"; d.source = source; d.installType = type;
    if (d.source == "url") { d.detect = "manual"; d.version = "1.0"; d.link = "https://example.com/x.dmg"; }
    if (d.source == "files") { d.rev = 2; FileDef f; f.name = "Keys.ReaperKeyMap"; f.path = "files/x"; f.target = "{REAPER}/KeyMaps"; f.mode = "merge"; d.files.push_back(f); }
    return d;
}

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    Look::get();

    // HelpLayer's numbers: states password, saved, ready, paste, code, moodle; buttons as below
    enum { password, saved, ready, paste, code, moodle };
    enum { bCancel = 1, bGo, bFile, bCopy, bOpen, bPaste, bBack };

    Catalog::Snapshot open;
    open.manifest.items = { mk("reaper", "REAPER", "url", "dmg"), mk("keys", "REAPER shortcuts", "files", "pkg"), mk("soundly", "Soundly", "url", "dmg") };
    for (auto& d : open.manifest.items) { Remote r; r.state = 1; r.version = d.isFiles() ? "r2" : "1.0"; r.asset = "https://example.com/x"; open.remote[d.id] = r; }
    open.loading = false;
    Catalog::Snapshot locked = open;
    { VaultGroup g; g.role = "student"; locked.manifest.vault.groups.push_back(g); locked.manifest.vault.label = "2026/27"; locked.manifest.vault.iter = 50000; }
    std::map<juce::String, InstalledInfo> inst;
    inst["reaper"] = { true, "1.0", {}, {} };
    inst["soundly"] = { true, "1.0", {}, {} };
    { InstalledInfo i; i.present = true; i.version = "r2"; i.record.exists = true; i.record.rev = 2; inst["keys"] = i; }

    for (auto size : { juce::Point<int>(1160, 732), juce::Point<int>(960, 672), juce::Point<int>(1700, 1072) }) {
        const juce::String at = " (" + juce::String(size.x) + "x" + juce::String(size.y) + ")";
        const auto fresh = [&](const Catalog::Snapshot& s) {
            auto c = std::make_unique<MainComponent>(true);
            c->setVisible(true);   // (clicks only reach a visible component)
            c->setSize(size.x, size.y);
            c->setTestState(s, inst, MainComponent::picking, MainComponent::selScope, {}, {}, false, {}, {});
            c->setTestLicensed(false);
            c->createComponentSnapshot(c->getLocalBounds());
            return c;
        };
        // one help card: every button lies on the card, none covers another, and a click on it reaches it
        struct Card { const char* name; bool lock; int kind, state; std::vector<int> want; };
        for (auto& k : { Card { "license, password", true, 1, password, { bCancel, bGo, bPaste } },
                         Card { "license, saved", true, 1, saved, { bGo } },
                         Card { "license, ready", true, 1, ready, { bCancel, bGo } },
                         Card { "license, paste a key", false, 1, paste, { bCancel, bGo, bFile } },
                         Card { "license, paste a key, with password", true, 1, paste, { bCancel, bGo, bFile, bBack } },
                         Card { "soundly, password", true, 2, password, { bCancel, bGo } },
                         Card { "soundly, code", true, 2, code, { bCancel, bOpen, bCopy } },
                         Card { "soundly, moodle", false, 2, moodle, { bCancel, bOpen } } }) {
            const auto show = [&] {
                auto c = fresh(k.lock ? locked : open);
                if (k.state == code || k.state == ready) { VaultValues v; v.role = "student"; v.reaper = "KEY"; v.soundly = "STUDENT26"; c->setTestUnlocked(v, false); }
                c->setTestHelp(k.kind, {}, k.state, {});
                return c;
            };
            auto c = show();
            const auto btns = c->testHelpButtons();
            const auto card = c->testHelpCard();
            const juce::String n = juce::String(k.name) + at;
            check(btns.size() == k.want.size(), n + ": " + juce::String((int)k.want.size()) + " buttons");
            for (size_t i = 0; i < btns.size(); i++) {
                bool free = card.contains(btns[i].second);
                for (size_t j = 0; j < btns.size(); j++) if (i != j && btns[i].second.intersects(btns[j].second)) free = false;
                check(free, n + ": button " + juce::String(btns[i].first) + " on the card, covered by none");
            }
            for (int id : k.want) {
                // (not clicked: "Activate" on the ready card would write this computer's license, "Copy code" its clipboard)
                if (id == bCopy || (k.state == ready && id == bGo)) continue;
                auto d = show();
                juce::Point<int> p;
                for (auto& b : d->testHelpButtons()) if (b.first == id) p = b.second.getCentre();
                click(*d, p);
                bool ok = false;
                juce::String what;
                if (id == bCancel) { ok = d->testHelpState() == -1; what = "Cancel/Close closes the card"; }
                if (id == bOpen) { ok = d->testSoundlyAsked; what = "Open Soundly"; }
                if (id == bFile) { ok = d->testFileAsked; what = "Choose file asks for a file"; }
                if (id == bPaste) { ok = d->testHelpState() == paste; what = "Paste a key instead"; }
                if (id == bBack) { ok = d->testHelpState() == password; what = "Use the password"; }
                if (id == bGo && k.state == saved) { ok = d->testHelpState() == -1; what = "OK closes the card"; }
                if (id == bGo && k.state != saved) { ok = d->testHelpProblem().startsWith("Please"); what = "Activate / Show my code answers (nothing typed yet)"; }
                check(ok, n + ": " + what);
            }
        }
        // a chosen file goes the same way as a pasted key (too short: said so, nothing written)
        {
            auto c = fresh(open);
            c->setTestHelp(1, {}, paste, {});
            const auto f = juce::File::createTempFile(".rk");
            f.replaceWithText("abc");
            c->testChosenFile(f);
            check(c->testHelpProblem().contains("too short"), "a chosen file is read" + at);
#if JUCE_LINUX
            // (only here: on Linux the test runs in a home folder of its own, elsewhere it would replace a real license)
            f.replaceWithText("THIS-IS-A-MADE-UP-KEY-0123456789\r\nSECOND-LINE\r\n");
            c->testChosenFile(f);
            check(c->testHelpState() == saved, "a good file activates REAPER" + at);
#endif
            f.deleteFile();
        }
        // the "Almost done" note
        for (int few = 0; few < 2; few++) {
            auto c = fresh(open);
            std::map<juce::String, ItemStatus> rs;
            const std::vector<juce::String> q = few ? std::vector<juce::String> { "keys" } : std::vector<juce::String> { "reaper", "keys", "soundly" };
            for (auto& id : q) rs[id] = { ItemStatus::done, 1.0, {} };
            c->setTestState(open, inst, MainComponent::after, MainComponent::selScope, rs, q, false, {}, {});
            c->setTestNote();
            c->createComponentSnapshot(c->getLocalBounds());
            check(c->testNoteOpen() && c->getLocalBounds().contains(c->testNoteButton()), "the note's button is in the window" + at);
            click(*c, c->testNoteButton().getCentre());
            check(!c->testNoteOpen(), "OK, I will closes the note" + at);
        }
        // after a run: a click on a tool or a tab goes back to the list by itself (2026-12-22, Bernd's wish)
        {
            auto here = inst;
            here["soundly"] = InstalledInfo();   // (didn't work: still to install)
            const auto result = [&](MainComponent::Mode m, bool removed) {
                auto c = fresh(open);
                std::map<juce::String, ItemStatus> rs;
                rs["reaper"] = { ItemStatus::done, 1.0, {} };
                rs["soundly"] = { ItemStatus::failed, 1.0, {} };
                c->setTestState(open, here, m, MainComponent::selScope, rs, { "reaper", "soundly" }, removed, {}, { "soundly" });
                c->createComponentSnapshot(c->getLocalBounds());
                return c;
            };
            for (auto m : { MainComponent::after, MainComponent::finished }) {
                const juce::String n = m == MainComponent::after ? "after" : "finished";
                auto c = result(m, false);
                click(*c, c->testCard("soundly"));
                check(c->testMode_() == MainComponent::picking && c->testScope() == MainComponent::selScope && c->testPicked() == juce::StringArray("soundly"),
                      n + ": a click on a tool that didn't work picks it for installing" + at);
                c = result(m, false);
                click(*c, c->testCard("reaper"));
                check(c->testMode_() == MainComponent::picking && c->testScope() == MainComponent::rmScope && c->testPicked() == juce::StringArray("reaper"),
                      n + ": a click on an installed tool picks it for uninstalling" + at);
                c = result(m, true);
                click(*c, c->testCard("keys"));
                check(c->testScope() == MainComponent::rmScope && c->testPicked() == juce::StringArray("keys"), n + " removing: the next tool to remove" + at);
                c = result(m, false);
                click(*c, c->testTab(3));
                check(c->testMode_() == MainComponent::picking && c->testScope() == MainComponent::rmScope && c->testPicked().isEmpty(), n + ": the tab Uninstall opens the list" + at);
            }
            auto c = result(MainComponent::running, false);
            click(*c, c->testCard("reaper"));
            check(c->testMode_() == MainComponent::running, "running: a click on a tool does nothing" + at);
        }
        // the window itself: no click area under another one, in every state
        struct St { const char* name; MainComponent::Mode m; MainComponent::Scope s; ItemStatus::Phase ph; };
        for (auto& s : { St { "pick", MainComponent::picking, MainComponent::selScope, ItemStatus::waiting }, St { "remove", MainComponent::picking, MainComponent::rmScope, ItemStatus::waiting },
                         St { "confirm", MainComponent::confirm, MainComponent::rmScope, ItemStatus::waiting }, St { "running", MainComponent::running, MainComponent::selScope, ItemStatus::installing },
                         St { "after", MainComponent::after, MainComponent::selScope, ItemStatus::done }, St { "failed", MainComponent::finished, MainComponent::selScope, ItemStatus::failed } }) {
            auto c = fresh(open);
            const std::vector<juce::String> q { "reaper", "keys", "soundly" };
            std::map<juce::String, ItemStatus> rs;
            if (s.m != MainComponent::picking && s.m != MainComponent::confirm) for (auto& id : q) rs[id] = { s.ph, 1.0, {} };
            c->setTestState(open, inst, s.m, s.s, rs, q, false, {}, { "reaper", "keys", "soundly" });
            c->createComponentSnapshot(c->getLocalBounds());
            const auto dead = c->testDeadHits();
            check(dead.isEmpty(), "every click area can be reached: " + juce::String(s.name) + at + (dead.isEmpty() ? "" : ": " + dead.joinIntoString(", ")));
            if (size.x == 1160 && s.m != MainComponent::running) checkHover(*c, s.name);   // (during a run a light moves: no two pictures are the same)
        }
    }
    std::printf("%d problem(s)\n", bad);
    return bad == 0 ? 0 : 1;
}

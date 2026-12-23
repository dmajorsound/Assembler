// The panel on the right (see MainComponent.h): what will happen, the options, the button that starts it, and the steps during
// and after a run. From top to bottom: the tabs, the title, (after errors) the log box, a scrolling list, a fixed block at
// the bottom with the options and the buttons.
//
// Why one class for measuring and drawing (2026-12-23, Bernd's wish: tidy up the code): it was one function with 400 lines
// that both measures (then it also notes the click areas) and draws. That one pass does both is kept on purpose: so a click
// area can never lie beside its button (the bug of 2026-12-22 in the help card). New: every part is its own function.
#include "MainComponent.h"
#include "Guides.h"
#include "Util.h"

namespace ada {

static constexpr auto LEFT = juce::Justification::centredLeft;
static constexpr auto CENTRE = juce::Justification::centred;
static constexpr auto RIGHT = juce::Justification::centredRight;

struct MainComponent::SidePanel {
    // g == nullptr: lays out (fills hits, sideList and sideContentH); else draws
    SidePanel(MainComponent& owner, juce::Graphics* graphics) : m(owner), g(graphics) {}
    void run();

private:
    MainComponent& m;
    juce::Graphics* g;
    bool noteHits = g == nullptr;
    const Look& L = Look::get();
    const Palette& p = L.pal();
    const juce::Rectangle<int> area = m.sideRect();
    const int px = area.getX() + PAD, pw = area.getWidth() - 2 * PAD;   // the text: left edge and width
    const bool choosing = m.mode == picking, confirming = m.mode == confirm, removing = m.scope == rmScope;
    const std::vector<int> pickedItems = m.picked();
    const int n = (int)pickedItems.size();
    const int failed = (int)std::count_if(m.runStatus.begin(), m.runStatus.end(), [](auto& s) { return s.second.phase == ItemStatus::failed; });
    const bool serious = seriousFailures(m.runStatus) > 0;
    int y = area.getY();                                  // how far down the panel is laid out

    // ---- the parts, from top to bottom ----
    struct Words { juce::String title, lead; };
    Words words() const;
    Words pickingWords() const;
    void tabs();
    void head();
    void logBox();
    void options();
    void formatChips();
    void removeOptions();
    void bottomBlock();
    void mainButtons();
    juce::String goLabel() const;
    juce::String hint() const;

    // ---- the scrolling list ----
    void plannedItems();
    void runGoingOn();
    void currentItem(const ItemDef& it);
    void stepsAfterRun();
    void guide(const ItemDef& it);
    void runResult();
    struct Row { juce::String detail, word; juce::Colour wordColour; bool check = false, now = false, dim = false, bad = false; };
    void row(const ItemDef& it, const Row& r);
    void step(int number, const juce::String& title, const juce::String& detail, bool done);
    void groupHead(const juce::String& iconId, const juce::String& title);

    // ---- small things ----
    bool anythingToPick() const;
    void hit(juce::Rectangle<int> r, Kind k, int index = 0, Region region = fixedPart) { if (noteHits) m.hits.push_back({ r, k, index, region }); }
    int text(const juce::String& s, float size, juce::Colour c, int x, int yy, int w, bool bold = false) { return (int)para(g, s, size, c, (float)x, (float)yy, (float)w, bold); }
    void line(const juce::String& s, float size, int weight, juce::Colour c, juce::Rectangle<int> r) {
        if (g == nullptr) return;
        g->setColour(c); g->setFont(L.sans(size, weight)); g->drawText(s, r, LEFT, true);
    }
    void smallHeading(const juce::String& s) { line(s, 11.5f, 700, p.sub, { px, y, pw, 18 }); y += 18; }
    void outlineButton(const juce::String& label, Kind k) {
        const juce::Rectangle<int> r(px, y, pw, 34);
        hit(r, k);
        if (g != nullptr) drawOutlineButton(*g, r, label, 13.5f, m.hovered(k));
        y += 34;
    }
    void tick(Extra e, const char* title, bool on) {
        hit({ px, y, pw, 28 }, extra, e);
        if (g != nullptr) paintCheckbox(*g, { (float)px, (float)y + 4, 20, 20 }, on, true, false);
        line(title, 13.0f, 400, p.ink, { px + 30, y, pw - 30, 28 });
        y += 28;
    }
    void backupTick() { tick(backupExtra, "Back up my REAPER settings first", m.backupFirst); }
    void solidButton(juce::Rectangle<int> r, const juce::String& label, juce::Colour c, Kind k, float size, bool enabled = true);
    void quietButton(juce::Rectangle<int> r, const juce::String& label, Kind k, float size) { hit(r, k); if (g != nullptr) drawOutlineButton(*g, r, label, size, m.hovered(k)); }
    juce::Rectangle<float> guideButton(const juce::String& label, Kind k, int extraWidth);
};

void MainComponent::layoutSide() {
    SidePanel(*this, nullptr).run();
    sideScrollY = juce::jlimit(0, juce::jmax(0, sideContentH - sideList.getHeight()), sideScrollY);
}

void MainComponent::paintSide(juce::Graphics& g) {
    const auto sr = sideRect();
    g.setColour(Look::get().pal().line);
    g.fillRect(sr.getX(), sr.getY(), 1, sr.getHeight());
    SidePanel(*this, &g).run();
}

void MainComponent::SidePanel::run() {
    if (choosing || m.showsResult()) tabs();   // (the tabs also next to a result, none of them active: see cardClickable)
    else y += 18;
    head();
    if (m.mode == finished && failed > 0) logBox();
    const int listTop = y;

    // the block at the bottom: how high it is, then in its place (at least 60 px stay for the list)
    auto* const drawing = std::exchange(g, nullptr);
    const bool noting = std::exchange(noteHits, false);
    bottomBlock();
    const int bottomY = juce::jmax(listTop + 60, area.getBottom() - (y - listTop));
    g = drawing; noteHits = noting;
    y = bottomY;
    bottomBlock();

    // the scrolling middle
    m.sideList = { area.getX() + 1, listTop, area.getWidth() - 1, juce::jmax(0, bottomY - listTop - 4) };
    if (g != nullptr) { g->saveState(); g->reduceClipRegion(m.sideList); g->setOrigin(0, -m.sideScrollY); }
    y = listTop;
    if (choosing || confirming) plannedItems();
    else if (m.mode == running) runGoingOn();
    else if (m.mode == after) stepsAfterRun();
    else runResult();
    m.sideContentH = y - listTop + 10;
    if (g != nullptr) {
        g->restoreState();
        drawScrollBar(*g, m.sideList, m.sideContentH, m.sideScrollY, (float)m.sideList.getRight() - 6);
    }
}

// ---- the top: tabs, title, log box ---------------------------------------------------------------------------------------

// is there anything the user could tick? (then "nothing picked" is their choice, not "up to date")
bool MainComponent::SidePanel::anythingToPick() const {
    for (auto i : m.allItems()) if (m.eligible(m.itemAt(i))) return true;
    return false;
}

MainComponent::SidePanel::Words MainComponent::SidePanel::pickingWords() const {
    if (removing) return n ? Words { counted(n, "item") + " to uninstall", "Your own settings and projects stay." }
                           : Words { "Pick what to remove", "Tick the installed items you want to remove." };
    if (n > 0) {
        const int mb = juce::jmax(1, juce::roundToInt((double)m.pickedBytes() / (1024.0 * 1024.0)));
        return { m.scope == updScope ? counted(n, "update") + " ready" : counted(n, "item") + " ready to install",
                 "Download about " + juce::String(mb) + " MB" + kDot + "needs internet" };
    }
    if (m.scope == selScope && anythingToPick()) return { "Nothing picked", "Tick what you want to install, or click Update all or Install all." };
    return { "Everything is up to date", m.scope == updScope ? "No updates right now." : "Nothing to do right now." };
}

MainComponent::SidePanel::Words MainComponent::SidePanel::words() const {
    if (choosing) return pickingWords();
    if (confirming) return { "Remove " + counted(n, "item") + " from this computer?",
                             juce::String(m.backupFirst && m.touchesReaper() ? "Assembler saves a backup first. " : "") + "Your presets, projects and settings stay." };
    if (m.mode == running) return { "Step " + juce::String(m.currentQueueIndex() + 1) + " of " + juce::String((int)m.runQueue.size()),
                                    "Please keep Assembler open. You can watch what happens here." };
    if (m.mode == after) return m.runUninstall ? Words { "Removed. Please restart REAPER.", "REAPER keeps using what you removed until it starts again." }
                                               : Words { "Installed. A few things are left.", "Please do these steps in this order." };
    if (failed > 0) return { "Some steps didn't work", serious ? "Assembler wrote down every step in a log. Send it to support, so we can see what went wrong."
                                                               : "Next to each item it says what to do. If it still doesn't work, send the log to support." };
    return m.runUninstall ? Words { "All removed", "Everything you picked was removed from this computer." }
                          : Words { "All done", "Everything you picked is installed. Open your DAW and have fun." };
}

void MainComponent::SidePanel::tabs() {
    static const char* const names[] = { "Selected", "Update all", "Install all", "Uninstall" };
    y += 14;
    const float w = (float)pw / 4.0f;
    const int active = choosing ? (int)m.scope : -1;
    if (g != nullptr) {
        const auto frame = juce::Rectangle<int>(px, y, pw, 30).toFloat().reduced(0.6f);
        g->setColour(p.line);
        g->drawRoundedRectangle(frame, 8.0f, 1.2f);
        juce::Graphics::ScopedSaveState ss(*g);
        juce::Path clip; clip.addRoundedRectangle(frame, 7.5f);
        g->reduceClipRegion(clip, {});
        for (int i = 0; i < 4; i++) {
            const juce::Rectangle<float> tab((float)px + i * w, (float)y, w, 30.0f);
            if (i == active) { g->setColour(i == rmScope ? p.redText : p.accent); g->fillRect(tab); }
            else if (i > 0 && i - 1 != active) { g->setColour(p.line); g->fillRect(tab.withWidth(1.0f)); }
            g->setColour(i == active ? juce::Colours::white : m.hovered(scopeBtn, i) ? p.ink : p.sub);
            g->setFont(L.sans(12.0f, 700));
            g->drawText(names[i], tab, CENTRE, false);
        }
    }
    for (int i = 0; i < 4; i++) hit({ px + (int)(i * w), y, (int)w, 30 }, scopeBtn, i);
    y += 30 + 14;
}

void MainComponent::SidePanel::head() {
    const auto [title, lead] = words();
    int titleW = pw;
    // "Untick all" on the right of the title, while something is picked (2026-12-14, PR #6)
    if (choosing && n > 0) {
        const juce::String label = "Untick all";
        const auto font = L.sans(12.0f, 700);
        const int w = (int)textW(font, label) + 8;
        const juce::Rectangle<int> r(px + pw - w, y, w, 22);
        hit(r, untickAll);
        if (g != nullptr) {
            g->setColour(m.hovered(untickAll) ? p.ink : removing ? p.redText : p.accent);
            g->setFont(font);
            g->drawText(label, r, RIGHT, false);
        }
        titleW -= w + 8;
    }
    y += text(title, 17.0f, p.ink, px, y, titleW, true) + 3;
    y += text(lead, 12.5f, p.sub, px, y, pw) + 12;
}

// after errors: the log box, right under the title. Red, and blinking a few times, only for serious problems.
// Why: PR #5 (2026-12-14, version 0.1.14 beta) added it so support gets the log; Bernd found the blinking distracting,
// so PR #7 (same day, 0.1.16 beta) keeps it red and blinking only for serious failures, about 6 seconds.
void MainComponent::SidePanel::logBox() {
    const juce::Rectangle<int> box(px, y, pw, 14 + 18 + 18 + 10 + 34 + 14);
    const bool red = serious && !m.logHandled, lit = !red || m.logBlinks <= 0 || m.blinkOn;
    if (g != nullptr) {
        const auto b = box.toFloat();
        if (red) { g->setColour(p.red.withAlpha(L.isDark() ? 0.16f : 0.08f)); g->fillRoundedRectangle(b, 9.0f); }
        g->setColour(red ? p.redText.withAlpha(lit ? 1.0f : 0.35f) : p.line);
        g->drawRoundedRectangle(b.reduced(0.75f), 9.0f, red ? 1.8f : 1.2f);
        const float dy = b.getY() + 14 + 5;
        if (m.logHandled) drawCheck(*g, { b.getX() + 13, dy - 1, 12, 11 }, p.green, 1.6f);
        else { g->setColour((red ? p.red : p.sub).withAlpha(lit ? 1.0f : 0.25f)); g->fillEllipse(b.getX() + 14, dy, 9, 9); }
    }
    line("Log of what went wrong", 13.5f, 700, p.ink, { px + 32, y + 14, pw - 46, 18 });
    line(m.savedLog.existsAsFile() ? "Saved: " + m.savedLog.getFileName() : "To " + juce::String(kSupport), 12.0f, 400, p.sub, { px + 32, y + 14 + 18, pw - 46, 18 });
    const int by = y + 14 + 18 + 18 + 10, bw = (pw - 28 - 10) / 2;
    const juce::Rectangle<int> save(px + 14, by, bw, 34);
    if (g != nullptr) { g->setColour(p.bg); g->fillRoundedRectangle(save.toFloat(), 8.0f); }
    quietButton(save, "Save log" + kDots, saveLog, 13.0f);
    solidButton({ px + 14 + bw + 10, by, bw, 34 }, "Send to support", serious ? p.redText : p.accent, mailLog, 13.0f);
    y = box.getBottom() + 12;
}

// ---- the block at the bottom: options, a hint, the buttons ---------------------------------------------------------------

void MainComponent::SidePanel::bottomBlock() {
    if (choosing && !removing) options();
    if (choosing && removing) removeOptions();
    y += 10;
    if (g != nullptr) { g->setColour(p.line); g->fillRect(area.getX() + 1, y, area.getWidth() - 1, 1); }
    y += 12;
    if (choosing || m.mode == after) y += juce::jmax(32, text(hint(), 12.0f, p.sub, px, y, pw)) + 8;
    mainButtons();
    y += 38 + 14;
}

void MainComponent::SidePanel::options() {
    // the optional license button, only while REAPER is installed and has no license yet (2026-12-21, request)
    // (and again when Bernd put in next year's license: "Update REAPER license", 2026-12-21, request)
    if (m.reaperHere() && m.licenseWanted()) { y += 10; outlineButton(m.licenseLabel(), licBtn); }
    if (m.anyChips()) formatChips();
    if (!m.anyFiles()) return;
    y += 10;
    backupTick();
    tick(keepKeysExtra, "Keep my own shortcuts when updating", m.keepOwnKeys);
    const auto shortcuts = m.shortcutItems();
    if (shortcuts.empty()) return;
    // up to date: the button puts the same shortcuts in again, so it says so (2026-12-14, PR #10)
    const bool newer = std::any_of(shortcuts.begin(), shortcuts.end(), [this](int i) { return m.stateOf(m.itemAt(i)).needed; });
    y += 8;
    outlineButton(newer ? "Update shortcuts now" : "Reinstall shortcuts", updKeys);
}

void MainComponent::SidePanel::formatChips() {
    y += 10;
    smallHeading("Plug-in formats");
    const auto all = formatsHere();
    for (int i = 0; i < all.size(); i++) {
        const juce::Rectangle<int> r(px + i * 70, y, 62, 26);
        hit(r, chip, i);
        if (g == nullptr) continue;
        const bool on = m.formats.count(all[i]) > 0;
        g->setColour(on ? p.accent : p.line);
        g->drawRoundedRectangle(r.toFloat().reduced(0.6f), 7.0f, 1.2f);
        if (on) { g->setColour(p.accent.withAlpha(L.isDark() ? 0.14f : 0.07f)); g->fillRoundedRectangle(r.toFloat().reduced(1.0f), 6.5f); }
        g->setColour(on ? p.accent : p.sub);
        g->setFont(L.sans(12.5f, 700));
        g->drawText(all[i].toUpperCase(), r, CENTRE, false);
    }
    y += 26;
}

void MainComponent::SidePanel::removeOptions() {
    y += 10;
    smallHeading("Good to know");
    y += text("Assembler removes only what you picked. Your presets, projects and settings stay.", 12.5f, p.sub, px, y, pw);
    // Why (2026-12-22, Bernd's wish): removing always asked for a backup folder, there was no way to say no. Now the same
    // tick as for installing is here too (one setting for both), when something from REAPER's folder is picked.
    if (m.touchesReaper()) { y += 8; backupTick(); }
}

juce::String MainComponent::SidePanel::hint() const {
    if (m.mode == after) return "You can close Assembler and come back to these steps later.";
    if (n == 0) return {};
    return removing ? "Quit your DAW first. Assembler asks once more before it removes anything."
                    : "Quit your DAW first. Assembler installs one item after the other and tells you what to do.";
}

juce::String MainComponent::SidePanel::goLabel() const {
    if (n == 0) return removing ? "Nothing to uninstall" : m.scope == updScope ? "No updates"
                     : m.scope == selScope && anythingToPick() ? "Nothing picked" : "Nothing to install";
    if (removing) return "Uninstall " + counted(n, "item");
    if (m.scope == updScope) return "Update " + counted(n, "item");
    if (m.scope == allScope) return "Assemble all " + juce::String(n);
    return "Assemble " + counted(n, "item");
}

void MainComponent::SidePanel::mainButtons() {
    const int half = (pw - 10) / 2;
    const juce::Rectangle<int> full(px, y, pw, 38), left(px, y, half, 38), right(px + half + 10, y, half, 38);
    if (confirming) {
        quietButton(left, "Cancel", backBtn, 14.0f);
        solidButton(right, "Uninstall", p.redText, goBtn, 14.0f);
    } else if (choosing) solidButton(full, goLabel(), removing ? p.redText : p.accent, goBtn, 14.0f, n > 0);
    else if (m.mode == running) quietButton(full, "Cancel", goBtn, 14.0f);
    else if (m.mode == after) solidButton(full, "Finish", p.accent, goBtn, 14.0f);
    else {
        if (failed > 0) quietButton(left, "Show files", showFiles, 14.0f);
        solidButton(failed > 0 ? right : full, "Back to the list", p.accent, goBtn, 14.0f);
    }
}

void MainComponent::SidePanel::solidButton(juce::Rectangle<int> r, const juce::String& label, juce::Colour c, Kind k, float size, bool enabled) {
    hit(r, k);
    if (g == nullptr) return;
    g->setColour(c.withMultipliedAlpha(!enabled ? 0.35f : m.hovered(k) ? 0.88f : 1.0f));
    g->fillRoundedRectangle(r.toFloat(), 8.0f);
    g->setColour(juce::Colours::white.withMultipliedAlpha(enabled ? 1.0f : 0.8f));
    g->setFont(L.sans(size, 700));
    g->drawText(label, r, CENTRE, false);
}

// ---- the list: before a run ----------------------------------------------------------------------------------------------

// one row: thumbnail, name, what it is, a word on the right
void MainComponent::SidePanel::row(const ItemDef& it, const Row& r) {
    const auto wordFont = L.sans(12.0f, 600);
    const float wordW = r.word.isNotEmpty() ? textW(wordFont, r.word) + (r.check ? 17.0f : 0.0f) + 8.0f : 0.0f;
    const float x = (float)px + 40, w = (float)pw - 40 - wordW, right = (float)(px + pw);
    const float detailH = r.detail.isEmpty() ? 0.0f : para(nullptr, r.detail, 12.0f, p.sub, 0, 0, w);
    const int h = juce::jmax(46, (int)(8 + 17 + detailH + 9));
    if (g != nullptr) {
        if (r.now) { g->setColour(p.accent.withAlpha(L.isDark() ? 0.14f : 0.07f)); g->fillRect(area.getX() + 1, y, area.getWidth() - 1, h); }
        else { g->setColour(p.line); g->fillRect(px, y + h - 1, pw, 1); }
        drawThumb(*g, m.iconOf(it.id), { (float)px, (float)y + 8, 30, 30 }, 8.0f);
        g->setColour(r.dim ? p.sub : p.ink);
        g->setFont(L.sans(13.0f, 700));
        g->drawText(it.name, juce::Rectangle<float>(x, (float)y + 8, w, 17), LEFT, true);
        if (detailH > 0) para(g, r.detail, 12.0f, r.bad ? p.redText : p.sub, x, (float)y + 25, w);
        if (r.word.isNotEmpty()) {
            g->setColour(r.wordColour);
            g->setFont(wordFont);
            g->drawText(r.word, juce::Rectangle<float>(right - wordW + 8, (float)y + 8, wordW - 8, 17), RIGHT, false);
            if (r.check) drawCheck(*g, { right - wordW + 8 - 16, (float)y + 11, 12, 11 }, r.wordColour, 1.6f);
        }
    }
    y += h;
}

void MainComponent::SidePanel::plannedItems() {
    for (auto i : pickedItems) {
        const auto& it = m.itemAt(i);
        row(it, { removing || confirming ? removeText(it) : m.beforeText(it), {}, p.sub });
    }
}

// ---- the list: during a run ----------------------------------------------------------------------------------------------

int MainComponent::currentQueueIndex() const {
    int firstWaiting = -1, last = 0;
    for (int i = 0; i < (int)runQueue.size(); i++) {
        const auto f = runStatus.find(runQueue[(size_t)i]);
        if (f == runStatus.end()) continue;
        switch (f->second.phase) {
            case ItemStatus::downloading: case ItemStatus::installing: return i;
            case ItemStatus::waiting: if (firstWaiting < 0) firstWaiting = i; break;
            case ItemStatus::done: case ItemStatus::failed: last = i; break;
            case ItemStatus::cancelled: break;
        }
    }
    return firstWaiting >= 0 ? firstWaiting : last;
}

void MainComponent::SidePanel::runGoingOn() {
    const int now = m.currentQueueIndex();
    if (now < (int)m.runQueue.size())
        if (const ItemDef* it = m.snap.item(m.runQueue[(size_t)now])) currentItem(*it);
    for (auto& id : m.runQueue) {
        const ItemDef* it = m.snap.item(id);
        if (it == nullptr) continue;
        const auto s = m.statusOf(id);
        switch (s.phase) {
            case ItemStatus::done:        row(*it, { it->what, "Done", p.green, true }); break;
            case ItemStatus::downloading:
            case ItemStatus::installing:  row(*it, { it->what, "Now", p.accent, false, true }); break;
            case ItemStatus::failed:      row(*it, { s.note, "Didn't work", p.redText, false, false, false, true }); break;
            case ItemStatus::cancelled:   row(*it, { it->what, "Cancelled", p.sub, false, false, true }); break;
            case ItemStatus::waiting:     row(*it, { it->what, "Waiting", p.sub, false, false, true }); break;
        }
    }
}

// the box with the item Assembler works on right now
void MainComponent::SidePanel::currentItem(const ItemDef& it) {
    const auto s = m.statusOf(it.id);
    juce::String phase = "Waiting" + kEllipsis;
    double progress = 0.0;
    if (s.phase == ItemStatus::downloading) {
        phase = "Downloading" + kEllipsis + (s.progress >= 0 ? " " + juce::String(juce::roundToInt(s.progress * 100)) + "%" : juce::String());
        progress = juce::jmax(0.0, s.progress);
    } else if (s.phase == ItemStatus::installing) { phase = (m.runUninstall ? "Removing" : "Installing") + kEllipsis; progress = 1.0; }
    else if (s.phase == ItemStatus::done) { phase = m.runUninstall ? "Removed" : "Done"; progress = 1.0; }

    const juce::String what = m.runUninstall ? removeText(it) : m.beforeText(it);
    const int x = px + 14, w = pw - 28, top = y + 14, barY = top + 14 + 48 + 12, whatY = barY + 6 + 11 + 17;
    const int bottom = whatY + (int)para(nullptr, what, 12.5f, p.ink, 0, 0, (float)w) + 14;
    if (g != nullptr) {
        g->setColour(p.accent);
        g->drawRoundedRectangle(juce::Rectangle<int>(px, top, pw, bottom - top).toFloat().reduced(0.75f), 12.0f, 1.5f);
        drawThumb(*g, m.iconOf(it.id), { (float)x, (float)top + 14, 48, 48 }, 11.0f);
        const juce::Rectangle<float> bar((float)x, (float)barY, (float)w, 6);
        g->setColour(p.barBg); g->fillRoundedRectangle(bar, 3);
        g->setColour(p.accent); g->fillRoundedRectangle(bar.withWidth((float)(bar.getWidth() * progress)), 3);
        if (s.phase == ItemStatus::installing) {   // a light runs along the bar: something is going on
            const float at = (float)((juce::Time::getMillisecondCounter() % 1200) / 1200.0);
            g->setColour(juce::Colours::white.withAlpha(0.45f));
            g->fillRoundedRectangle(bar.withWidth(16).withX(bar.getX() + (bar.getWidth() - 16) * at), 3);
        }
        line(it.name, 15.0f, 700, p.ink, { x + 60, top + 14 + 5, w - 60, 20 });
        line(phase, 12.5f, 600, p.accent, { x + 60, top + 14 + 25, w - 60, 17 });
        line("WHAT HAPPENS", 11.5f, 700, p.sub, { x, barY + 6 + 11, w, 16 });
        text(what, 12.5f, p.ink, x, whatY, w);
    }
    y = bottom + 12;
}

// ---- the list: after a run -----------------------------------------------------------------------------------------------

void MainComponent::SidePanel::stepsAfterRun() {
    const auto todo = m.leftToDo();
    for (auto* it : todo.guided) guide(*it);
    if (todo.restart) {
        groupHead("reaper", "In REAPER");
        step(1, "Restart REAPER", m.runUninstall ? "Quit REAPER and open it again." : "To apply the changes.", false);
        if (todo.rescan) step(2, m.runUninstall ? "Removed plug-ins still in the list? Do a VST3 rescan" : "Plug-ins missing? Do a VST3 rescan", rescanPath(), false);
    }
    if (todo.nothing()) y += text("Nothing left to do.", 12.5f, p.sub, px, y + 12, pw) + 12;
}

void MainComponent::SidePanel::groupHead(const juce::String& iconId, const juce::String& title) {
    y += 14;
    if (g != nullptr) drawThumb(*g, m.iconOf(iconId), { (float)px, (float)y, 22, 22 }, 6.0f);
    line(title, 12.5f, 700, p.ink, { px + 30, y, pw - 30, 22 });
    y += 24;
}

// (only a list to read: a click doesn't tick a step, Bernd 2026-12-14, PR #11 - a step turned green when clicked)
void MainComponent::SidePanel::step(int number, const juce::String& title, const juce::String& detail, bool done) {
    const float x = (float)px + 32, w = (float)(pw - 32);
    const float th = para(g, title, 13.0f, done ? p.sub : p.ink, x, (float)y + 5, w);
    const float dh = detail.isEmpty() ? 0.0f : para(g, detail, 12.0f, p.sub, x, (float)y + 5 + th, w);
    if (g != nullptr) {
        const juce::Rectangle<float> c((float)px, (float)y + 5, 22, 22);
        if (done) { g->setColour(p.green); g->fillEllipse(c); drawCheck(*g, c.reduced(5.5f), juce::Colours::white, 1.8f); }
        else { g->setColour(p.sub); g->drawEllipse(c.reduced(0.75f), 1.5f); g->setFont(L.sans(12.0f, 700)); g->drawText(juce::String(number), c, CENTRE, false); }
    }
    y += juce::jmax(22, (int)(th + dh)) + 10;
}

// a small blue button between the steps; returns its place (the text is the caller's)
juce::Rectangle<float> MainComponent::SidePanel::guideButton(const juce::String& label, Kind k, int extraWidth) {
    y += 6;
    const juce::Rectangle<int> r(px + 32, y, (int)textW(L.sans(12.5f, 700), label) + extraWidth, 30);
    hit(r, k, 0, sidePart);
    if (g != nullptr) {
        drawAccentFrame(*g, r.toFloat(), m.hovered(k));
        g->setColour(p.accent);
        g->setFont(L.sans(12.5f, 700));
    }
    y += 30 + 4;
    return r.toFloat();
}

// one tool's steps, with the button that helps and (Kilohearts) the look for its plug-ins
void MainComponent::SidePanel::guide(const ItemDef& it) {
    const Guide& gd = *guideFor(it.id);
    groupHead(it.id, gd.title);
    for (int i = 0; i < (int)gd.steps.size(); i++) {
        const bool licensed = it.id == "reaper" && i == 1 && m.licenses.activated();
        const bool arrived = gd.watch && i == (int)gd.steps.size() - 1 && m.foundKilohearts;
        step(i + 1, gd.steps[(size_t)i].first, gd.steps[(size_t)i].second, licensed || arrived);
    }
    // REAPER without a license, and Soundly: the button that opens the help card (2026-12-21, request)
    const bool license = it.id == "reaper" && m.licenseWanted();
    if (license || it.id == "soundly") {
        const juce::String label = license ? m.licenseLabel() : juce::String("Activate Soundly");
        const auto r = guideButton(label, license ? licBtn : soundlyBtn, 36);
        if (g != nullptr) g->drawText(label, r, CENTRE, false);
    }
    if (gd.open) {
        const juce::String label = "Open " + gd.title;
        const auto r = guideButton(label, openGuide, 44);
        if (g != nullptr) {
            g->drawText(label, r.withTrimmedLeft(24), LEFT, false);
            const float x = r.getX(), cy = r.getCentreY();
            juce::Path square;
            square.startNewSubPath(x + 15, cy - 4); square.lineTo(x + 15, cy + 4); square.lineTo(x + 10, cy + 4); square.lineTo(x + 10, cy - 4);
            square.closeSubPath();
            g->strokePath(square, juce::PathStrokeType(1.3f));
        }
    }
    if (gd.watch) {
        const bool found = m.foundKilohearts;
        if (g != nullptr) {
            const float pulse = 0.35f + 0.65f * (float)(0.5 + 0.5 * std::sin(juce::Time::getMillisecondCounter() / 410.0));
            g->setColour((found ? p.green : p.accent).withAlpha(found ? 1.0f : pulse));
            g->fillEllipse((float)px + 32, (float)y + 5.5f, 7, 7);
        }
        line(found ? juce::String("Found your Kilohearts plug-ins.") : "Looking for your Kilohearts plug-ins" + kEllipsis,
             12.0f, found ? 600 : 400, found ? p.green : p.sub, { px + 46, y, pw - 46, 18 });
        y += 22;
    }
}

void MainComponent::SidePanel::runResult() {
    for (auto& id : m.runQueue) {
        const ItemDef* it = m.snap.item(id);
        if (it == nullptr || m.runStatus.count(id) == 0) continue;
        const auto s = m.statusOf(id);
        const auto noteOr = [&](const juce::String& other) { return s.note.isNotEmpty() ? s.note : other; };
        if (s.phase == ItemStatus::done) row(*it, { noteOr(m.runUninstall ? juce::String("Removed") : "Installed " + m.stateOf(*it).top), "Done", p.green, true });
        else if (s.phase == ItemStatus::failed) row(*it, { s.note, "Didn't work", p.redText, false, false, false, true });
        else row(*it, { noteOr("Not done"), "Cancelled", p.sub, false, false, true });
    }
}

} // namespace ada

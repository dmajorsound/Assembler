// See MainComponent.h: draws the header, the cards, the green bar and the footer. (The panel on the right: SidePanel.cpp)
#include "MainComponent.h"
#include "Util.h"

namespace ada {

static constexpr auto LEFT = juce::Justification::centredLeft;
static constexpr auto CENTRE = juce::Justification::centred;
static constexpr auto RIGHT = juce::Justification::centredRight;

void MainComponent::paint(juce::Graphics& g) {
    g.fillAll(Look::get().pal().bg);
    // (only the parts that have to be drawn again: see timerCallback)
    const auto mr = mainRect();
    if (g.clipRegionIntersects({ 0, 0, getWidth(), HEADER })) paintHeader(g);
    if (g.clipRegionIntersects(mr)) {
        paintCards(g);
        // a thin scroll bar for the cards when more apps are added than fit
        drawScrollBar(g, mr, mainContentH, mainScrollY, (float)mr.getRight() - 8);
    }
    if (g.clipRegionIntersects(sideRect())) paintSide(g);
    if (g.clipRegionIntersects({ 0, getHeight() - FOOTER, getWidth(), FOOTER })) paintFooter(g);
}

// ---- header ------------------------------------------------------------------------------------------------------------

void MainComponent::paintHeader(juce::Graphics& g) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    if (auto* icon = L.appIcon()) icon->drawWithin(g, { (float)PAD, 16, 42, 42 }, juce::RectanglePlacement::centred, 1.0f);
    g.setColour(p.ink);
    g.setFont(L.sans(21.0f, 700));
    g.drawText("Assembler", 76, 16, 120, 42, LEFT, false);
    const bool canRefresh = mode != running && !offline;
    drawRefresh(g, refreshRect().toFloat(), (hovered(refresh) && canRefresh ? p.ink : p.sub).withMultipliedAlpha(canRefresh ? 1.0f : 0.4f));
    paintSearch(g);
    // the school: logo top right with its caption underneath
    const auto logo = L.logo();
    if (logo.isValid()) {
        const float h = 34.0f, w = h * (float)logo.getWidth() / (float)logo.getHeight();
        g.drawImage(logo, juce::Rectangle<float>((float)(getWidth() - PAD) - w, 11, w, h), juce::RectanglePlacement::centred);
    }
    g.setColour(p.sub);
    g.setFont(L.sans(11.0f));
    g.drawText("Audiotools Assembler for HTL Spengergasse", getWidth() - PAD - 300, 50, 300, 14, RIGHT, false);
    g.setColour(p.line);
    g.fillRect(0, HEADER - 1, getWidth(), 1);
}

// the search field: its frame, the magnifier, the x that empties it (the text itself is searchBox)
void MainComponent::paintSearch(juce::Graphics& g) {
    const auto& p = Look::get().pal();
    const auto sr = searchRect().toFloat();
    const bool focus = searchBox.hasKeyboardFocus(true);
    g.setColour(focus ? p.accent : p.line);
    g.drawRoundedRectangle(sr.reduced(0.75f), 10.0f, 1.5f);

    const float mx = sr.getX() + 12, my = sr.getCentreY();
    juce::Path lens;
    lens.addEllipse(mx, my - 7, 11, 11);
    lens.startNewSubPath(mx + 9.5f, my + 3.5f); lens.lineTo(mx + 14, my + 8);
    g.setColour(focus ? p.accent : p.sub);
    g.strokePath(lens, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    if (searchBox.getText().isEmpty()) return;
    const juce::Rectangle<float> clear(sr.getRight() - 32, sr.getY() + 7, 24, 24);
    g.setColour(p.line); g.fillEllipse(clear);
    const auto c = clear.getCentre();
    juce::Path x;
    x.startNewSubPath(c.x - 4, c.y - 4); x.lineTo(c.x + 4, c.y + 4);
    x.startNewSubPath(c.x + 4, c.y - 4); x.lineTo(c.x - 4, c.y + 4);
    g.setColour(p.sub);
    g.strokePath(x, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// ---- cards -------------------------------------------------------------------------------------------------------------

void MainComponent::paintCards(juce::Graphics& g) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    juce::Graphics::ScopedSaveState ss(g);
    g.reduceClipRegion(mainRect());
    g.setOrigin(0, HEADER - mainScrollY);
    if (!barBox.isEmpty() && g.clipRegionIntersects(barBox)) paintBar(g);
    g.setColour(p.sub);
    g.setFont(L.sans(11.5f, 700));
    for (auto& h : heads) g.drawText(h.title, h.r.getX(), h.r.getY() + 9, h.r.getWidth(), 16, LEFT, true);
    for (auto& b : boxes) if (g.clipRegionIntersects(b.r.getSmallestIntegerContainer())) paintCard(g, b.item, b.r);
    if (boxes.empty()) paintNoCards(g);
    else if (snap.problem.isNotEmpty() && mode == picking) {
        g.setColour(p.redText);
        g.setFont(L.sans(12.5f, 600));
        g.drawFittedText(snap.problem, PAD, mainContentH - 6, mainRect().getWidth() - 2 * PAD, 34, LEFT, 2);
    }
}

// nothing found, or nothing there (yet)
void MainComponent::paintNoCards(juce::Graphics& g) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const int w = mainRect().getWidth(), y = 90;
    const juce::String query = searchBox.getText().trim();
    if (query.isNotEmpty()) {
        g.setColour(p.ink); g.setFont(L.sans(16.0f, 700));
        g.drawText("Nothing found for \"" + query + "\"", 0, y, w, 24, CENTRE, true);
        g.setColour(p.sub); g.setFont(L.sans(13.5f));
        g.drawText("Try a shorter word, or search by what it does, for example \"eq\", \"noise\" or \"shortcuts\".", 0, y + 28, w, 22, CENTRE, true);
        return;
    }
    g.setColour(p.sub); g.setFont(L.sans(13.5f));
    g.drawText(snap.loading || detecting ? "Looking for what is available" + kEllipsis
               : snap.problem.isNotEmpty() ? snap.problem : juce::String("Nothing to show yet."), 40, y, w - 80, 44, CENTRE, true);
}

void MainComponent::paintCheckbox(juce::Graphics& g, juce::Rectangle<float> r, bool on, bool enabled, bool danger) {
    const auto& p = Look::get().pal();
    const float a = enabled ? 1.0f : 0.3f;
    if (on) {
        g.setColour((danger ? p.redText : p.accent).withMultipliedAlpha(a));
        g.fillRoundedRectangle(r, r.getWidth() * 0.25f);
        drawCheck(g, r.reduced(r.getWidth() * 0.2f), juce::Colours::white.withMultipliedAlpha(a), juce::jmax(1.4f, r.getWidth() * 0.1f));
    } else {
        g.setColour(p.sub.withMultipliedAlpha(a));
        g.drawRoundedRectangle(r.reduced(0.75f), r.getWidth() * 0.25f, 1.5f);
    }
}

// a card's status line: how the tool stands on this computer, during and after a run how the run goes for it
MainComponent::CardFooter MainComponent::cardFooter(const ItemDef& it, const ItemState& s) const {
    const auto& p = Look::get().pal();
    const auto run = runStatus.find(it.id);
    if (mode == picking || mode == confirm || run == runStatus.end()) return { s.status, s.colour(p), s.check, s.update };
    switch (run->second.phase) {
        case ItemStatus::waiting:     return { "Waiting", p.sub };
        case ItemStatus::downloading: return { "Downloading " + juce::String(juce::roundToInt(juce::jmax(0.0, run->second.progress) * 100)) + "%", p.accent };
        case ItemStatus::installing:  return { (runUninstall ? "Removing" : "Working") + kEllipsis, p.accent };
        case ItemStatus::done:        return { runUninstall ? "Removed" : "Done", p.green, true };
        case ItemStatus::failed:      return { "Didn't work", p.redText };
        case ItemStatus::cancelled:   break;
    }
    return { "Cancelled", p.sub };
}

void MainComponent::paintCard(juce::Graphics& g, int index, juce::Rectangle<float> r) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const auto& it = itemAt(index);
    const auto s = stateOf(it);
    const bool choosing = mode == picking, removing = scope == rmScope && choosing;
    const bool clickable = cardClickable(it);
    const bool on = choosing && clickable && isTicked(it);
    const bool hover = clickable && hovered(card, index);
    const auto accent = removing ? p.redText : p.accent;
    const float k = cardScale;

    g.setColour(on ? accent.withAlpha(!removing && L.isDark() ? 0.14f : 0.07f) : hover ? p.accent.withAlpha(L.isDark() ? 0.08f : 0.05f) : p.bg);
    g.fillRoundedRectangle(r, 12 * k);
    // the frame: blue when ticked, red when there is an update, green when it is on this computer and needs nothing
    g.setColour(on ? accent : (choosing && s.update) ? p.redText : (choosing && s.check) ? p.green : p.line);
    g.drawRoundedRectangle(r.reduced(0.75f), 12 * k, 1.5f);

    drawThumb(g, iconOf(it.id), { r.getX() + 12 * k, r.getY() + 12 * k, 54 * k, 54 * k }, 13 * k);
    const float cb = juce::jmax(13.0f, 20 * k);
    paintCheckbox(g, { r.getRight() - 9 * k - cb, r.getY() + 9 * k, cb, cb }, on, clickable, removing);

    g.setColour(p.ink);
    g.setFont(L.sans(juce::jmax(10.0f, 14 * k), 700));
    g.drawText(it.name, juce::Rectangle<float>(r.getX() + 12 * k, r.getY() + 72 * k, r.getWidth() - 20 * k, 20 * k), LEFT, true);
    g.setColour(p.sub);
    g.setFont(L.sans(juce::jmax(9.0f, 11.5f * k)));
    g.drawFittedText(it.what, juce::Rectangle<float>(r.getX() + 12 * k, r.getY() + 93 * k, r.getWidth() - 20 * k, 30 * k).toNearestInt(),
                     juce::Justification::topLeft, 2, 1.0f);

    // footer: status left, newest version right
    const auto status = cardFooter(it, s);
    const float h = 18 * k, y = r.getBottom() - 8 * k - h, right = r.getRight() - 10 * k;
    const auto versionFont = L.mono(juce::jmax(9.0f, 11.0f * k));
    const bool showVersion = k >= 0.72f && s.top.isNotEmpty();
    const float vw = showVersion ? textW(versionFont, s.top) + 2 : 0.0f;
    float x = r.getX() + 12 * k;
    if (status.dot) { g.setColour(p.red); g.fillEllipse(x, y + h / 2 - 3.5f * k, 7 * k, 7 * k); x += 12 * k; }
    if (status.check) { drawCheck(g, { x, y + h / 2 - 5.5f * k, 12 * k, 11 * k }, status.colour, 1.6f); x += 16 * k; }
    g.setColour(status.colour);
    g.setFont(L.sans(juce::jmax(9.0f, 11.5f * k), 600));
    g.drawText(status.text, juce::Rectangle<float>(x, y, right - vw - 4 - x, h), LEFT, true);
    if (showVersion) {
        g.setColour(p.sub);
        g.setFont(versionFont);
        g.drawText(s.top, juce::Rectangle<float>(right - vw, y, vw, h), RIGHT, false);
    }
}

// ---- the green bar -----------------------------------------------------------------------------------------------------

void MainComponent::paintBar(juce::Graphics& g) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const auto spec = barSpec();
    const auto box = barBox.toFloat();
    g.setColour(p.green.withAlpha(L.isDark() ? 0.12f : 0.08f));
    g.fillRoundedRectangle(box, 10.0f);
    g.setColour(p.green);
    g.drawRoundedRectangle(box.reduced(0.75f), 10.0f, 1.5f);

    float right = box.getRight() - 8;   // where the buttons (or the progress) begin
    for (auto& h : hits) {
        if (h.kind != barGo && h.kind != barLater && h.kind != barNotes) continue;
        const auto r = h.r.toFloat();
        const bool hover = hovered(h.kind);
        right = juce::jmin(right, r.getX() - 4);
        g.setFont(L.sans(13.0f, h.kind == barGo ? 700 : 600));
        if (h.kind == barGo) {
            g.setColour((L.isDark() ? juce::Colour(0xff2f9a62) : juce::Colour(0xff2b8f5a)).withMultipliedAlpha(hover ? 0.88f : 1.0f));
            g.fillRoundedRectangle(r, 7.0f);
            g.setColour(juce::Colours::white);
            g.drawText(spec.goLabel, r, CENTRE, false);
        } else if (h.kind == barLater) {
            g.setColour(hover ? p.ink : p.sub);
            // Bernd's message: Update or Cancel (a newer Assembler: Update or Later)
            g.drawText(barKind() == bernd ? "Cancel" : "Later", r, CENTRE, false);
        } else {
            g.setColour(hover ? p.ink : p.green);
            g.drawText("What's new", r, CENTRE, false);
        }
    }
    if (spec.progress) {
        const juce::Rectangle<float> bar(box.getRight() - 16 - 150, box.getCentreY() - 3, 150, 6);
        g.setColour(p.barBg); g.fillRoundedRectangle(bar, 3);
        g.setColour(p.green);
        if (spec.indeterminate) {   // a short piece runs back and forth
            const float phase = (float)((juce::Time::getMillisecondCounter() % 1100) / 1100.0);
            const float there = phase < 0.5f ? phase * 2 : (1 - phase) * 2;
            g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * 0.4f).withX(bar.getX() + bar.getWidth() * 0.6f * there), 3);
        } else g.fillRoundedRectangle(bar.withWidth((float)(bar.getWidth() * spec.prog)), 3);
        right = bar.getX() - 12;
    }
    const float x = box.getX() + 14, w = right - x - 8;
    const auto bold = L.sans(13.0f, 700);
    const float bw = textW(bold, spec.bold);
    g.setColour(p.ink);
    g.setFont(bold);
    g.drawText(spec.bold, juce::Rectangle<float>(x, box.getY(), juce::jmin(bw + 2, w), box.getHeight()), LEFT, true);
    if (w > bw + 20) {
        g.setFont(L.sans(13.0f));
        g.drawText(spec.rest, juce::Rectangle<float>(x + bw, box.getY(), w - bw, box.getHeight()), LEFT, true);
    }
}

// ---- footer --------------------------------------------------------------------------------------------------------------

static const char* const kSchool = "HTL Spengergasse";

juce::Rectangle<float> MainComponent::schoolRect() const {
    const float w = textW(Look::get().sans(11.5f), kSchool);
    return { (float)(getWidth() - PAD) - w, (float)(getHeight() - FOOTER + 1), w, (float)FOOTER - 1 };
}

MainComponent::FooterNote MainComponent::footerNote() const {
    FooterNote n;
    if (!self) return n;
    const auto& L = Look::get();
    const auto& p = L.pal();
    const juce::String v = shownVersion(self->tag());
    n.colour = p.ink;
    switch (self->state()) {
        case SelfUpdate::asking:      return n;
        case SelfUpdate::upToDate:    n.text = "Assembler is up to date"; n.colour = p.sub; n.mark = FooterNote::okMark; break;
        case SelfUpdate::newerOut:    n.text = "Assembler " + v + " is out"; n.mark = FooterNote::blink; n.clickable = true; break;
        case SelfUpdate::downloading: n.text = "Downloading " + v + kEllipsis + " " + juce::String(juce::roundToInt(juce::jmax(0.0, self->progress()) * 100)) + "%"; n.mark = FooterNote::ring; break;
        case SelfUpdate::downloaded:  n.text = v + " downloaded"; n.mark = FooterNote::solid; n.clickable = true; break;
        case SelfUpdate::installing:  n.text = "Installing " + v + kEllipsis; n.mark = FooterNote::ring; break;
        case SelfUpdate::failed:      n.text = "Update failed"; n.colour = p.redText; n.mark = FooterNote::solid; n.clickable = true; break;
    }
    const float w = textW(L.sans(11.5f, n.mark == FooterNote::okMark ? 400 : 600), n.text);
    n.place = schoolRect().withX(schoolRect().getX() - 22 - w).withWidth(w);
    return n;
}

void MainComponent::paintFooter(juce::Graphics& g) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const int y = getHeight() - FOOTER;
    g.setColour(p.line);
    g.fillRect(0, y, getWidth(), 1);
    g.setFont(L.sans(11.5f));
    g.setColour(p.sub);
    g.drawText("V " ADA_VERSION_SHOWN " - developed with AI assistance", PAD, y + 1, 320, FOOTER - 1, LEFT, false);
    const auto school = schoolRect();
    g.setColour(hovered(site) ? p.ink : p.sub);
    g.drawText(kSchool, school.withWidth(school.getWidth() + 2), LEFT, false);

    const auto n = footerNote();
    if (n.text.isEmpty()) return;
    g.setColour(n.colour);
    g.setFont(L.sans(11.5f, n.mark == FooterNote::okMark ? 400 : 600));
    g.drawText(n.text, n.place.withWidth(n.place.getWidth() + 2), LEFT, false);
    const float x = n.place.getX(), cy = (float)y + FOOTER / 2.0f + 0.5f;
    const juce::Rectangle<float> dot(x - 13.0f, cy - 4.0f, 8, 8);
    switch (n.mark) {
        case FooterNote::noMark: break;
        case FooterNote::okMark: drawCheck(g, { x - 15, cy - 5.5f, 12, 11 }, p.green, 1.6f); break;
        case FooterNote::ring:   g.setColour(p.red); g.drawEllipse(dot, 1.5f); break;
        case FooterNote::blink:  if (!blinkOn) break; [[fallthrough]];
        case FooterNote::solid:  g.setColour(p.red); g.fillEllipse(dot); break;
    }
}

} // namespace ada

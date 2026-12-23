// See Draw.h.
#include "Draw.h"

namespace ada {

juce::String counted(int n, const char* word) { return juce::String(n) + " " + word + (n == 1 ? "" : "s"); }

float textW(const juce::Font& f, const juce::String& s) { return juce::GlyphArrangement::getStringWidth(f, s); }

float para(juce::Graphics* g, const juce::String& text, float size, juce::Colour c, float x, float y, float w, bool boldAll) {
    const auto& L = Look::get();
    juce::AttributedString a;
    a.setWordWrap(juce::AttributedString::byWord);
    const auto reg = L.sans(size, boldAll ? 700 : 400), bold = L.sans(size, 700);
    const auto parts = juce::StringArray::fromTokens(text, "*", "");
    bool inBold = text.startsWithChar('*');
    for (auto& part : parts)
        if (part.isNotEmpty()) { a.append(part, inBold ? bold : reg, c); inBold = !inBold; }
    juce::TextLayout tl;
    tl.createLayout(a, w);
    if (g != nullptr) tl.draw(*g, { x, y, w, tl.getHeight() + 2 });
    return tl.getHeight();
}

int numberedSteps(juce::Graphics* g, const Steps& steps, int x, int y, int w) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    const float tx = (float)x + 32, tw = (float)(w - 32);
    int yy = y, num = 1;
    for (auto& [title, detail] : steps) {
        const float th = para(nullptr, title, 13.5f, p.ink, 0, 0, tw);
        const float dh = detail.isEmpty() ? 0.0f : para(nullptr, detail, 12.5f, p.sub, 0, 0, tw);
        if (g != nullptr) {
            const juce::Rectangle<float> c((float)x, (float)yy + 2, 22, 22);
            g->setColour(p.accent); g->drawEllipse(c.reduced(0.75f), 1.5f);
            g->setFont(L.sans(12.0f, 700)); g->drawText(juce::String(num), c, juce::Justification::centred, false);
            para(g, title, 13.5f, p.ink, tx, (float)yy + 3, tw);
            if (dh > 0) para(g, detail, 12.5f, p.sub, tx, (float)yy + 5 + th, tw);
        }
        yy += juce::jmax(24, (int)(th + dh) + 4) + 10;
        num++;
    }
    return yy - y;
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

void drawThumb(juce::Graphics& g, const juce::Image& icon, juce::Rectangle<float> r, float radius) {
    const auto& p = Look::get().pal();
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

void drawOutlineButton(juce::Graphics& g, juce::Rectangle<int> r, const juce::String& label, float textSize, bool hover) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    g.setColour(p.line);
    g.drawRoundedRectangle(r.toFloat().reduced(0.6f), 8.0f, 1.2f);
    g.setColour(p.ink.withMultipliedAlpha(hover ? 0.8f : 1.0f));
    g.setFont(L.sans(textSize, 700));
    g.drawText(label, r, juce::Justification::centred, false);
}

void drawAccentFrame(juce::Graphics& g, juce::Rectangle<float> r, bool hover) {
    const auto& p = Look::get().pal();
    g.setColour(p.accent);
    g.drawRoundedRectangle(r.reduced(0.6f), 8.0f, 1.2f);
    if (hover) { g.setColour(p.accent.withAlpha(0.07f)); g.fillRoundedRectangle(r.reduced(1.0f), 7.5f); }
}

void drawCardOverWindow(juce::Graphics& g, juce::Rectangle<int> card) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    g.setColour(juce::Colours::black.withAlpha(L.isDark() ? 0.55f : 0.28f));
    g.fillAll();
    juce::DropShadow(juce::Colours::black.withAlpha(0.22f), 28, { 0, 8 }).drawForRectangle(g, card);
    g.setColour(p.bg);
    g.fillRoundedRectangle(card.toFloat(), 14.0f);
    g.setColour(p.line);
    g.drawRoundedRectangle(card.toFloat().reduced(0.5f), 14.0f, 1.0f);
}

void drawCardHead(juce::Graphics& g, const juce::String& title, const juce::String& sub, int x, int y, int w) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    g.setColour(p.ink); g.setFont(L.sans(20.0f, 700));
    g.drawText(title, x + 54, y - 1, w - 54, 24, juce::Justification::centredLeft, true);
    g.setColour(p.sub); g.setFont(L.sans(13.0f));
    g.drawText(sub, x + 54, y + 22, w - 54, 18, juce::Justification::centredLeft, true);
}

void drawScrollBar(juce::Graphics& g, juce::Rectangle<int> area, int contentH, int scrollY, float x) {
    if (contentH <= area.getHeight() || area.getHeight() <= 0) return;
    const float frac = (float)area.getHeight() / (float)contentH;
    const float h = juce::jmax(30.0f, area.getHeight() * frac);
    const float y = (float)area.getY() + (area.getHeight() - h) * ((float)scrollY / (float)juce::jmax(1, contentH - area.getHeight()));
    g.setColour(Look::get().pal().sub.withAlpha(0.35f));
    g.fillRoundedRectangle(x, y + 3, 4, h - 6, 2);
}

void styleTextBox(juce::TextEditor& box, const juce::Font& font, const juce::String& whenEmpty) {
    const auto& p = Look::get().pal();
    box.setFont(font);
    box.setColour(juce::TextEditor::textColourId, p.ink);
    box.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    box.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    box.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    box.setColour(juce::TextEditor::highlightColourId, p.accent.withAlpha(0.3f));
    box.setColour(juce::TextEditor::highlightedTextColourId, p.ink);
    box.setColour(juce::CaretComponent::caretColourId, p.accent);
    box.applyColourToAllText(p.ink, true);
    box.setTextToShowWhenEmpty(whenEmpty, p.sub);
}

} // namespace ada

// See NoteLayer.h.
#include "NoteLayer.h"

namespace ada {

static constexpr int PAD_X = 32, COLUMN_GAP = 36, HEAD_H = 40 + 12, BUTTON_H = 38;
static const char* const kOk = "OK, I will";

NoteLayer::NoteLayer(std::vector<NoteGroup> g) : groups(std::move(g)) { setWantsKeyboardFocus(true); }

// one column for a short note, two side by side when it has more than two groups (a first install of everything)
int NoteLayer::cardWidth() const { return juce::jmin(columns() == 2 ? 880 : 540, getWidth() - 80); }

int NoteLayer::columnWidth() const {
    const int inner = cardWidth() - 2 * PAD_X;
    return columns() == 2 ? (inner - COLUMN_GAP) / 2 : inner;
}

// one group: a line, the app's icon and name, the numbered steps
int NoteLayer::groupHeight(juce::Graphics* g, const NoteGroup& gr, int x, int y) const {
    const int w = columnWidth();
    int yy = y + 12;
    if (g != nullptr) {
        const auto& L = Look::get();
        const auto& p = L.pal();
        g->setColour(p.line); g->fillRect(x, yy, w, 1);
        drawThumb(*g, gr.icon, { (float)x, (float)yy + 14, 22, 22 }, 6.0f);
        g->setColour(p.ink); g->setFont(L.sans(13.5f, 700));
        g->drawText(gr.title, x + 32, yy + 14, w - 32, 22, juce::Justification::centredLeft, true);
    }
    yy += 14 + 28;
    yy += numberedSteps(g, gr.steps, x, yy, w);
    return yy - y;
}

void NoteLayer::place() {
    const int n = (int)groups.size();
    std::vector<int> heights;
    for (auto& gr : groups) heights.push_back(groupHeight(nullptr, gr, 0, 0));
    // two columns: the split that keeps the taller column as short as possible
    int split = n;
    if (columns() == 2) {
        int best = 1 << 30;
        for (int k = 1; k < n; k++) {
            int left = 0, right = 0;
            for (int i = 0; i < n; i++) (i < k ? left : right) += heights[(size_t)i];
            if (juce::jmax(left, right) < best) { best = juce::jmax(left, right); split = k; }
        }
    }
    int columnH[2] = { 0, 0 };
    groupAt.clear();
    for (int i = 0; i < n; i++) {
        const int col = i < split ? 0 : 1;
        groupAt.push_back({ PAD_X + col * (columnWidth() + COLUMN_GAP), 28 + HEAD_H + columnH[col] });
        columnH[col] += heights[(size_t)i];
    }
    const int buttonY = 28 + HEAD_H + juce::jmax(columnH[0], columnH[1]) + 14;
    const int w = cardWidth(), h = juce::jmin(buttonY + BUTTON_H + 26, getHeight() - 40);
    card = { (getWidth() - w) / 2, (getHeight() - h) / 2, w, h };
    for (auto& at : groupAt) at += card.getPosition();
    const int bw = (int)textW(Look::get().sans(13.0f, 700), kOk) + 48;
    button = { card.getRight() - PAD_X - bw, card.getY() + buttonY, bw, BUTTON_H };
}

void NoteLayer::paint(juce::Graphics& g) {
    const auto& L = Look::get();
    const auto& p = L.pal();
    drawCardOverWindow(g, card);
    const int x = card.getX() + PAD_X, y = card.getY() + 28;
    if (L.appIcon() != nullptr) L.appIcon()->drawWithin(g, { (float)x, (float)y, 40, 40 }, juce::RectanglePlacement::centred, 1.0f);
    drawCardHead(g, "Almost done", "Please do these steps now. Assembler can't do them for you.", x, y, card.getWidth() - 2 * PAD_X);
    for (size_t i = 0; i < groups.size(); i++) groupHeight(&g, groups[i], groupAt[i].x, groupAt[i].y);
    // the button, right, in dmajorsound blue
    g.setColour(hover ? p.accent.darker(0.12f) : p.accent);
    g.fillRoundedRectangle(button.toFloat(), 9.0f);
    g.setColour(juce::Colours::white); g.setFont(L.sans(13.0f, 700));
    g.drawText(kOk, button, juce::Justification::centred, false);
}

void NoteLayer::setHover(bool on) {
    if (on == hover) return;
    hover = on;
    repaint(button);
}

void NoteLayer::mouseMove(const juce::MouseEvent& e) {
    const bool on = button.contains(e.getPosition());
    setMouseCursor(on ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    setHover(on);
}

void NoteLayer::mouseUp(const juce::MouseEvent& e) {
    if (e.mouseWasClicked() && button.contains(e.getPosition()) && onClose) onClose();
}

bool NoteLayer::keyPressed(const juce::KeyPress& k) {
    if ((k == juce::KeyPress::returnKey || k == juce::KeyPress::escapeKey) && onClose) onClose();
    return true;
}

} // namespace ada

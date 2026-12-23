#pragma once
// The "Almost done" note after a run: a white card over the window (Assembler's own look, not a system alert) with the
// steps Assembler can't do: the apps' own steps, then restart REAPER and, for new plug-ins, the VST3 rescan.
// Why (Bernd's wish, 2026-12-14, PR #9, version 0.1.18 beta): before, this was the grey system alert "Almost done. Please
// do this now" with a warning icon. Now a card in Assembler's own look. Also shown after removing (2026-12-14, PR #11).
#include "Draw.h"
#include <functional>

namespace ada {

struct NoteGroup { juce::String title; juce::Image icon; Steps steps; };   // one app and its steps

// the layer that carries the note: over everything, takes the mouse and the keys until "OK, I will"
class NoteLayer final : public juce::Component {
public:
    explicit NoteLayer(std::vector<NoteGroup> groups);
    std::function<void()> onClose;
    juce::Rectangle<int> okButton() const { return button; }

    void paint(juce::Graphics& g) override;
    void resized() override { place(); }
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent&) override { setHover(false); }
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override {}
    bool keyPressed(const juce::KeyPress& k) override;

private:
    int cardWidth() const;
    int columns() const { return groups.size() > 2 ? 2 : 1; }
    int columnWidth() const;
    int groupHeight(juce::Graphics* g, const NoteGroup& gr, int x, int y) const;   // g == nullptr: only measures
    void place();
    void setHover(bool on);

    std::vector<NoteGroup> groups;
    // where everything is, worked out when the window's size is known (window coordinates)
    juce::Rectangle<int> card, button;
    std::vector<juce::Point<int>> groupAt;
    bool hover = false;
};

} // namespace ada

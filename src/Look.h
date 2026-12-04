#pragma once
// Assembler's look: the colors and fonts of the dmajorsound tools (Mulish + Red Hat Mono, built in), light and dark.
// Light is white with thin lines - no gray surfaces. The look follows the system unless the user picked one
// (a click on the Assembler icon: System -> Dark -> Light).
#include <juce_gui_basics/juce_gui_basics.h>

namespace ada {

struct Palette {
    juce::Colour bg, ink, sub, line, accent, red, redText, green, barBg;
};

class Look {
public:
    static Look& get();
    enum Mode { system = 0, dark = 1, light = 2 };
    Mode mode() const { return md; }
    void setMode(Mode m);                       // (kept in Assembler's settings)
    bool isDark() const;
    const Palette& pal() const { return isDark() ? darkPal : lightPal; }
    juce::String modeName() const;

    juce::Font sans(float size, int weight = 400) const;   // weight: 400 regular, 600 semibold, 700 bold
    juce::Font mono(float size) const;
    juce::Drawable* appIcon() const { return iconDrawable.get(); }
    juce::Image logo() const { return schoolLogo; }   // the HTL Spengergasse logo (the same in light and dark)

private:
    Look();
    Mode md = system;
    Palette lightPal, darkPal;
    juce::Typeface::Ptr regular, semibold, bold, monoFace;
    std::unique_ptr<juce::Drawable> iconDrawable;
    juce::Image schoolLogo;
};

// small drawings for the marks the fonts don't have: a check mark, an arrow, the refresh arrow
void drawCheck(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float thickness);
void drawArrowRight(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c);
void drawRefresh(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c);

} // namespace ada

#pragma once
// Assembler's drawing helpers, used by the window, the side panel and the cards over the window.
// Why its own file (2026-12-23, Bernd's wish: tidy up the code): the same few shapes (outlined button, white card, numbered
// steps, scroll bar ...) were written out again at every place that needs them. Now each one is drawn in one place.
// "g == nullptr" everywhere means: only measure, draw nothing. So measuring and drawing can never drift apart.
#include "Look.h"

namespace ada {

inline const juce::String kDash = juce::String(juce::CharPointer_UTF8("\xe2\x80\x93"));
inline const juce::String kDot = juce::String(juce::CharPointer_UTF8(" \xc2\xb7 "));
inline const juce::String kEllipsis = juce::String(juce::CharPointer_UTF8(" \xe2\x80\xa6"));     // after a space: "Looking ..."
inline const juce::String kDots = juce::String(juce::CharPointer_UTF8("\xe2\x80\xa6"));          // on a button: "Save log..."

// "1 item", "3 items"
juce::String counted(int n, const char* word);

float textW(const juce::Font& f, const juce::String& s);

// text with *bold* parts, wrapped; returns the height
float para(juce::Graphics* g, const juce::String& text, float size, juce::Colour c, float x, float y, float w, bool boldAll = false);

// a list of steps with a number in a circle: { title, detail }; returns the height
using Steps = std::vector<std::pair<juce::String, juce::String>>;
int numberedSteps(juce::Graphics* g, const Steps& steps, int x, int y, int w);

// an item's icon (without one: a box) with rounded corners and a thin frame
void drawThumb(juce::Graphics& g, const juce::Image& icon, juce::Rectangle<float> r, float radius);

// a quiet button: thin frame, dark text, a little lighter under the mouse
void drawOutlineButton(juce::Graphics& g, juce::Rectangle<int> r, const juce::String& label, float textSize, bool hover);
// the thin blue frame of the small buttons between the steps (the text is the caller's)
void drawAccentFrame(juce::Graphics& g, juce::Rectangle<float> r, bool hover);

// the window behind goes quiet and a white card lies on top (the "Almost done" note, the help cards)
void drawCardOverWindow(juce::Graphics& g, juce::Rectangle<int> card);
// the head of such a card: a title and one line below (the caller draws the 40 px icon at x, y)
void drawCardHead(juce::Graphics& g, const juce::String& title, const juce::String& sub, int x, int y, int w);

// a thin scroll bar at x, inside an area that shows a part of a longer content; nothing when everything fits
void drawScrollBar(juce::Graphics& g, juce::Rectangle<int> area, int contentH, int scrollY, float x);

// a text field in Assembler's colors, without a frame of its own
void styleTextBox(juce::TextEditor& box, const juce::Font& font, const juce::String& whenEmpty);

} // namespace ada

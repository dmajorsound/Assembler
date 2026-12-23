#pragma once
// What a tool's card says: the newest version, and how it stands on this computer (not installed, update, up to date ...).
// Why its own file (2026-12-23, Bernd's wish: tidy up the code): these rules only need the list, the newest versions and what
// is installed, not the window. The window works them out once whenever something changed and then only looks them up.
#include "Installed.h"
#include "Look.h"

namespace ada {

struct ItemState {
    enum Tone { quiet, action, good, problem };   // the color of the status: gray, blue, green, red
    juce::String top;              // the newest version, as shown on the card ("" = nothing to show)
    juce::String status;           // "Not installed", "Update", "Up to date" ...
    Tone tone = quiet;
    bool update = false;           // the red dot: there is something newer
    bool check = false;            // the green check mark: installed, nothing to do
    bool available = false;        // there is a download for this computer
    bool needed = false;           // not here yet, or an update

    bool canInstall() const { return available && needed; }
    juce::Colour colour(const Palette& p) const;
};

// r: what is newest (nullptr = not asked yet), in: what is here (nullptr = not looked yet), looking: still looking around
ItemState itemState(const ItemDef& it, const Remote* r, const InstalledInfo* in, bool looking);

} // namespace ada

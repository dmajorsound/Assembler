#pragma once
// What Assembler knows about single tools: the steps a student has to do by hand after installing, extra words for the
// search, and where the apps are that Assembler opens itself.
#include "Draw.h"
#include "Manifest.h"

namespace ada {

// true on Windows (for texts; anything that needs the system's own functions uses #if)
bool onWindows();

// What to do after an item was installed (built in; items with other ids simply have none)
struct Guide {
    juce::String title;
    bool open = false;             // with a button that opens the app
    bool watch = false;            // Assembler looks whether the plug-ins arrived and ticks the last step
    Steps steps;
};
const Guide* guideFor(const juce::String& id);

// where the VST3 rescan is in REAPER
juce::String rescanPath();

// extra words the search knows (besides name, what and category)
juce::String tagsFor(const ItemDef& it);

// the apps Assembler opens, or an empty File when they aren't on this computer
juce::File kiloheartsInstaller();
juce::File soundlyApp();

} // namespace ada

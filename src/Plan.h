#pragma once
// What one run does: the picked items and how each of them is going.
// (2026-12-23, Bernd's wish "clean up the code": one file for each job; before, all of it was in Runner.cpp)
#include "Manifest.h"

namespace ada {

struct PlanItem {
    ItemDef item;
    Remote remote;
    KnownTool known;                 // the dmajorsound tools: how Collector drives their installer
    bool isKnown = false;
    juce::StringArray on;            // known tools: the installer's choices to switch on (the picked formats)
    juce::StringArray choices;       // known tools: every choice the installer has
};

struct Plan {
    std::vector<PlanItem> items;
    bool backup = false;             // back up REAPER's settings first
    juce::File backupDir;            // where the student wants the backups (asked before the run starts)
    bool keepOwnKeys = true;         // merging shortcuts keeps the student's own
    bool uninstall = false;          // take the items off this computer instead of installing them
};

struct ItemStatus {
    enum Phase { waiting, downloading, installing, done, failed, cancelled };
    Phase phase = waiting;
    double progress = 0.0;           // downloading: 0..1, -1 = size unknown
    juce::String note;               // failed: the reason; done: a short note ("Saved in the backup folder")
};

// The file name Assembler gives an item's download ("<id>.dmg", "<id>.exe" ...)
juce::String downloadName(const PlanItem& it);
// The file name a REAPER extension gets in UserPlugins (the name from the link when it is a plain one)
juce::String extensionName(const PlanItem& it);

// Alfred 0.55 or newer is installed: the old Enhance model files (Restore, Sidon) are deleted afterwards (see Plan.cpp)
bool dropsOldEnhance(const PlanItem& it);
const juce::StringArray& oldEnhanceFiles();

// the folder Assembler downloads into
juce::File workFolder();

} // namespace ada

#pragma once
// Everything Assembler does with REAPER's own folder: where it is, a backup of the student's settings, Bernd's files copied
// into the right places, and Bernd's shortcuts merged into the student's reaper-kb.ini.
#include <juce_core/juce_core.h>

namespace ada {

// REAPER's resource folder: ~/Library/Application Support/REAPER (macOS), %APPDATA%\REAPER (Windows).
// A portable REAPER keeps its own folder: then Assembler uses the folder Bernd's target names without {REAPER}.
juce::File reaperFolder();

// a target from the manifest ("{REAPER}/KeyMaps", "~/Documents/...") as a folder on this computer.
// Only folders inside the student's home folder are allowed (Bernd's files never need administrator rights).
// Returns an invalid file (juce::File()) when the target isn't allowed.
juce::File resolveTarget(const juce::String& target);

// Copies REAPER's settings (the ini files, KeyMaps, MenuSets and the Scripts folder) into one zip file in
// the folder the student picked for backups. Returns the zip, or an invalid file when there's nothing to back up or it didn't work.
juce::File backupReaperSettings(juce::String& error, const juce::File& folder);

// Merges Bernd's shortcut lines (a .ReaperKeyMap or reaper-kb.ini text) into the student's reaper-kb.ini text.
//   KEY lines   one key in one section has one action: Bernd's line replaces the student's - unless keepOwn is on and
//               the student's line is their own (not one Assembler wrote the last time)
//   SCR / ACT   scripts and custom actions: Bernd's version replaces the one with the same id
//   other       added when missing
// Lines Assembler wrote the last time (previous) that Bernd's new file no longer has are taken out again.
// written: the lines of Bernd's file that are in the result now (Assembler keeps them for the next merge).
juce::String mergeKeymap(const juce::String& existing, const juce::String& incoming, bool keepOwn,
                         const juce::StringArray& previous, juce::StringArray& written);

// The keymap file REAPER reads its shortcuts from
juce::File reaperKb();

} // namespace ada

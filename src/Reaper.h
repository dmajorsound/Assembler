#pragma once
// Everything Assembler does with REAPER's own folder: where it is, a backup of the student's settings, Bernd's files copied
// into the right places, and Bernd's shortcuts merged into the student's reaper-kb.ini.
#include <juce_core/juce_core.h>
#include <vector>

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

// REAPER's license: the key text in reaper-license.rk in REAPER's folder. REAPER reads it when it starts and needs no
// online activation, so writing this file is all REAPER's own "paste your license" does.
// Rationale (2026-12-21, request): Bernd gives his students the license key and wants an optional button in Assembler
// to enter it, so REAPER stops asking. Assembler only writes the key the student pastes or picks: the key itself is
// never in the manifest, the repository or the website, because all three are public.
juce::File reaperLicenseFile();
bool reaperLicensed();   // the license file is there and not empty
// Checks the pasted text (or the text of a chosen .rk file) and writes it as REAPER's license.
// Returns "" when it worked, else one sentence for the student. A license that is already there is kept as
// reaper-license.rk.old, so nothing is lost when someone pastes the wrong text.
juce::String writeReaperLicense(const juce::String& text);

// ---- ReaPack's package lists ("repositories") ------------------------------------------------------------------------
// Rationale (2026-12-21, Bernd's decision on the card "Beides: Paket plus Listen"): the scripts in Bernd's config package
// come from ReaPack lists (ReaTeam, MPL, X-Raym, ...). The package keeps bringing the scripts (there at once, also
// offline), and ReaPack gets Bernd's lists too, so it can keep the scripts up to date. Rejected: copying the package's
// reapack.ini over the student's one (what happened up to 0.1.20): it threw away lists the student had added.
struct ReaPackList {
    juce::String name, url;
    bool on = true;             // enabled in ReaPack
    bool autoinstall = true;    // ReaPack installs new packages of this list by itself when it synchronizes
};
juce::File reapackIni();   // REAPER's folder/reapack.ini
// the lists in a reapack.ini text ([remotes] remoteN=name|url|enabled|autoinstall)
std::vector<ReaPackList> readReaPackLists(const juce::String& ini);
// Puts Bernd's lists into the student's reapack.ini text and returns the new text:
//   - a list with the same name (case ignored) or the same address is replaced by Bernd's
//   - the student's own lists stay
//   - lists Assembler wrote the last time (previous, names) that Bernd no longer has are taken out again
//   - the other sections (ReaPack's own settings, window places) stay; an empty text gets ReaPack's settings
//     version=4, so ReaPack doesn't show its first-start window and put its default lists back
// written: the names of Bernd's lists (Assembler keeps them for the next time).
juce::String mergeReaPackIni(const juce::String& current, const std::vector<ReaPackList>& lists, const juce::StringArray& previous,
                             juce::StringArray& written);

// Puts a REAPER configuration package (.ReaperConfigZip) into REAPER's folder rf, so nobody has to import it.
//   - files that belong to the computer or to the person who made the package are never taken over
//   - reaper.ini comes without the maker's own folders, recent files and audio device
//   - reaper-kb.ini is merged with mergeKeymap (keepOwnKeys, previousKb), not replaced: the student's own shortcuts
//     are treated the same way as with Bernd's shortcut files
//   - reapack.ini: only the package's lists are merged in with mergeReaPackIni (previousRp), the rest of the student's
//     ReaPack settings stays (2026-12-21, Bernd's decision "Beides: Paket plus Listen"); lists named in
//     rpFromAdmin (put in from Bernd's admin with ReaPack) are left as they are, the admin has the last word on them
//   - what the student had is copied into backup first (when backup is a valid folder)
// work: a folder Assembler may unpack into.
struct ConfigResult {
    int taken = 0;                 // files put into REAPER's folder
    juce::String problem;          // "" = it worked
    juce::StringArray leftOut;     // files whose path is too long for Windows
    bool kbMerged = false;         // the package had shortcuts (reaper-kb.ini)
    juce::StringArray kbWritten;   // then: the shortcut lines of the package that are in reaper-kb.ini now
    bool rpMerged = false;         // the package had ReaPack lists (reapack.ini)
    juce::StringArray rpWritten;   // then: the names of those lists
};
// folder + name (with "/") is longer than Windows allows
bool tooLongForWindows(const juce::String& folder, const juce::String& name);
ConfigResult applyConfigZip(const juce::File& zipFile, const juce::File& rf, const juce::File& backup, const juce::File& work,
                            bool keepOwnKeys, const juce::StringArray& previousKb, const juce::StringArray& previousRp = {},
                            const juce::StringArray& rpFromAdmin = {});

// is REAPER open right now? (Its settings and its own setup have to wait then.)
bool reaperIsRunning();

} // namespace ada

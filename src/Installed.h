#pragma once
// What is on this computer, and in which version. Assembler looks in three places:
//   - the dmajorsound tools (Ahh!, Alfred, Binocular, OLAAF): exactly like Collector - the plug-in files, the package
//     receipts (macOS) or the setup's uninstall entry (Windows)
//   - other items with a "detect" hint in the manifest: the package receipt or the app in Applications (macOS), the
//     entry in the Apps list (Windows)
//   - Assembler's own record of what it installed (the version, the file at the link, the revision of Bernd's files)
#include "Manifest.h"

namespace ada {

// What Assembler itself installed for an item (kept in Assembler's settings)
struct Record {
    bool exists = false;
    juce::String version;          // the version it installed ("" = unknown)
    juce::String stamp;            // url + auto: the file at the link when Assembler downloaded it
    int rev = 0;                   // files: the revision it copied
    juce::StringArray files;       // files: where it put them
    juce::StringArray kbLines;     // files + merge: the shortcut lines it wrote into reaper-kb.ini
    juce::StringArray configs;     // files: the REAPER configuration packages it put into REAPER's folder (names)
    juce::StringArray reapackLists; // ReaPack and config packages: the names of the ReaPack lists it put into reapack.ini
};
Record readRecord(const juce::String& id);
void writeRecord(const juce::String& id, const Record& r);
void removeRecord(const juce::String& id);

struct InstalledInfo {
    bool present = false;
    juce::String version;          // "" = there, but the version is unknown
    juce::StringArray formats;     // plug-ins: the formats found ("vst3", "au", "clap")
    Record record;                 // Assembler's own record
    juce::Time since;              // found on the computer: when it was put there (juce::Time() = unknown)
};

// When a file or folder was put on this computer: the package receipt's install time (macOS), else when it was added
// to its folder (macOS), else the later of its creation and last change. Run it from a background thread.
juce::Time installTime(const juce::File& f);

// (runs pkgutil on the Mac: call it from a background thread)
InstalledInfo detectInstalled(const ItemDef& it, const KnownTool* known);

// Windows: where Assembler keeps the Kilohearts Installer app (the student's own apps folder, no administrator rights).
// Why (2026-12-22, bug): see keepKilohearts in Runner.cpp.
juce::File kiloheartsCopy();

// the plug-in folders of this system: format -> folder
std::map<juce::String, juce::File> pluginFolders(bool userLevel);
// plug-in files whose name contains the words (spaces, dashes, case ignored); the formats found are added to "formats"
// Pro Tools (AAX) files with those words in their name: only for removing them, never installed
juce::Array<juce::File> aaxByName(const juce::String& hint);
juce::Array<juce::File> pluginsByName(const juce::String& hint, juce::StringArray* formats = nullptr);
juce::String pluginExtension(const juce::String& format);   // "vst3" -> ".vst3", "au" -> ".component"

} // namespace ada

#pragma once
// What Assembler offers: manifest.json from the Assembler repository (written by the admin page), read on every start - the copy from
// the last start, or the built-in one, when GitHub can't be reached. For every item Assembler then finds out what is newest:
//   a pasted link      Assembler asks the server about the file behind the link (or takes the version Bernd typed)
//   a GitHub release   the newest release and its installer for this system
//   Bernd's own files  the revision number in the manifest
// Three files (2026-12-23, Bernd's wish: tidy up the code): Manifest.cpp reads and checks the lists, Newest.cpp finds out what is
// newest, Catalog.cpp loads it all.
// Loads in the background; the window is told (onChange, on the message thread) whenever something arrived.
#include "Reaper.h"
#include "Vault.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <mutex>

namespace ada {

// One of Bernd's own files (REAPER shortcuts, menus, scripts ...): where it is in the repository, where it goes here
struct FileDef {
    juce::String name, path, sha256;
    juce::String url;              // a file on Bernd's own server (instead of a path in the repository)
    juce::String target;           // this system's folder, may start with {REAPER}
    juce::String mode;             // add | replace | merge | unzip
    juce::int64 size = 0;
};

// How Collector drives one of the dmajorsound installers (from Collector's tools.json): with it, Assembler installs
// Ahh!, Alfred, Binocular and OLAAF exactly like Collector does - only the picked plug-in formats, the right package.
struct KnownTool {
    juce::String repo;                    // GitHub repository name, e.g. "Ahhh"
    juce::String pkg;                     // macOS: the installer package inside the tool's .dmg
    juce::String receipt;                 // macOS: package id; plug-ins add ".vst3" / ".au" / ".clap"
    juce::String bundle;                  // plug-ins: the file name without extension (Ahh -> Ahh.vst3)
    juce::String file;                    // other tools: the file that shows it is installed
    juce::String appid;                   // Windows: Inno Setup AppId (the uninstall key is "<appid>_is1")
    bool admin = true;
    bool plugin = false;
    std::map<juce::String, juce::String> formats;   // format ("vst3", "au", "clap") -> the installer's choice
    juce::StringArray always;                       // choices that are always on
    bool valid = false;
};

struct ItemDef {
    juce::String id, name, what, group, kind, iconPath, manual;
    bool visible = true;
    bool here = true;                     // offered on this system

    juce::String source;                  // url | github | files
    juce::String detect;                  // url: auto (Assembler watches the link) | manual (Bernd types the version)
    juce::String version;                 // url + manual: the version Bernd typed; sws / reapack: the version he holds it at
    juce::String link;                    // url: this system's download link
    juce::String repo;                    // github: "owner/name"
    bool stableOnly = false;              // github: newest release without betas
    juce::String relVersion, relPage;     // github: the newest release as the admin page wrote it into the manifest (no question to GitHub then)
    std::vector<std::pair<juce::String, juce::int64>> relAssets;   // its downloads: link, size

    juce::String installType;             // macOS: pkg | dmg | zip | dylib   Windows: exe | msi | zip | dll
    juce::String winArgs;                 // Windows: the setup's silent switches
    bool admin = true;                    // needs administrator rights
    juce::String detectId;                // macOS: package id or app name; Windows: name in the Apps list

    std::vector<FileDef> files;           // files: Bernd's own files
    int rev = 0;                          // files: revision number (r1, r2 ...)

    // reapack: Bernd's ReaPack lists (admin, box of the ReaPack entry), put into reapack.ini with ReaPack
    // (2026-12-21, Bernd's decision "Beides: Paket plus Listen")
    std::vector<ReaPackList> reapackLists;

    juce::String knownRepo;               // github: the repository name, when it is one of the dmajorsound tools

    bool isPlugin() const { return kind == "plugin"; }
    bool isFiles() const { return source == "files"; }
    bool isExtensionFile() const { return installType == "dylib" || installType == "dll"; }   // one file for REAPER's UserPlugins folder
    bool goesIntoReaper() const { return isFiles() || isExtensionFile(); }                      // lives in REAPER's own folder
    // detectId can be a hint: "plugin Place it" (plug-in files with that name), "extension reaper_sws" (files in UserPlugins)
    juce::String pluginHint() const { return hint("plugin "); }
    juce::String extensionHint() const { return hint("extension "); }
    bool detectsPackage() const { return detectId.containsChar('.') && !detectId.endsWithIgnoreCase(".app") && !detectId.containsChar(' '); }   // (macOS: a package id, not an app's name)
    bool isWatchedLink() const { return source == "url" && detect != "manual"; }                // Assembler watches the file behind the link

private:
    juce::String hint(const char* word) const { return detectId.startsWithIgnoreCase(word) ? detectId.fromFirstOccurrenceOf(word, false, true).trim() : juce::String(); }
};

struct Message {
    bool show = false;
    juce::String title, body, notes, id;
};

struct Manifest {
    int revision = 0;
    Message message;
    // this school year's REAPER license and Soundly codes, locked per group (see Vault.h; admin page tab "Licenses")
    // Rationale (2026-12-21, request): first planned as a readable "soundlyCode"; Bernd then wanted the REAPER license and
    // separate codes for teachers and students managed in the admin tool too, so all of it went into the locked vault.
    Vault vault;
    std::vector<ItemDef> items;
};

// What is newest for one item
struct Remote {
    int state = 0;                        // 0 still asking, 1 known, 2 no answer
    juce::String version;                 // shown as "newest": "1.4.0", "r12", "" (a watched link has no number)
    juce::String stamp;                   // url + auto: what the server says about the file now
    juce::String asset;                   // the download for this system
    juce::String page;                    // release page (github)
    juce::int64 size = 0;                 // download size in bytes (0 = unknown)
    juce::String error;                   // why there's no answer
    juce::Time fileDate;                  // links and SWS: when the file online last changed (juce::Time() = unknown)
};

class Catalog : private juce::Thread, private juce::AsyncUpdater {
public:
    Catalog();
    ~Catalog() override;
    void refresh();                       // asks again (the refresh arrow)
    std::function<void()> onChange;

    // a copy of the current state, safe to use on the message thread
    struct Snapshot {
        Manifest manifest;
        std::map<juce::String, KnownTool> known;   // by repository name
        std::map<juce::String, Remote> remote;     // by item id
        std::map<juce::String, juce::Image> icons;
        bool loading = true;
        juce::String problem;             // a sentence for the user when GitHub can't be reached
        const ItemDef* item(const juce::String& id) const;
        const KnownTool* knownFor(const ItemDef& it) const;   // Collector's description of this item, if it is one of the dmajorsound tools
    };
    Snapshot snapshot() const;

    // parses manifest.json; items that don't pass the checks are left out
    static bool parse(const juce::String& json, Manifest& m);
    // parses Collector's tools.json into known tools (by repository name)
    static void parseKnown(const juce::String& json, std::map<juce::String, KnownTool>& known);
    // the newest releases of Bernd's tools as Collector's "Versions" action writes them (every 15 minutes, no GitHub limit)
    struct Newest { juce::String version, page; std::vector<std::pair<juce::String, juce::int64>> assets; };
    static void parseVersions(const juce::String& json, std::map<juce::String, Newest>& out);
    // the installer among a GitHub release's files for this system
    static bool assetFits(const juce::String& url, const ItemDef& it, bool known);
    // a package in a ReaPack package list (index.xml): newest stable version, its file for one system, when it went online
    // (wanted: one exact version, the one Bernd holds it at; empty = the newest stable one)
    static bool readReaPackIndex(const juce::String& xml, const juce::String& package, const juce::String& platform,
                                 juce::String& version, juce::String& link, juce::String& time, const juce::String& wanted = {});

private:
    void run() override;
    void handleAsyncUpdate() override;
    Remote fetch(const ItemDef& it, const std::map<juce::String, KnownTool>& known) const;   // (Newest.cpp)
    void loadIcon(const ItemDef& it);
    std::map<juce::String, Newest> newest;                 // by repository name (lower case); written by run(), then only read
    mutable std::mutex mu;
    Snapshot s;
};

} // namespace ada

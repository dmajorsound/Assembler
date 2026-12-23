#pragma once
// Small helpers used all over Assembler: version numbers, checks for text that comes from the network, quoting for the one
// shell script Assembler writes on the Mac, Assembler's settings file and its log.
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <functional>
#include <vector>

namespace ada {

// Where Assembler's data lives: manifest.json, the icons and Bernd's own files.
// The toolkit list and the icons the admin page publishes live on the website; the copy in the Assembler repository on GitHub
// is the fallback (and the home of older entries). The repository must be public: the app reads it without a login.
// (2026-12-08, version 0.1.7 beta)
constexpr const char* kServer = "https://dmajorsound.com/assembler/data/";
constexpr const char* kRaw = "https://raw.githubusercontent.com/dmajorsound/Assembler/main/";

// "v1.3.5", "0.52-beta", "1.4.0" -> {1, 3, 5}: the numbers of a version, at least three
std::vector<int> versionParts(const juce::String& v);
// is version a newer than version b? (a suffix like "-beta" is ignored: 0.52-beta == 0.52.0)
bool newer(const juce::String& a, const juce::String& b);
// a release tag as people read it: "v0.52-beta" -> "0.52 beta", "v1.4.0" -> "1.4.0"
juce::String shownVersion(const juce::String& tag);

// ---- checks for everything that comes from the network ----
// letters, digits and the given extra characters only, and not longer than maxLen
bool plain(const juce::String& s, int maxLen, const char* extra);
// ids in manifest.json: a-z, 0-9 and dash
bool plainId(const juce::String& s);
// a version tag: short, only letters, digits, dot, dash, underscore, plus
bool plainTag(const juce::String& t);
// text shown in the window: no control characters, not too long
bool shownText(const juce::String& s, int maxLen);
// an https address without odd characters: the vendors' download links, manuals, release pages
bool httpsUrl(const juce::String& u);
// a path inside the repository ("files/keys/FilmSound.ReaperKeyMap", "icons/ahh.png"): no "..", no odd characters
bool repoPath(const juce::String& p);

// quoting for /bin/sh: 'it'\''s' - safe for any text
juce::String shellQuote(const juce::String& s);

// Assembler's small settings file (look, formats, extras, what Assembler installed)
juce::PropertiesFile& settings();

// the log: Library/Logs/Assembler/Assembler.log on the Mac, %APPDATA%\Assembler\Assembler.log on Windows
juce::File logFile();
void logLine(const juce::String& s);
juce::String logPlace();   // the log's place as students read it

// "~/..." -> the home folder, "%APPDATA%\..." -> the roaming application data folder
juce::File expandPath(const juce::String& p);

// where apps are on the Mac: Applications, and the student's own Applications folder
juce::Array<juce::File> applicationFolders();

// Assembler's cache folder (downloads, the last manifest)
juce::File cacheFolder();

// does job(0) .. job(count - 1), several at the same time, and comes back when all are done. For waiting on the network:
// the jobs run on other threads.
void runInParallel(int count, int atOnce, const std::function<void(int)>& job);

// "Mon, 05 May 2025 13:52:29 GMT" (an HTTP date, as in Last-Modified) as a time; juce::Time() when it can't be read
juce::Time httpDate(const juce::String& s);

} // namespace ada

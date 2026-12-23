// See Util.h.
#include "Util.h"
#include <atomic>
#include <cstring>
#include <memory>
#include <mutex>

namespace ada {

std::vector<int> versionParts(const juce::String& v) {
    std::vector<int> r;
    int cur = -1;
    for (auto p = v.getCharPointer(); !p.isEmpty(); ++p) {
        const juce::juce_wchar ch = *p;
        if (ch >= '0' && ch <= '9') cur = (cur < 0 ? 0 : (cur < 100000 ? cur * 10 : cur)) + (int)(ch - '0');
        else if (cur >= 0) {
            r.push_back(cur);
            cur = -1;
            if (ch != '.') break;   // "1.1.0-beta": stop at the suffix
        }
    }
    if (cur >= 0) r.push_back(cur);
    while (r.size() < 3) r.push_back(0);
    return r;
}

bool newer(const juce::String& a, const juce::String& b) { return versionParts(a) > versionParts(b); }

juce::String shownVersion(const juce::String& tag) {
    juce::String s = tag.trim();
    if (s.startsWithIgnoreCase("v") && s.length() > 1 && juce::CharacterFunctions::isDigit(s[1])) s = s.substring(1);
    return s.replaceCharacter('-', ' ').replaceCharacter('_', ' ');
}

bool plain(const juce::String& s, int maxLen, const char* extra) {
    if (s.isEmpty() || s.length() > maxLen) return false;
    for (auto p = s.getCharPointer(); !p.isEmpty(); ++p) {
        const juce::juce_wchar c = *p;
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
                     || (c < 128 && c != 0 && std::strchr(extra, (int)c) != nullptr);
        if (!ok) return false;
    }
    return true;
}

bool plainId(const juce::String& s) {
    if (!plain(s, 40, "-")) return false;
    for (auto p = s.getCharPointer(); !p.isEmpty(); ++p)
        if (*p >= 'A' && *p <= 'Z') return false;
    return true;
}

bool plainTag(const juce::String& t) { return plain(t, 32, ".-_+"); }

bool shownText(const juce::String& s, int maxLen) {
    if (s.isEmpty() || s.length() > maxLen) return false;
    for (auto p = s.getCharPointer(); !p.isEmpty(); ++p) if (*p < ' ' || *p == 127) return false;
    return true;
}

bool httpsUrl(const juce::String& u) {
    if (!u.startsWith("https://") || u.length() < 12 || u.length() > 800) return false;
    for (auto p = u.getCharPointer(); !p.isEmpty(); ++p) {
        const juce::juce_wchar c = *p;
        if (c <= ' ' || c >= 127 || c == '"' || c == '\'' || c == '`' || c == '\\' || c == '<' || c == '>' || c == '^' || c == '|')
            return false;
    }
    const juce::String host = u.substring(8).upToFirstOccurrenceOf("/", false, false);
    return host.isNotEmpty() && !host.contains("@") && host.containsChar('.');
}

bool repoPath(const juce::String& p) {
    if (!plain(p, 200, "/._- ") || p.contains("..") || p.startsWith("/") || p.contains("//")) return false;
    return true;
}

juce::String shellQuote(const juce::String& s) { return "'" + s.replace("'", "'\\''") + "'"; }

juce::PropertiesFile& settings() {
    static juce::PropertiesFile pf([] {
        juce::PropertiesFile::Options o;
        o.applicationName = "Assembler"; o.folderName = "Assembler"; o.filenameSuffix = ".settings";
        o.osxLibrarySubFolder = "Application Support";
        return o;
    }());
    return pf;
}

juce::File logFile() {
#if JUCE_MAC
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Logs/Assembler/Assembler.log");
#else
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Assembler/Assembler.log");
#endif
}

juce::String logPlace() {
#if JUCE_WINDOWS
    return "%APPDATA%\\Assembler\\Assembler.log";
#else
    return "Library/Logs/Assembler/Assembler.log";
#endif
}

void logLine(const juce::String& s) {
    static std::mutex mu;
    std::lock_guard<std::mutex> l(mu);
    const juce::File f = logFile();
    f.getParentDirectory().createDirectory();
    if (f.getSize() > 2000000) f.deleteFile();   // keeps the log small
    f.appendText(juce::Time::getCurrentTime().formatted("%Y-%m-%d %H:%M:%S  ") + s + "\n");
}

void runInParallel(int count, int atOnce, const std::function<void(int)>& job) {
    // (juce::Thread, not std::thread: on the Mac it also tidies up what the system's network calls leave behind)
    struct Worker final : juce::Thread {
        Worker(std::atomic<int>& next, int count, const std::function<void(int)>& job)
            : juce::Thread("Assembler worker"), nextJob(next), jobs(count), doJob(job) { startThread(juce::Thread::Priority::normal); }
        ~Worker() override { waitForThreadToExit(-1); }
        void run() override { for (int i = nextJob++; i < jobs; i = nextJob++) doJob(i); }
        std::atomic<int>& nextJob;
        const int jobs;
        const std::function<void(int)>& doJob;
    };
    std::atomic<int> next { 0 };
    std::vector<std::unique_ptr<Worker>> workers;
    for (int i = 0; i < juce::jmin(count, atOnce); i++) workers.push_back(std::make_unique<Worker>(next, count, job));
    workers.clear();   // (waits for all of them)
}

juce::File expandPath(const juce::String& p) {
    if (p.startsWith("~/"))
        return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(p.substring(2));
    if (p.startsWithIgnoreCase("%APPDATA%\\"))
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile(p.substring(10).replaceCharacter('\\', juce::File::getSeparatorChar()));
    return juce::File(p);
}

juce::Array<juce::File> applicationFolders() {
    return { juce::File("/Applications"), juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Applications") };
}

juce::File cacheFolder() {
#if JUCE_MAC
    return juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Caches/at.spengergasse.ada");
#else
    return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("Assembler");
#endif
}

juce::Time httpDate(const juce::String& s) {
    // day-of-week, DD Mon YYYY HH:MM:SS GMT
    const auto t = juce::StringArray::fromTokens(s.fromFirstOccurrenceOf(",", false, false).trim(), " :", "");
    if (t.size() < 6) return {};
    static const char* months[] = { "jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec" };
    int month = -1;
    for (int i = 0; i < 12; i++) if (t[1].toLowerCase().startsWith(months[i])) month = i;
    const int day = t[0].getIntValue(), year = t[2].getIntValue(), h = t[3].getIntValue(), m = t[4].getIntValue(), sec = t[5].getIntValue();
    if (month < 0 || day < 1 || day > 31 || year < 1990 || year > 2200 || h > 23 || m > 59 || sec > 60) return {};
    return juce::Time(year, month, day, h, m, sec, 0, false);   // (GMT)
}

} // namespace ada

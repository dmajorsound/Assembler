// See SupportLog.h.
#include "SupportLog.h"
#include "Util.h"

namespace ada {

int seriousFailures(const std::map<juce::String, ItemStatus>& run) {
    // what a student fixes alone (Assembler already says how): no internet, a broken download, REAPER still open,
    // admin rights, removing an app in Windows Settings. Everything else is a case for support.
    // (2026-12-14, PR #7: Bernd wants the log box calm for problems the student can fix alone)
    int n = 0;
    for (auto& [id, status] : run) {
        if (status.phase != ItemStatus::failed) continue;
        const auto& why = status.note;
        const bool own = why.startsWithIgnoreCase("Download failed") || why.containsIgnoreCase("try again")
                      || why.containsIgnoreCase("Windows Settings") || why.containsIgnoreCase("administrator rights");
        if (!own) n++;
    }
    return n;
}

juce::File logCopyName() {
    return juce::File::getSpecialLocation(juce::File::userDesktopDirectory)
        .getChildFile("Assembler-log-" + juce::Time::getCurrentTime().formatted("%Y-%m-%d-%H%M") + ".txt");
}

bool writeLogCopy(const juce::File& to, const std::vector<FailedStep>& failed) {
    // a few lines on top, so support knows which computer and which run it is; then the whole log
    juce::String head;
    head << "Assembler " << ADA_VERSION_SHOWN << " log, saved " << juce::Time::getCurrentTime().formatted("%Y-%m-%d %H:%M") << "\n"
         << "Computer: " << juce::SystemStats::getOperatingSystemName() << ", " << juce::SystemStats::getCpuModel() << "\n";
    for (auto& f : failed) head << "Didn't work: " << f.id << ": " << f.reason << "\n";
    head << "----------------------------------------------------------------\n";
    const juce::String body = logFile().existsAsFile() ? logFile().loadFileAsString() : juce::String("(the log file is missing: " + logPlace() + ")\n");
    return to.replaceWithText(head + body, false, false, "\n");
}

// the end of the log: the last run, at most about 1200 characters
static juce::String lastLogLines() {
    juce::StringArray lines;
    lines.addLines(logFile().loadFileAsString());
    lines.removeEmptyStrings();
    juce::String tail;
    for (int i = lines.size() - 1, n = 0; i >= 0 && n < 1200; i--) {
        tail = lines[i] + "\n" + tail;
        if (lines[i].contains("---- run with")) break;
        n += lines[i].length();
    }
    return tail;
}

juce::String supportMailLink(const std::vector<FailedStep>& failed, const juce::File& savedLog) {
    const juce::String version = "Assembler " + juce::String(ADA_VERSION_SHOWN);
    juce::String list;
    for (auto& f : failed) list << "- " << f.name << ": " << f.reason << "\n";
    juce::String tail = lastLogLines();
    // Why the loop (2026-12-22, check of the whole app): Windows opens links only up to about 2000 characters, and spaces and
    // line breaks count three times in a mail link. A longer mail would not open at all: the oldest log lines go until it fits.
    for (;;) {
        juce::String body;
        body << "Hello,\n\nsome steps in Assembler didn't work:\n" << list << "\n"
             << (savedLog.existsAsFile() ? "The whole log is attached: " + savedLog.getFileName() + " (on my Desktop).\n\n"
                                         : "Please find the log here: " + logPlace() + "\n\n")
             << version << ", " << juce::SystemStats::getOperatingSystemName() << "\n\n"
             << "The last lines of the log:\n" << tail;
        const juce::String link = "mailto:" + juce::String(kSupport) + "?subject=" + juce::URL::addEscapeChars(version + ": installation problem", true)
                                + "&body=" + juce::URL::addEscapeChars(body.replace("\n", "\r\n"), true);
        if (link.length() <= 2000 || tail.isEmpty()) return link;
        tail = tail.fromFirstOccurrenceOf("\n", false, false);
    }
}

} // namespace ada

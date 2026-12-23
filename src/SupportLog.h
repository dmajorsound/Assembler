#pragma once
// The log after a run with errors: which errors are a case for support, the copy a student saves, and the mail to support.
// (2026-12-14, PR #5, version 0.1.14 beta)
#include "Runner.h"

namespace ada {

inline constexpr const char* kSupport = "support@dmajorsound.com";

struct FailedStep { juce::String id, name, reason; };

// failed steps a student can't fix alone (not: no internet, REAPER open)
int seriousFailures(const std::map<juce::String, ItemStatus>& run);

juce::File logCopyName();              // Assembler-log-<date>.txt on the desktop
bool writeLogCopy(const juce::File& to, const std::vector<FailedStep>& failed);

// a mailto link with a prepared mail: what failed, where the log is, the last lines of the log
juce::String supportMailLink(const std::vector<FailedStep>& failed, const juce::File& savedLog);

} // namespace ada

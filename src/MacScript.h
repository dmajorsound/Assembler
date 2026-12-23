#pragma once
// macOS: the shell script that runs the picked installers, once, with administrator rights.
// (Built on every system, so the Linux test can check it.)
// (2026-12-23, Bernd's wish "clean up the code": one file for each job; before, all of it was in Runner.cpp)
#include "Plan.h"

namespace ada {

// Also writes the choices files of the dmajorsound tools into dir. The script writes one line per step into "status"
// (see Runner::readStatusFile) and everything the installers say into "log".
juce::String macInstallScript(const std::vector<PlanItem*>& items, const juce::File& dir, const juce::File& status, const juce::File& log);

} // namespace ada

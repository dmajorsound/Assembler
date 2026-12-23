#pragma once
// Windows: running setups and uninstallers without a window, and Assembler's second copy with administrator rights.
// The parts that only look at texts are built on every system, so the Linux test can check them.
// (2026-12-23, Bernd's wish "clean up the code": one file for each job; before, all of it was in Runner.cpp)
#include "Installed.h"
#include <functional>

namespace ada {

constexpr int kSetupCancelled = 1223;      // Windows' "cancelled by the user"
bool setupSucceeded(int exitCode);
// did a setup work? Its exit code, and for REAPER also what is on the computer afterwards (see WinSetup.cpp)
bool setupWorked(const juce::String& id, int exitCode, const juce::String& wanted, const juce::String& nowInstalled);

// How a program's own uninstaller runs without a window. The line from the Apps list -> program and arguments.
// kind: what the uninstaller was made with (looked up in the file): "nsis" or "". false = Assembler can't do it silently.
bool silentUninstall(const juce::String& command, const juce::String& kind, juce::String& exe, juce::StringArray& args);
// may the copy with administrator rights delete this? Only plug-ins (and Kilohearts' folder) in the plug-in folders.
bool mayRemoveAsAdmin(const juce::File& f);

#if JUCE_WINDOWS
// runs one program and waits for it (setups: up to 20 minutes); returns its exit code, -1 when it couldn't start
int runAndWait(const juce::String& exe, const juce::StringArray& args);
// a .msi without any window
int runMsi(const juce::File& msi);
// a program's uninstaller; true when its entry in the Apps list is gone afterwards
bool runUninstaller(const juce::String& id, const UninstallEntry& e);
// starts a second copy of Assembler with administrator rights for this job file and waits for it, calling "look" while it
// runs; false = the student said no
bool runSelfElevated(const juce::File& jobs, const std::function<void()>& look);
#endif

} // namespace ada

#pragma once
// Which chip this Mac has, and which chip a program (REAPER) is made for: REAPER extensions must match.
#include <juce_core/juce_core.h>

namespace ada {

// true on a Mac with an Apple chip (also when Assembler itself runs through Rosetta)
bool appleSilicon();
// true when this Mac's REAPER runs on the Apple chip (false on Intel Macs and with an Intel-only REAPER)
bool reaperRunsOnArm();
// a Mac program file's header: 1 runs on the Apple chip, 0 Intel only, -1 unknown
int machoChip(const void* data, size_t size);

} // namespace ada

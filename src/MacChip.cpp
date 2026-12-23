// See MacChip.h.
#include "MacChip.h"
#include "Util.h"
#if JUCE_MAC
 #include <sys/sysctl.h>
#endif

namespace ada {

// (2026-12-08, version 0.1.4 beta; used for SWS and, since version 0.1.5 beta, Soundly's own Apple chip download)
bool appleSilicon() {
#if JUCE_MAC
    int v = 0; size_t n = sizeof(v);
    return sysctlbyname("hw.optional.arm64", &v, &n, nullptr, 0) == 0 && v == 1;
#else
    return false;
#endif
}

// A Mac program file's header: 1 = it runs on the Apple chip (arm64 alone or universal), 0 = Intel only (x86_64),
// -1 = can't tell. Universal files list one entry per chip (20 bytes, or 32 in the 64-bit form), big-endian.
int machoChip(const void* data, size_t n) {
    const auto* b = static_cast<const uint8_t*>(data);
    const auto be = [&](size_t o) { return o + 4 <= n ? (uint32_t(b[o]) << 24 | uint32_t(b[o + 1]) << 16 | uint32_t(b[o + 2]) << 8 | b[o + 3]) : 0u; };
    const auto le = [&](size_t o) { return o + 4 <= n ? (uint32_t(b[o + 3]) << 24 | uint32_t(b[o + 2]) << 16 | uint32_t(b[o + 1]) << 8 | b[o]) : 0u; };
    constexpr uint32_t arm64 = 0x0100000c, x86_64 = 0x01000007;
    if (n < 8) return -1;
    const uint32_t magic = be(0);
    if (magic == 0xcafebabe || magic == 0xcafebabf) {
        const size_t entry = magic == 0xcafebabe ? 20 : 32;
        const uint32_t count = juce::jmin(be(4), 8u);
        bool hasArm = false, hasIntel = false;
        for (uint32_t i = 0; i < count; i++) { const uint32_t c = be(8 + i * entry); hasArm |= c == arm64; hasIntel |= c == x86_64; }
        return hasArm ? 1 : hasIntel ? 0 : -1;
    }
    if (magic == 0xcffaedfe) {   // one chip only (64-bit, stored little-endian)
        const uint32_t c = le(4);
        return c == arm64 ? 1 : c == x86_64 ? 0 : -1;
    }
    return -1;
}

// Why (2026-12-21, ReaPack wish; Bernd: "wichtig ist, dass die richtige Version ARM/Intel installiert wird"): a REAPER
// extension must match the REAPER that loads it, not only the chip. On a Mac with an Apple chip, a REAPER that is
// Intel-only (an old download, or REAPER64.app) runs through Rosetta and can only load the Intel (x86_64) file.
// Assembler looks into REAPER's program file (Mach-O header): Intel-only -> x86_64, universal or Apple chip -> arm64.
// No REAPER yet: arm64, because Assembler installs the universal REAPER. (Not handled: a universal REAPER that the
// student set to "Open using Rosetta" in the Finder - that setting can't be read reliably.)
bool reaperRunsOnArm() {
    if (!appleSilicon()) return false;
#if JUCE_MAC
    for (auto& base : applicationFolders())
        for (auto name : { "REAPER.app", "REAPER64.app" }) {
            const juce::File macos = base.getChildFile(name).getChildFile("Contents/MacOS");
            if (!macos.isDirectory()) continue;
            for (auto& exe : macos.findChildFiles(juce::File::findFiles, false, "REAPER*")) {
                juce::FileInputStream in(exe);
                if (!in.openedOk()) continue;
                juce::MemoryBlock head;
                in.readIntoMemoryBlock(head, 8 + 32 * 8);
                const int chip = machoChip(head.getData(), head.getSize());
                if (chip >= 0) return chip == 1;
            }
        }
#endif
    return true;
}

} // namespace ada

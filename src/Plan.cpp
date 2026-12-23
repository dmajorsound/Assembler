// See Plan.h.
#include "Plan.h"
#include "Util.h"

namespace ada {

juce::File workFolder() { return cacheFolder().getChildFile("run"); }

juce::String downloadName(const PlanItem& it) {
    if (it.isKnown) {
#if JUCE_WINDOWS
        return it.item.id + ".exe";
#else
        return it.item.id + ".dmg";
#endif
    }
    return it.item.id + "." + it.item.installType;   // (id: a-z 0-9 dash, type: one of a few words)
}

// Alfred 0.55 works in real time only: its offline Enhance models Restore and Sidon are gone. Alfred 0.54 and older put
// them next to the neural engine (macOS: /Library/Application Support/dmajorsound/Alfred, Windows: ProgramData\dmajorsound\Alfred),
// and on a Mac Assembler installed them too (a choice Assembler doesn't name keeps the installer's default, which was "on").
// Bernd decided (2026-12-13, PR #3, version 0.1.12 beta): once Alfred 0.55 or newer is installed, Assembler deletes the
// old model files. Same day, after a look at Alfred 0.55's own installer (which already removes most of them): Assembler
// looks first, deletes only what is left and writes into the log what it removed.
const juce::StringArray& oldEnhanceFiles() {
    static const juce::StringArray files { "restore.fp16.onnx", "restore-LICENSE-OpenRAIL.txt", "ENHANCE-NOTICES.txt",
                                           "sidon-predictor.onnx", "sidon-vocoder.onnx", "Sidon-LICENSE-MIT.txt" };
    return files;
}

bool dropsOldEnhance(const PlanItem& it) {
    // (an unknown version counts as older: then nothing is deleted)
    return it.isKnown && it.known.repo.equalsIgnoreCase("Alfred-Denoiser") && it.remote.version.isNotEmpty()
           && !newer("0.55", it.remote.version);
}

juce::String extensionName(const PlanItem& it) {
    const juce::String ext = "." + it.item.installType;   // .dylib / .dll
    juce::String n = it.remote.asset.upToFirstOccurrenceOf("?", false, false).fromLastOccurrenceOf("/", false, false);
    n = juce::URL::removeEscapeChars(n);
    if (plain(n, 80, "._-") && n.endsWithIgnoreCase(ext) && !n.startsWith(".")) return n;
    return "reaper_" + it.item.id.replaceCharacter('-', '_') + ext;
}

} // namespace ada

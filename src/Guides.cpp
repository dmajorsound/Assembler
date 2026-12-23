// See Guides.h.
#include "Guides.h"
#include "Installed.h"
#include "Util.h"

namespace ada {

bool onWindows() {
#if JUCE_WINDOWS
    return true;
#else
    return false;
#endif
}

// where the VST3 rescan is in REAPER (Bernd: "preferences / options")
juce::String rescanPath() {
    return onWindows() ? "In REAPER: *Options, Preferences*, then *Plug-ins, VST*, and click *Re-scan*."
                       : "In REAPER: *REAPER, Settings* (or *Preferences*), then *Plug-ins, VST*, and click *Re-scan*.";
}

const Guide* guideFor(const juce::String& id) {
    static const std::map<juce::String, Guide> g = {
        // (the license and activation steps for REAPER and Soundly: 2026-12-08, version 0.1.4 beta)
        // (2026-12-21, request: the steps name Assembler's own buttons "Enter REAPER license" and "Activate Soundly")
        { "reaper", { "REAPER", false, false, { { "Open *REAPER* once", "Then quit it again. This creates your settings folder." },
                                                   { "Activate your REAPER license", "Your license is in your REAPER course on Moodle. Enter it in REAPER, or paste it with *Enter REAPER license* in Assembler." } } } },
        { "soundly", { "Soundly", false, false, { { "Open *Soundly*", "You find it with your other apps." },
                                                    { "Sign in with your Soundly account", "No account yet? Create a free one in the app." },
                                                    { "Activate Soundly with your code", "Your activation code is in your Soundly course on Moodle. Enter it after signing in. *Activate Soundly* in Assembler shows you how." } } } },
        // Why (2026-12-21, Bernd's wish): Assembler installs only the Kilohearts Installer, the plug-ins come with the
        // student's free Kilohearts account and only that installer can put them on the computer. Students didn't see
        // this, so the first step says it plainly; the "Update" tab step is for runs where the plug-ins are already
        // there (Kilohearts FAQ: "Run the Kilohearts Installer again to find any new versions under the Update tab").
        { "kilohearts", { "Kilohearts Installer", true, true,
            { { "Install the Kilohearts plug-ins yourself", "Assembler opened the *Kilohearts Installer* for you. It can't install the plug-ins itself: they come with your free Kilohearts account." },
              { "Sign in or create a free account", "Use your school e-mail. The first time, Kilohearts sends you an e-mail to confirm this computer." },
              { "Choose *Kilohearts Essentials* and install it", "The free bundle is enough for the course. Keep the plug-in folders the installer suggests, REAPER looks there." },
              { "Already installed? Open the *Update* tab", "Quit REAPER first, then install the new versions there." },
              { "Come back to Assembler", "Assembler looks for the plug-ins and ticks this step." } } } },
        // Why (2026-12-21, Bernd's decision on the card "Soll ReaPack die Scripts bei jedem REAPER-Start selbst
        // aktualisieren?": "Nein, Schülerinnen klicken selbst"): ReaPack never updates by itself, even with Bernd's lists
        // in it, so this step tells students where to click. Rejected: a REAPER startup script that synchronizes at every
        // start (Bernd wants students to do it themselves).
        { "reapack", { "ReaPack", false, false,
            { { "Get the newest course scripts", "After restarting REAPER: *Extensions, ReaPack, Synchronize packages*. The first time takes a few minutes. Do it again now and then for new versions." } } } } };
    const auto f = g.find(id);
    return f == g.end() ? nullptr : &f->second;
}

juce::String tagsFor(const ItemDef& it) {
    static const std::map<juce::String, juce::String> t = {
        { "reaper", "daw host recording editing" }, { "sws", "extension actions scripts" }, { "reapack", "extension package manager scripts jsfx themes" }, { "reaperconfig", "settings preferences setup" },
        { "reaperkeys", "keyboard shortcuts keys menus toolbars" }, { "soundly", "sound effects sfx library browser" },
        { "tdrnova", "eq equalizer dynamic tokyo dawn labs" }, { "ahh", "reverb room simulation surround atmos 5.1 dmajorsound" },
        { "alfred", "denoiser noise reduction cleanup dmajorsound" }, { "binocular", "correlation phase meter loudness goniometer dmajorsound" },
        { "olaaf", "aaf import conform dmajorsound" }, { "kilohearts", "installer snapin free plug-ins" } };
    const auto f = t.find(it.id);
    return (f == t.end() ? juce::String() : f->second) + " " + it.kind + " " + it.id;
}

#if JUCE_WINDOWS
// an app's entry in the Start menu (its name starts with the given text), or an empty File.
// Why (2026-12-22, check of the whole app): a setup can put its app in a folder Assembler doesn't know; the Start menu
// has it anyway. Only looked at after the usual folders.
static juce::File startMenuEntry(const juce::String& name) {
    for (auto* var : { "APPDATA", "ProgramData" }) {
        const juce::String base = juce::SystemStats::getEnvironmentVariable(var, {});
        if (base.isEmpty()) continue;
        for (auto& f : juce::File(base).getChildFile("Microsoft\\Windows\\Start Menu\\Programs").findChildFiles(juce::File::findFiles, true, "*.lnk"))
            if (f.getFileName().startsWithIgnoreCase(name) && !f.getFileName().containsIgnoreCase("uninstall")) return f;
    }
    return {};
}
#endif

// Where the Kilohearts Installer app is, or an empty File when it isn't on this computer.
// Why (2026-12-21, Bernd's wish): Assembler opens it by itself after every run on a computer that has it (see
// runFinished), so it has to know whether it is there; before, only the "Open Kilohearts Installer" button used these paths.
juce::File kiloheartsInstaller() {
#if JUCE_MAC
    for (auto& base : applicationFolders())
        if (const auto f = base.getChildFile("Kilohearts Installer.app"); f.isDirectory()) return f;
#elif JUCE_WINDOWS
    for (auto base : { juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory).getChildFile("Kilohearts/Kilohearts Installer.exe"), kiloheartsCopy() }) {
        // (2026-12-22, bug: apps for one user are in AppData\Local\Programs, Assembler looked in AppData\Roaming. The copy
        // Assembler itself puts there is kiloheartsCopy)
        if (base.existsAsFile()) return base;
    }
    if (const auto f = startMenuEntry("Kilohearts Installer"); f != juce::File()) return f;
#endif
    return {};
}

juce::File soundlyApp() {
#if JUCE_MAC
    for (auto& base : applicationFolders())
        if (const auto f = base.getChildFile("Soundly.app"); f.isDirectory()) return f;
#elif JUCE_WINDOWS
    const auto local = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getSiblingFile("Local");
    for (auto f : { local.getChildFile("Programs/Soundly/Soundly.exe"),
                    juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory).getChildFile("Soundly/Soundly.exe"),
                    juce::File::getSpecialLocation(juce::File::globalApplicationsDirectoryX86).getChildFile("Soundly/Soundly.exe") })
        if (f.existsAsFile()) return f;
    if (const auto f = startMenuEntry("Soundly"); f != juce::File()) return f;
#endif
    return {};
}

} // namespace ada

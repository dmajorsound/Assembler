// See MacScript.h.
#include "MacScript.h"
#include "Util.h"

namespace ada {

// The choices file for `installer -applyChoiceChangesXML`: the choices collector_tools.json names for the tool (its formats
// and "always"), on or off. Careful (found 2026-12-13, PR #3): a choice that isn't listed here keeps the installer's own
// default. That is how Macs got Alfred's Enhance models up to Alfred 0.54 (see oldEnhanceFiles).
static bool writeChoices(const PlanItem& it, const juce::File& f) {
    juce::String x = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                     "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                     "<plist version=\"1.0\"><array>\n";
    for (auto& c : it.choices)
        x << "<dict><key>attributeSetting</key><integer>" << (it.on.contains(c) ? 1 : 0) << "</integer>"
          << "<key>choiceAttribute</key><string>selected</string>"
          << "<key>choiceIdentifier</key><string>" << c << "</string></dict>\n";   // (ids: a-z, 0-9, dash only)
    x << "</array></plist>\n";
    return f.replaceWithText(x, false, false, "\n");
}

// the shell lines that mount disk image "$1" at folder "$2" (read-only). A disk image with a license agreement (REAPER's
// has one) can't be mounted without someone answering it, and answering by script isn't reliable on every macOS. So the
// first try gets no answer at all; when it fails, a plain copy of the image without the agreement is made next to the
// mount folder and mounted instead (the way Homebrew does it). Every step that fails is written to the log.
// Why (2026-12-14, PR #4, bug): a REAPER update on Bernd's Mac failed with "The download couldn't be opened". The old
// script piped `yes` into hdiutil to answer the agreement and hid hdiutil's messages (-quiet), so the log said nothing.
// First released in version 0.1.13 beta.
static const char* kMountDmg =
    "mount_dmg() {\n"
    "  if /usr/bin/hdiutil attach -nobrowse -noautoopen -noverify -readonly -mountpoint \"$2\" \"$1\" < /dev/null >> \"$L\" 2>&1; then return 0; fi\n"
    "  echo \"hdiutil: $1 can't be mounted as it is (license agreement?), trying a copy without it\" >> \"$L\"\n"
    "  C=\"$2.cdr\"; /bin/rm -f \"$C\"\n"
    "  if ! /usr/bin/hdiutil convert -quiet -format UDTO -o \"$C\" \"$1\" < /dev/null >> \"$L\" 2>&1; then\n"
    "    echo \"hdiutil: $1 can't be read (damaged download?)\" >> \"$L\"; /bin/rm -f \"$C\"; return 1\n"
    "  fi\n"
    "  if /usr/bin/hdiutil attach -nobrowse -noautoopen -noverify -readonly -mountpoint \"$2\" \"$C\" < /dev/null >> \"$L\" 2>&1; then return 0; fi\n"
    "  echo \"hdiutil: the copy of $1 can't be mounted either\" >> \"$L\"; /bin/rm -f \"$C\"; return 1\n"
    "}\n";

// the shell lines that install whatever is in folder "$1": the first package (not an uninstaller), else the first app
static const char* kInstallFrom =
    "install_from() {\n"
    "  P=$(/usr/bin/find \"$1\" -maxdepth 3 -name '*.pkg' ! -iname '*uninstall*' 2>/dev/null | /usr/bin/head -n 1)\n"
    "  if [ -n \"$P\" ]; then /usr/sbin/installer -pkg \"$P\" -target / >> \"$L\" 2>&1; return $?; fi\n"
    "  A=$(/usr/bin/find \"$1\" -maxdepth 3 -name '*.app' -prune ! -iname '*uninstall*' 2>/dev/null | /usr/bin/head -n 1)\n"
    "  if [ -n \"$A\" ]; then\n"
    "    N=$(/usr/bin/basename \"$A\")\n"
    "    /bin/rm -rf \"/Applications/$N\"\n"
    "    /usr/bin/ditto \"$A\" \"/Applications/$N\" >> \"$L\" 2>&1; return $?\n"
    "  fi\n"
    "  return 99\n"
    "}\n";

// ---- the lines for one item ----------------------------------------------------------------------------------------------
// (id: a-z, 0-9, dash, so it is safe inside the echo lines; file: the download, already quoted)

static juce::String ok(const juce::String& id)                             { return "echo \"ok " + id + "\" >> \"$S\""; }
static juce::String fail(const juce::String& id, const juce::String& why)  { return "echo \"fail " + id + " " + why + "\" >> \"$S\""; }

// install_from and what came out of it (99 = nothing to install in there)
static juce::String installFrom(const juce::String& id, const char* folder) {
    juce::String sh;
    sh << "  install_from \"" << folder << "\"; R=$?\n"
       << "  if [ $R -eq 0 ]; then " << ok(id) << "; elif [ $R -eq 99 ]; then " << fail(id, "missing") << "; "
       << "else " << fail(id, "installer") << "; fi\n";
    return sh;
}

// Alfred 0.55 or newer: the old Enhance models (Restore, Sidon) go, and macOS forgets their packages.
// Assembler looks first: what Alfred's own installer already removed is left alone, and the log says so.
static juce::String dropOldEnhance() {
    juce::String sh;
    sh << "    D=\"/Library/Application Support/dmajorsound/Alfred\"; N=0\n";
    for (auto& f : oldEnhanceFiles())
        sh << "    if [ -e \"$D/" << f << "\" ]; then /bin/rm -f \"$D/" << f << "\"; N=$((N+1)); "
           << "echo \"Alfred: removed old " << f << "\" >> \"$L\"; fi\n";
    for (auto* r : { "restore", "sidon" })
        sh << "    if /usr/sbin/pkgutil --pkg-info com.dmajorsound.alfred." << r << " >/dev/null 2>&1; then "
           << "/usr/sbin/pkgutil --forget com.dmajorsound.alfred." << r << " >/dev/null 2>&1; N=$((N+1)); fi\n";
    sh << "    [ $N -eq 0 ] && echo \"Alfred: no old Enhance models left (Alfred's installer removed them, or they were never there)\" >> \"$L\"\n";
    return sh;
}

// a dmajorsound tool, its disk image is mounted at $M: its package with the picked choices
static juce::String installKnown(const PlanItem& it, const juce::File& dir) {
    const juce::String id = it.item.id, pkg = shellQuote(it.known.pkg);
    juce::String choices, sh;
    if (!it.choices.isEmpty()) {
        const juce::File cf = dir.getChildFile(id + "-choices.plist");
        if (writeChoices(it, cf)) choices = " -applyChoiceChangesXML " + shellQuote(cf.getFullPathName());
    }
    sh << "  if [ ! -e \"$M\"/" << pkg << " ]; then\n"
       << "    " << fail(id, "missing") << "\n"
       << "  elif /usr/sbin/installer -pkg \"$M\"/" << pkg << " -target /" << choices << " >> \"$L\" 2>&1; then\n"
       << "    " << ok(id) << "\n";
    if (dropsOldEnhance(it)) sh << dropOldEnhance();
    sh << "  else\n"
       << "    " << fail(id, "installer") << "\n"
       << "  fi\n";
    return sh;
}

static juce::String fromPkg(const juce::String& id, const juce::String& file) {
    return "if /usr/sbin/installer -pkg " + file + " -target / >> \"$L\" 2>&1; then " + ok(id) + "; else " + fail(id, "installer") + "; fi\n";
}

// (mount_dmg also copes with a disk image that has a license agreement, like REAPER's)
static juce::String fromDmg(const juce::String& id, const juce::String& file, const juce::String& install) {
    juce::String sh;
    sh << "M=$(/usr/bin/mktemp -d /tmp/ada-mount.XXXXXX)\n"
       << "if [ -z \"$M\" ]; then\n"
       << "  " << fail(id, "mount") << "\n"
       << "elif mount_dmg " << file << " \"$M\"; then\n"
       << install
       << "  /usr/bin/hdiutil detach -quiet \"$M\" >/dev/null 2>&1 || /usr/bin/hdiutil detach -force -quiet \"$M\" >/dev/null 2>&1\n"
       << "  rmdir \"$M\" 2>/dev/null; /bin/rm -f \"$M.cdr\"\n"
       << "else\n"
       << "  rmdir \"$M\" 2>/dev/null\n"
       << "  " << fail(id, "mount") << "\n"
       << "fi\n";
    return sh;
}

static juce::String fromZip(const juce::String& id, const juce::String& file) {
    juce::String sh;
    sh << "X=$(/usr/bin/mktemp -d /tmp/ada-unzip.XXXXXX)\n"
       << "if [ -n \"$X\" ] && /usr/bin/ditto -x -k " << file << " \"$X\" >> \"$L\" 2>&1; then\n"
       << installFrom(id, "$X")
       << "else\n"
       << "  " << fail(id, "unpack") << "\n"
       << "fi\n"
       << "[ -n \"$X\" ] && /bin/rm -rf \"$X\"\n";
    return sh;
}

// The Pro Tools (AAX) plug-ins of a tool, as a pattern for `find` ("plugin Place it" -> "*Place*it*.aaxplugin"); "" = none.
static juce::String aaxPattern(const PlanItem& it) {
    if (it.isKnown) return {};
    juce::StringArray words;
    words.addTokens(it.item.pluginHint(), " ", "");
    juce::String glob;
    for (auto& w : words) {
        juce::String o;
        for (auto c : w) if (juce::CharacterFunctions::isLetterOrDigit(c) && c < 128) o += c;
        if (o.isNotEmpty()) glob << "*" << o;
    }
    return glob.isEmpty() ? glob : glob + "*.aaxplugin";
}

static juce::String installLines(const PlanItem& it, const juce::File& dir) {
    const juce::String id = it.item.id, file = shellQuote(dir.getChildFile(downloadName(it)).getFullPathName());
    if (it.isKnown) return fromDmg(id, file, installKnown(it, dir));
    if (it.item.installType == "pkg") return fromPkg(id, file);
    if (it.item.installType == "dmg") return fromDmg(id, file, installFrom(id, "$M"));
    if (it.item.installType == "zip") return fromZip(id, file);
    return fail(id, "installer") + "\n";
}

juce::String macInstallScript(const std::vector<PlanItem*>& items, const juce::File& dir, const juce::File& status, const juce::File& log) {
    juce::String sh;
    sh << "#!/bin/sh\n"
       << "# Written by Assembler (HTL Spengergasse): installs what you picked, one after the other.\n"
       << "# Runs once, with administrator rights, then this folder is deleted.\n"
       << "S=" << shellQuote(status.getFullPathName()) << "\n"
       << "L=" << shellQuote(log.getFullPathName()) << "\n"
       << kMountDmg
       << kInstallFrom;
    for (auto* it : items) {
        sh << "\n# ---- " << it->item.id << "\n"
           << "echo \"start " << it->item.id << "\" >> \"$S\"\n";
        // no Pro Tools (AAX) plug-ins: those a setup puts in the Avid folder are removed again, older ones stay
        const juce::String aax = aaxPattern(*it);
        if (aax.isNotEmpty())
            sh << "AX=\"/Library/Application Support/Avid/Audio/Plug-Ins\"; AB=$(/usr/bin/mktemp /tmp/ada-aax.XXXXXX)\n"
               << "/usr/bin/find \"$AX\" -maxdepth 1 -iname '" << aax << "' > \"$AB\" 2>/dev/null\n";
        sh << installLines(*it, dir);
        if (aax.isNotEmpty())
            sh << "/usr/bin/find \"$AX\" -maxdepth 1 -iname '" << aax << "' 2>/dev/null | while IFS= read -r X; do /usr/bin/grep -qxF \"$X\" \"$AB\" || /bin/rm -rf \"$X\"; done\n"
               << "/bin/rm -f \"$AB\"\n";
    }
    sh << "\n/usr/bin/killall -9 AudioComponentRegistrar >/dev/null 2>&1\n"   // hosts read the Audio Unit list again
       << "echo \"end\" >> \"$S\"\nexit 0\n";
    return sh;
}

} // namespace ada

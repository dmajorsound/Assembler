// See SelfUpdate.h.
#include "SelfUpdate.h"
#include "Net.h"
#include "Util.h"

namespace ada {

// Where the newest Assembler release comes from, in this order. All three answer in the shape of GitHub's API
// ("tag_name", "html_url", "assets"). GitHub's API allows only 60 requests an hour per internet connection (a whole
// school shares one), so it is the last resort: the first two are plain files that have no such limit.
// (2026-12-10: dmajorsound.com and Collector's versions branch first, GitHub's API last)
static const char* kSources[] = {
    "https://dmajorsound.com/software/dl.php?t=assembler&info=release",
    "https://raw.githubusercontent.com/dmajorsound/Collector/versions/releases/Assembler.json",
    "https://api.github.com/repos/dmajorsound/Assembler/releases?per_page=1",
};

// Assembler's own installer among the release's files: Assembler_<version>_mac.dmg or Assembler_<version>_win64.exe
static bool ownInstaller(const juce::String& url) {
    if (!url.startsWith("https://github.com/dmajorsound/Assembler/releases/download/") || !httpsUrl(url)) return false;
    const juce::String n = url.fromLastOccurrenceOf("/", false, false).toLowerCase();
#if JUCE_WINDOWS
    return n.startsWith("assembler_") && n.endsWith("win64.exe");
#else
    return n.startsWith("assembler_") && n.endsWith("mac.dmg");
#endif
}

SelfUpdate::SelfUpdate() : juce::Thread("Assembler self update") {
#if JUCE_LINUX
    // test hook (Linux builds are not shipped): pretend that this release is out
    if (const char* t = std::getenv("ADA_TEST_UPDATE")) { tg = t; st = newerOut; return; }
#endif
    startThread(juce::Thread::Priority::low);
}
SelfUpdate::~SelfUpdate() { cancelPendingUpdate(); stopThread(20000); }

juce::String SelfUpdate::tag() const { std::lock_guard<std::mutex> l(mu); return tg; }
juce::String SelfUpdate::page() const { std::lock_guard<std::mutex> l(mu); return pg; }
double SelfUpdate::progress() const { std::lock_guard<std::mutex> l(mu); return prog; }
juce::String SelfUpdate::error() const { std::lock_guard<std::mutex> l(mu); return err; }
juce::File SelfUpdate::downloadedFile() const { std::lock_guard<std::mutex> l(mu); return got; }

void SelfUpdate::handleAsyncUpdate() {
    if (onChange) onChange();
    bool q; { std::lock_guard<std::mutex> l(mu); q = quitNow; }
    if (q && onQuitForUpdate) onQuitForUpdate();
}

void SelfUpdate::install() {
    const State s = st.load();
    if (s != newerOut && s != failed && s != downloaded) return;
    juce::String a, p; { std::lock_guard<std::mutex> l(mu); a = asset; p = pg; }
    if (a.isEmpty() && s != downloaded) { if (httpsUrl(p)) juce::URL(p).launchInDefaultBrowser(); return; }   // no installer for this system
    stopThread(2000);
    { std::lock_guard<std::mutex> l(mu); wantInstall = true; onlyDownload = false; prog = 0.0; err.clear(); }
    st = s == downloaded ? installing : downloading;
    triggerAsyncUpdate();
    startThread(juce::Thread::Priority::normal);
}

void SelfUpdate::downloadOnly(const juce::File& folder) {
    const State s = st.load();
    if (s != newerOut && s != failed) return;
    juce::String a; { std::lock_guard<std::mutex> l(mu); a = asset; }
    if (a.isEmpty()) return;
    stopThread(2000);
    { std::lock_guard<std::mutex> l(mu); wantInstall = true; onlyDownload = true; onlyFolder = folder; prog = 0.0; err.clear(); }
    st = downloading;
    triggerAsyncUpdate();
    startThread(juce::Thread::Priority::normal);
}

void SelfUpdate::run() {
    bool inst; { std::lock_guard<std::mutex> l(mu); inst = wantInstall; }
    if (inst) apply(); else check();
    triggerAsyncUpdate();
}

// the newest Assembler release: accepted only with a plain tag newer than this Assembler and our own page and installer
void SelfUpdate::check() {
    juce::String body; int status = 0;
    bool got = false;
    for (const char* source : kSources) {
        if (threadShouldExit()) return;
        body.clear();
        if (httpGet(source, body, status, 5000, [this] { return threadShouldExit(); }) && body.contains("\"tag_name\"")) { got = true; break; }
    }   // (a source that doesn't answer: the next one)
    if (!got) { st = upToDate; return; }
    const juce::var v = juce::JSON::parse(body);
    const juce::var first = v.isArray() && v.size() > 0 ? v[0] : juce::var();
    const juce::String t = first["tag_name"].toString(), p = first["html_url"].toString();
    if (!plainTag(t) || !p.startsWith("https://github.com/dmajorsound/Assembler/") || !newer(t, ADA_VERSION_FULL)) { st = upToDate; return; }
    juce::String a;
    if (auto* files = first["assets"].getArray())
        for (auto& f : *files) {
            const juce::String u = f["browser_download_url"].toString();
            if (ownInstaller(u)) { a = u; break; }
        }
    { std::lock_guard<std::mutex> l(mu); tg = t; pg = p; asset = a; }
    st = newerOut;
}

void SelfUpdate::apply() {
    const juce::File dir = cacheFolder().getChildFile("self");
    juce::String url; bool only; juce::File folder, have;
    { std::lock_guard<std::mutex> l(mu); url = asset; only = onlyDownload; folder = onlyFolder; have = got; }
    juce::File file = dir.getChildFile(url.endsWithIgnoreCase(".exe") ? "Assembler-setup.exe" : "Assembler.dmg");
    if (!only && have.existsAsFile()) file = have;   // downloaded earlier: only put it in place
    else {
        if (only && folder.isDirectory()) file = folder.getChildFile(url.fromLastOccurrenceOf("/", false, false));
        else { dir.deleteRecursively(); dir.createDirectory(); }
        juce::String e;
        const bool ok = download(url, file, [this](double p) { { std::lock_guard<std::mutex> l(mu); prog = p; } triggerAsyncUpdate(); },
                                 [this] { return threadShouldExit(); }, e);
        if (!ok) { std::lock_guard<std::mutex> l(mu); err = e; st = failed; return; }
        if (only) { { std::lock_guard<std::mutex> l(mu); got = file; onlyDownload = false; wantInstall = false; } st = downloaded; return; }
    }
    st = installing;
    triggerAsyncUpdate();
#if JUCE_MAC
    // mount, copy the new Assembler.app next to this one, swap them, start the new one
    const juce::File mount = dir.getChildFile("mnt");
    mount.createDirectory();
    juce::ChildProcess att;
    if (!att.start(juce::StringArray { "/usr/bin/hdiutil", "attach", "-nobrowse", "-noautoopen", "-quiet", "-mountpoint",
                                       mount.getFullPathName(), file.getFullPathName() }, 0) || !att.waitForProcessToFinish(60000)) {
        std::lock_guard<std::mutex> l(mu); err = "the download couldn't be opened"; st = failed; return;
    }
    const juce::File fresh = mount.getChildFile("Assembler.app");
    const juce::File me = juce::File::getSpecialLocation(juce::File::currentApplicationFile);
    const juce::File staged = me.getSiblingFile("Assembler.app.new"), old = dir.getChildFile("Assembler-old.app");
    bool swapped = false;
    if (fresh.isDirectory() && me.getFileExtension() == ".app" && me.getParentDirectory().hasWriteAccess()) {
        staged.deleteRecursively();
        juce::ChildProcess cp;
        if (cp.start(juce::StringArray { "/usr/bin/ditto", fresh.getFullPathName(), staged.getFullPathName() }, 0) && cp.waitForProcessToFinish(120000)
            && cp.getExitCode() == 0 && staged.isDirectory()) {
            old.deleteRecursively();
            if (me.moveFileTo(old)) {
                if (staged.moveFileTo(me)) swapped = true;
                else old.moveFileTo(me);   // put this one back
            }
        }
        staged.deleteRecursively();
    }
    juce::ChildProcess det;
    if (det.start(juce::StringArray { "/usr/bin/hdiutil", "detach", "-quiet", mount.getFullPathName() }, 0)) det.waitForProcessToFinish(30000);
    if (!swapped) {
        // the folder isn't writable (or something went wrong): the disk image opens, the student drags Assembler over
        juce::ChildProcess op;
        if (op.start(juce::StringArray { "/usr/bin/open", file.getFullPathName() }, 0)) op.waitForProcessToFinish(10000);
        std::lock_guard<std::mutex> l(mu); err = "drag the new Assembler into Applications"; st = failed; return;
    }
    juce::ChildProcess op;
    op.start(juce::StringArray { "/usr/bin/open", "-n", me.getFullPathName() }, 0);
    { std::lock_guard<std::mutex> l(mu); quitNow = true; }
#elif JUCE_WINDOWS
    // the new setup: quiet, it closes nothing but this Assembler (which quits now) and starts Assembler again when it's done
    if (!file.startAsProcess("/SILENT /SUPPRESSMSGBOXES /NORESTART /SP-")) {
        std::lock_guard<std::mutex> l(mu); err = "the setup couldn't be started"; st = failed; return;
    }
    { std::lock_guard<std::mutex> l(mu); quitNow = true; }
#else
    std::lock_guard<std::mutex> l(mu); err = "not on this system"; st = failed;
#endif
}

} // namespace ada

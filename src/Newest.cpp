// See Manifest.h: what is newest for one item. One function for each kind of source, Catalog::fetch picks it.
#include "Manifest.h"
#include "MacChip.h"
#include "Net.h"
#include "Util.h"

namespace ada {

static Remote noAnswer(const juce::String& why) {
    Remote r;
    r.state = 2;
    r.error = why;
    return r;
}

// ---- REAPER: read from reaper.fm -----------------------------------------------------------------------------------------

// the first link in a web page that ends like this: from the quote before it to the end
static juce::String linkEndingWith(const juce::String& body, const juce::String& ending) {
    const int e = body.indexOf(ending);
    if (e < 0) return {};
    int b = e;
    while (b > 0 && body[b - 1] != '"' && body[b - 1] != '\'' && body[b - 1] != '(' && body[b - 1] != ' ' && body[b - 1] != '>') b--;
    juce::String u = body.substring(b, e + ending.length());
    if (u.startsWith("//")) u = "https:" + u;
    else if (u.startsWith("/")) u = "https://www.reaper.fm" + u;
    else if (!u.startsWith("http")) u = "https://www.reaper.fm/" + u;
    return httpsUrl(u) ? u : juce::String();
}

// REAPER: the newest version and its installer, read from reaper.fm
static Remote fetchReaper(const Cancelled& cancelled) {
    Remote r;
    juce::String body; int status = 0;
    if (!httpGet("https://www.reaper.fm/download.php", body, status, 8000, cancelled, 1000000)) {
        r.state = 2; r.error = status == 0 ? "no connection" : "reaper.fm answered " + juce::String(status);
        return r;
    }
#if JUCE_WINDOWS
    const juce::String link = linkEndingWith(body, "_x64-install.exe");
#else
    const juce::String link = linkEndingWith(body, "_universal.dmg");
#endif
    // ".../reaper786_universal.dmg" -> 7.86
    const juce::String digits = link.fromLastOccurrenceOf("/reaper", false, false).initialSectionContainingOnly("0123456789");
    if (link.isEmpty() || digits.length() < 3) { r.state = 2; r.error = "no version"; return r; }
    r.version = digits.substring(0, 1) + "." + digits.substring(1);
    r.asset = link;
    r.page = "https://www.reaper.fm/download.php";
    r.state = 1;
    if (auto p = probe(link, 8000, cancelled); p.ok && p.size > 0) r.size = p.size;
    return r;
}

// ---- ReaPack and SWS: read from a ReaPack package list ---------------------------------------------------------------------

// One package in a ReaPack package list (index.xml): its newest version without "beta"/"rc" (digits and dots only), that
// version's file for the given system ("darwin-arm64", "darwin64", "win64") and when it went online.
// The extension file only: sources with a type of their own (ReaPack's or SWS's scripts and data) are left out.
bool Catalog::readReaPackIndex(const juce::String& text, const juce::String& package, const juce::String& platform,
                               juce::String& version, juce::String& link, juce::String& time, const juce::String& wanted) {
    version.clear(); link.clear(); time.clear();
    auto xml = juce::XmlDocument::parse(text);
    if (xml == nullptr || !xml->hasTagName("index")) return false;
    const juce::XmlElement* pkg = nullptr;
    for (auto* cat : xml->getChildWithTagNameIterator("category"))
        for (auto* p : cat->getChildWithTagNameIterator("reapack"))
            if (p->getStringAttribute("name") == package) pkg = p;
    if (pkg == nullptr) return false;
    for (auto* v : pkg->getChildWithTagNameIterator("version")) {
        const juce::String name = v->getStringAttribute("name");
        if (!name.containsOnly("0123456789.") || !plainTag(name)) continue;   // betas and release candidates are left out
        if (wanted.isNotEmpty() && name != wanted) continue;                  // the version Bernd holds it at
        if (version.isNotEmpty() && !newer(name, version)) continue;
        juce::String l;
        for (auto* src : v->getChildWithTagNameIterator("source")) {
            const juce::String file = src->getStringAttribute("file");
            if (src->getStringAttribute("platform") != platform || src->hasAttribute("type")) continue;
            if (!(file.endsWithIgnoreCase(".dylib") || file.endsWithIgnoreCase(".dll"))) continue;
            l = src->getAllSubText().trim();
        }
        if (!httpsUrl(l)) continue;
        version = name; link = l; time = v->getStringAttribute("time");
    }
    return version.isNotEmpty();
}

// Why (2026-12-21, Bernd's wish "ReaPack in Assembler integrieren"): ReaPack is REAPER's package manager (scripts, JSFX,
// themes, extensions). It is one file per system that goes into REAPER's UserPlugins folder, like any REAPER extension.
// ReaPack publishes its own versions and download links per system in a package list (index.xml, the list ReaPack uses to
// update itself): Assembler reads that list instead of a web page, so the newest stable version is found without guessing.
// reapack.com first; the copy in the GitHub repository second (the project moved to codeberg.org in June 2026, so the
// GitHub copy may stop getting new versions - it is only the fallback).
// The newest stable version in a ReaPack package list and this system's file of it (first list that answers)
static Remote fetchFromReaPackIndex(const juce::StringArray& urls, const juce::String& package, const juce::String& page,
                                    const juce::String& wanted, const Cancelled& cancelled,
                                    const std::vector<ReaPackList>& lists = {}) {
    Remote r;
    juce::String body; int status = 0;
    bool got = false;
    for (auto& u : urls) {
        if (cancelled && cancelled()) break;
        if (httpGet(u, body, status, 8000, cancelled, 4000000) && body.contains("<index")) { got = true; break; }
    }
    if (!got) { r.state = 2; r.error = status == 0 ? "no connection" : "the package list answered " + juce::String(status); return r; }
    // ReaPack's names for the systems: Apple chip, Intel Mac, 64-bit Windows (same choice as for SWS: x64 on Windows)
#if JUCE_WINDOWS
    const juce::String platform = "win64";
#elif JUCE_MAC
    const juce::String platform = reaperRunsOnArm() ? "darwin-arm64" : "darwin64";
#elif defined(__aarch64__) || defined(__arm64__)
    const juce::String platform = "darwin-arm64";
#else
    const juce::String platform = "darwin64";
#endif
    juce::String best, link, time;
    if (!Catalog::readReaPackIndex(body, package, platform, best, link, time, wanted)) {
        r.state = 2;
        r.error = wanted.isNotEmpty() ? "version " + wanted + " is not in the list" : juce::String("no version for this computer");
        return r;
    }
    r.version = best;
    r.asset = link;
    r.page = page;
    r.state = 1;
    // which file it is: remembered after the install, so that a change (e.g. an Intel REAPER replaced by the universal one)
    // shows "Update" and brings the matching file
    r.stamp = "platform " + platform;
    // Why (2026-12-21, ReaPack lists): when Bernd changes his ReaPack lists in the admin, the ReaPack row shows "Update",
    // so the next run puts the new lists in (the row compares this stamp with the one remembered after the install)
    if (!lists.empty()) {
        juce::String all;
        for (auto& l : lists) all << l.name << "|" << l.url << "|" << (int)l.on << (int)l.autoinstall << "\n";
        r.stamp << " lists " << juce::String::toHexString(all.hashCode64());
    }
    // when the version went online: one installed after that (by hand or through ReaPack itself) counts as up to date
    r.fileDate = juce::Time::fromISO8601(time);
    if (auto p = probe(link, 8000, cancelled); p.ok && p.size > 0) r.size = p.size;
    return r;
}

static Remote fetchReaPack(const ItemDef& it, const Cancelled& cancelled) {
    return fetchFromReaPackIndex({ "https://reapack.com/index.xml", "https://raw.githubusercontent.com/cfillion/reapack/master/index.xml" },
                                 "ReaPack.ext", "https://reapack.com/", it.version, cancelled, it.reapackLists);
}

// Why (2026-12-21, Bernd's decision on the ReaPack card: "SWS bleibt, direkt als Datei"): SWS used to come from
// sws-extension.org as a disk image (Mac: mounted, the extension copied out) or a setup program (Windows). The same SWS
// release is in the ReaTeam Extensions list that ReaPack itself uses, with the extension as one plain file per system.
// Assembler now copies that file into UserPlugins, like ReaPack: no disk image (the Mac's "can't be opened" trouble of
// 2026-12-14 can't happen), no setup program, no password. Rejected: keeping the disk image/setup (more steps that can
// fail) and leaving SWS to ReaPack (students would have to install it themselves, Assembler couldn't show its state).
// Left out on purpose: SWS's Python helper (sws.py, only for Python ReaScripts) and the groove templates of its
// Fingers tools - both optional extras the course doesn't use.
static Remote fetchSws(const ItemDef& it, const Cancelled& cancelled) {
    return fetchFromReaPackIndex({ "https://raw.githubusercontent.com/ReaTeam/Extensions/master/index.xml" },
                                 "reaper-oss_SWS.ext", "https://www.sws-extension.org/", it.version, cancelled);
}

// ---- a link Bernd pasted, and his own files ------------------------------------------------------------------------------------

static Remote fetchFiles(const ItemDef& it, const Cancelled& cancelled) {
    Remote r;
    r.state = 1;
    r.version = "r" + juce::String(it.rev);
    // files on Bernd's server: what the server says about them now (Assembler notices when he replaces one there)
    juce::StringArray stamps;
    for (auto& f : it.files) {
        if (f.url.isEmpty()) { r.size += f.size; continue; }
        const Probe p = probe(f.url, 8000, cancelled);
        if (!p.ok) { r.state = 2; r.error = p.error.contains("web page") ? p.error : "a file on the server can't be reached"; return r; }
        stamps.add(f.name + "=" + p.stamp);
        if (p.size > 0) r.size += p.size;
    }
    r.stamp = stamps.joinIntoString("|");
    return r;
}

static Remote fetchLink(const ItemDef& it, const Cancelled& cancelled) {
    Remote r;
    r.asset = it.link;
    const Probe p = probe(it.link, 8000, cancelled);
    if (it.isWatchedLink()) {
        r.state = p.ok ? 1 : 2;
        r.stamp = p.stamp;
        // (2026-12-13, PR #1: when the file at the link last changed, to show green for apps installed without Assembler)
        r.fileDate = p.modified;
        if (!p.ok) r.error = p.error;
    } else {
        r.state = it.version.isNotEmpty() ? 1 : 2;
        r.version = it.version;
        if (r.state == 2) r.error = "no version";
    }
    if (p.ok && p.size > 0) r.size = p.size;
    return r;
}

// ---- GitHub releases ------------------------------------------------------------------------------------------------

bool Catalog::assetFits(const juce::String& url, const ItemDef& it, bool known) {
    if (!url.startsWith("https://github.com/" + it.repo + "/releases/download/") || !httpsUrl(url)) return false;
    const juce::String low = url.toLowerCase(), name = low.fromLastOccurrenceOf("/", false, false);
    if (name.contains("uninstall")) return false;
    if (known) {
#if JUCE_WINDOWS
        return name.endsWith("win64.exe");
#else
        return name.endsWith("mac.dmg");
#endif
    }
    if (!name.endsWith("." + it.installType)) return false;
    // a zip could be for either system: it must not name the other one
#if JUCE_WINDOWS
    if (it.installType == "zip" && (name.contains("mac") || name.contains("osx") || name.contains("darwin"))) return false;
#else
    // (2026-12-22, bug: "darwin", a usual name for the Mac, has "win" in it)
    if (it.installType == "zip" && name.replace("darwin", "").contains("win")) return false;
#endif
    return true;
}

// a release's answer for this system: its version, its page and the right installer among its files
static Remote fromRelease(const ItemDef& it, bool known, const Catalog::Newest& release) {
    Remote r;
    r.state = 1;
    r.version = release.version;
    r.page = release.page;
    for (auto& [url, size] : release.assets)
        if (Catalog::assetFits(url, it, known)) { r.asset = url; r.size = size; return r; }
    r.error = "no installer for this system";
    return r;
}

// GitHub's own answer: a list with the newest release, or that release alone; an empty version when it can't be read
static Catalog::Newest readRelease(const juce::String& json) {
    const juce::var v = juce::JSON::parse(json);
    const juce::var first = v.isArray() ? (v.size() > 0 ? v[0] : juce::var()) : v;
    Catalog::Newest n;
    n.version = first["tag_name"].toString();
    n.page = first["html_url"].toString();
    if (!plainTag(n.version) || !httpsUrl(n.page)) return {};
    if (auto* files = first["assets"].getArray())
        for (auto& f : *files) n.assets.push_back({ f["browser_download_url"].toString(), (juce::int64)f["size"] });
    return n;
}

// the newest release (betas included unless Bernd picked "stable only")
static Remote fetchGitHub(const ItemDef& it, bool known, const std::map<juce::String, Catalog::Newest>& newest, const Cancelled& cancelled) {
    // 0. Collector's list of the newest releases (updated every 15 minutes, not under GitHub's limit; it includes betas)
    if (!it.stableOnly)
        if (const auto f = newest.find(it.repo.toLowerCase()); f != newest.end()) return fromRelease(it, known, f->second);
    // 1. the manifest already knows the newest release
    if (it.relVersion.isNotEmpty()) return fromRelease(it, known, { it.relVersion, it.relPage, it.relAssets });
    // 2. GitHub itself; its last answer is kept on this computer
    const juce::File cacheFile = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Assembler/releases/" + it.repo.replaceCharacter('/', '_') + (it.stableOnly ? "_stable" : "") + ".json");
    const juce::String api = "https://api.github.com/repos/" + it.repo + (it.stableOnly ? "/releases/latest" : "/releases?per_page=1");
    juce::String body; int status = 0;
    if (httpGet(api, body, status, 6000, cancelled)) {
        const auto release = readRelease(body);
        if (release.version.isEmpty()) return noAnswer("no release");
        if (cacheFile.getParentDirectory().createDirectory()) cacheFile.replaceWithText(body);
        return fromRelease(it, known, release);
    }
    if (status != 404 && cacheFile.existsAsFile()) {
        // GitHub doesn't answer (the limit for anonymous questions, or no connection): the last known release stays
        const auto release = readRelease(cacheFile.loadFileAsString());
        return release.version.isNotEmpty() ? fromRelease(it, known, release) : noAnswer("no connection");
    }
    return noAnswer(status == 0 ? "no connection" : status == 404 ? "no release" : status == 403 || status == 429 ? "GitHub limit"
                                : "GitHub answered " + juce::String(status));
}

// ---- all together --------------------------------------------------------------------------------------------------------

Remote Catalog::fetch(const ItemDef& it, const std::map<juce::String, KnownTool>& known) const {
    const Cancelled cancelled = [this] { return threadShouldExit(); };
    if (it.source == "files") return fetchFiles(it, cancelled);
    if (it.source == "reaper") return fetchReaper(cancelled);
    if (it.source == "sws") return fetchSws(it, cancelled);
    if (it.source == "reapack") return fetchReaPack(it, cancelled);
    if (it.source == "url") return fetchLink(it, cancelled);
    return fetchGitHub(it, it.knownRepo.isNotEmpty() && known.count(it.knownRepo) > 0, newest, cancelled);
}

} // namespace ada

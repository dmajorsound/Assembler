// See Manifest.h.
#include "Manifest.h"
#include "Net.h"
#include "Util.h"
#include "AdaData.h"
#if JUCE_MAC
 #include <sys/sysctl.h>
#endif

namespace ada {

static const char* kKnownList = "https://raw.githubusercontent.com/dmajorsound/Collector/main/tools.json";
// The newest releases: dmajorsound.com first (its download page asks GitHub itself, at most every 5 minutes, and knows a
// new release within minutes), then Collector's file on the "versions" branch (GitHub runs that action late, sometimes
// hours). Both have the same shape.
// Why (2026-12-10): version 0.1.9 beta added Collector's file (updated every 15 minutes, not under GitHub's limit of 60
// questions an hour that a whole school shares); version 0.1.10 beta put dmajorsound.com in front of it.
static const char* kVersionsSite = "https://dmajorsound.com/software/dl.php?info=all";
static const char* kVersionsList = "https://raw.githubusercontent.com/dmajorsound/Collector/versions/versions.json";

#if JUCE_WINDOWS
static constexpr const char* kOs = "win";
#else
static constexpr const char* kOs = "mac";   // (Linux: not shipped; the tests pretend to be a Mac)
#endif

// (2026-12-08, version 0.1.4 beta; used for SWS and, since version 0.1.5 beta, Soundly's own Apple chip download)
// true on a Mac with an Apple chip (also when Assembler itself runs through Rosetta)
static bool appleSilicon() {
#if JUCE_MAC
    int v = 0; size_t n = sizeof(v);
    return sysctlbyname("hw.optional.arm64", &v, &n, nullptr, 0) == 0 && v == 1;
#else
    return false;
#endif
}

// A Mac program file's header: 1 = it runs on the Apple chip (arm64 alone or universal), 0 = Intel only (x86_64),
// -1 = can't tell. Universal files list one entry per chip (20 bytes, or 32 in the 64-bit form), big-endian.
int Catalog::machoChip(const void* data, size_t n) {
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
// true when this Mac's REAPER runs on the Apple chip (false on Intel Macs and with an Intel-only REAPER)
[[maybe_unused]] static bool reaperRunsOnArm() {
    if (!appleSilicon()) return false;
#if JUCE_MAC
    const juce::File home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    for (auto base : { juce::File("/Applications"), home.getChildFile("Applications") })
        for (auto name : { "REAPER.app", "REAPER64.app" }) {
            const juce::File macos = base.getChildFile(name).getChildFile("Contents/MacOS");
            if (!macos.isDirectory()) continue;
            for (auto& exe : macos.findChildFiles(juce::File::findFiles, false, "REAPER*")) {
                juce::FileInputStream in(exe);
                if (!in.openedOk()) continue;
                juce::MemoryBlock head;
                in.readIntoMemoryBlock(head, 8 + 32 * 8);
                const int chip = Catalog::machoChip(head.getData(), head.getSize());
                if (chip >= 0) return chip == 1;
            }
        }
#endif
    return true;
}

static juce::String str(const juce::var& v, const char* key) { return v[key].toString().trim(); }
static bool flag(const juce::var& v, const char* key, bool def) { return v.hasProperty(key) ? (bool)v[key] : def; }

// ---- manifest.json --------------------------------------------------------------------------------------------------
// Every text is checked: it ends up in the window, in file names and - on the Mac - in the one shell script Assembler runs
// with administrator rights. What doesn't pass is left out.

static bool knownType(const juce::String& t) {
#if JUCE_WINDOWS
    return t == "exe" || t == "msi" || t == "zip" || t == "dll";
#else
    return t == "pkg" || t == "dmg" || t == "zip" || t == "dylib";
#endif
}

static juce::String cleanTarget(juce::String t) {
    t = t.trim();
    if (t.isEmpty() || t.length() > 260 || t.contains("..")) return {};
    for (auto p = t.getCharPointer(); !p.isEmpty(); ++p)
        if (*p < ' ' || *p == '"' || *p == '`' || *p == '$' || *p == '<' || *p == '>' || *p == '|' || *p == '*' || *p == '?') return {};
    return t;
}

bool Catalog::parse(const juce::String& json, Manifest& m) {
    const juce::var v = juce::JSON::parse(json);
    if (!v.isObject() || (int)v["schema"] != 1) return false;
    m = {};
    m.revision = (int)v["revision"];
    m.updated = str(v, "updated").substring(0, 40);
    if (const juce::var msg = v["message"]; msg.isObject()) {
        m.message.show = flag(msg, "show", false);
        m.message.title = str(msg, "title").substring(0, 120);
        m.message.body = str(msg, "body").substring(0, 400);
        m.message.notes = msg["notes"].toString().trim().substring(0, 4000);
        m.message.id = str(msg, "id");
        if (!shownText(m.message.title, 120)) m.message.show = false;
        if (!shownText(m.message.body, 400)) m.message.body.clear();
    }
    m.vault = parseVault(v["vault"]);
    if (auto* a = v["items"].getArray())
        for (auto& t : *a) {
            ItemDef d;
            d.id = str(t, "id"); d.name = str(t, "name"); d.what = str(t, "what"); d.group = str(t, "group");
            d.kind = str(t, "kind"); d.iconPath = str(t, "icon"); d.manual = str(t, "manual");
            if (!plainId(d.id) || !shownText(d.name, 40)) continue;
            if (!shownText(d.what, 80)) d.what = d.what.isEmpty() ? juce::String() : d.what.substring(0, 80).replaceCharacters("\r\n\t", "   ");
            if (!shownText(d.group, 40)) d.group = "Apps and extensions";
            if (d.kind != "plugin" && d.kind != "app" && d.kind != "extension" && d.kind != "config") d.kind = "app";
            if (d.iconPath.isNotEmpty() && !repoPath(d.iconPath)) d.iconPath.clear();
            if (d.manual.isNotEmpty() && !httpsUrl(d.manual)) d.manual.clear();
            d.visible = flag(t, "visible", true);
            // (read, but it ticks nothing any more: Bernd wants nothing ticked when Assembler opens, 2026-12-14, PR #8)
            d.preselect = flag(t, "preselect", true);
            d.here = flag(t["platforms"], kOs, true);
            for (auto* f : { "vst3", "au", "clap" })
                if (flag(t["formats"], f, false)) d.formats.add(f);
#if JUCE_WINDOWS
            d.formats.removeString("au");
#endif
            const juce::var src = t["source"];
            d.source = str(src, "type");
            // Why (2026-12-21, Bernd: "Schülerinnen sollen so wenig wie möglich konfigurieren, alles an seinem richtigen
            // Platz, ich will als Admin volle Kontrolle"): for SWS and ReaPack, Bernd's entry decides what students see
            // (shown or hidden, name, text, section, Mac/Windows); how and where they are installed is Assembler's own,
            // so a link or "dmg" in the list can't put a web page or the old disk image in the place of the right file.
            if (d.id == "sws" || d.id == "reapack") {
                d.source = d.id;
                d.kind = "extension";
            }
            const juce::var ins = t["install"];
#if JUCE_WINDOWS
            d.installType = str(ins, "winType");
            d.detectId = str(ins, "detectWin");
#else
            d.installType = str(ins, "macType");
            d.detectId = str(ins, "detectMac");
#endif
            d.winArgs = str(ins, "winArgs");
            d.admin = flag(ins, "admin", true);
            if (d.detectId.isNotEmpty() && !plain(d.detectId, 100, " ._-+()")) d.detectId.clear();
            // Windows: the setup's switches - "/" or "-" options only, nothing a shell could read
            juce::StringArray args;
            for (auto& a2 : juce::StringArray::fromTokens(d.winArgs, " ", "\""))
                if ((a2.startsWith("/") || a2.startsWith("-")) && plain(a2, 80, "/-=_.:,\\")) args.add(a2);
            d.winArgs = args.joinIntoString(" ");

            if (d.source == "url") {
                d.detect = str(src, "detect") == "manual" ? "manual" : "auto";
                d.version = str(src, "version");
                d.link = str(src, kOs);
                // a Mac with an Apple chip gets its own download, when the manifest has one ("macArm")
                if (appleSilicon() && httpsUrl(str(src, "macArm"))) d.link = str(src, "macArm");
                if (d.version.isNotEmpty() && !plainTag(d.version)) d.version.clear();
                if (!httpsUrl(d.link)) d.link.clear();
                if (d.link.isEmpty()) d.here = false;            // no link for this system: not offered here
                if (!knownType(d.installType)) continue;
            } else if (d.source == "github") {
                d.repo = str(src, "repo");
                d.stableOnly = str(src, "channel") == "stable";
                // (2026-12-08, version 0.1.6 beta)
                {   // the admin page looked the newest release up and wrote it down: students' Assembler then doesn't ask GitHub
                    const juce::var rel = src["release"];
                    if (rel.isObject() && plainTag(str(rel, "version")) && httpsUrl(str(rel, "page"))) {
                        d.relVersion = str(rel, "version");
                        d.relPage = str(rel, "page");
                        if (auto* as = rel["assets"].getArray())
                            for (auto& a : *as) if (httpsUrl(str(a, "url"))) d.relAssets.push_back({ str(a, "url"), (juce::int64)a["size"] });
                    }
                }
                if (!plain(d.repo, 100, "/._-") || d.repo.indexOfChar('/') <= 0 || d.repo.contains("..")) continue;
                if (!knownType(d.installType)) continue;
            } else if (d.source == "reaper" || d.source == "sws" || d.source == "reapack") {
                // (2026-12-21, Bernd's decision) SWS (like ReaPack) is copied as a plain extension file, whatever the
                // published list says (Bernd's list on dmajorsound.com has "dmg" / "exe" for SWS from before)
                if (d.source == "sws" || d.source == "reapack") {
                    d.detectId = d.source == "sws" ? "extension reaper_sws" : "extension reaper_reapack";
#if JUCE_WINDOWS
                    d.installType = "dll";
#else
                    d.installType = "dylib";
#endif
                    d.admin = false;
                    d.winArgs.clear();
                    // Why (2026-12-21, Bernd's decision on the card "Version festhaltbar"): Bernd can hold SWS or ReaPack at
                    // one version in his admin (e.g. until he has tried a new SWS himself). Empty = the newest stable one.
                    const juce::String pin = str(src, "version");
                    d.version = pin.containsOnly("0123456789.") && plainTag(pin) && pin.containsAnyOf("0123456789") ? pin : juce::String();
                }
                // Bernd's ReaPack lists (source.lists: [{name, url, on, autoinstall}]); a line ReaPack couldn't read is left out
                if (d.source == "reapack")
                    if (auto* ls = src["lists"].getArray()) {
                        juce::String ini = "[remotes]\n";
                        int k = 0;
                        for (auto& l : *ls) {
                            if (k >= 40) break;
                            const juce::String name = str(l, "name"), url = str(l, "url");
                            if (name.containsAnyOf("|\r\n") || url.containsAnyOf("|\r\n")) continue;
                            const bool on = !l.hasProperty("on") || (bool)l["on"], ai = !l.hasProperty("autoinstall") || (bool)l["autoinstall"];
                            ini << "remote" << k++ << "=" << name << "|" << url << "|" << (on ? "1" : "0") << "|" << (ai ? "1" : "0") << "\n";
                        }
                        // (the same check ReaPack's lines get when Assembler reads a reapack.ini)
                        d.reapackLists = readReaPackLists(ini);
                    }
                if (!knownType(d.installType)) continue;       // (the page that tells the newest version is Assembler's own business)
            } else if (d.source == "files") {
                d.rev = (int)t["rev"];
                if (auto* fs = t["files"].getArray())
                    for (auto& f : *fs) {
                        FileDef fd;
                        fd.name = str(f, "name"); fd.path = str(f, "path"); fd.url = str(f, "url"); fd.sha256 = str(f, "sha256").toLowerCase();
                        fd.target = cleanTarget(str(f, kOs)); fd.mode = str(f, "mode");
                        fd.size = (juce::int64)f["size"];
                        if (fd.url.isNotEmpty()) { if (!httpsUrl(fd.url)) continue; fd.path.clear(); }
                        else if (!repoPath(fd.path)) continue;
                        if (!plain(fd.name, 120, " ._-+()") || fd.name.startsWith(".") || fd.target.isEmpty()) continue;
                        if (fd.sha256.isNotEmpty() && !(fd.sha256.length() == 64 && fd.sha256.containsOnly("0123456789abcdef"))) fd.sha256.clear();
                        if (fd.mode != "add" && fd.mode != "merge" && fd.mode != "unzip") fd.mode = "replace";
                        d.files.push_back(fd);
                    }
                if (d.files.empty()) d.here = false;
            } else continue;

            bool dup = false;
            for (auto& x : m.items) dup = dup || x.id == d.id;
            if (!dup && m.items.size() < 80) m.items.push_back(d);
        }
    return true;
}

// ---- Collector's tools.json: how the dmajorsound installers are driven -----------------------------------------------

void Catalog::parseKnown(const juce::String& json, std::map<juce::String, KnownTool>& known) {
    const juce::var v = juce::JSON::parse(json);
    if (!v.isObject() || (int)v["schema"] != 1) return;
    known.clear();
    if (auto* a = v["tools"].getArray())
        for (auto& t : *a) {
            const juce::var o = t[kOs];
            if (!o.isObject()) continue;
            KnownTool k;
            k.repo = str(t, "repo");
            k.plugin = str(t, "kind") == "plugin";
            k.pkg = str(o, "pkg"); k.uninstall = str(o, "uninstall"); k.receipt = str(o, "receipt");
            k.bundle = str(o, "bundle"); k.file = str(o, "file"); k.appid = str(o, "appid");
            k.admin = flag(o, "admin", true);
            if (!plain(k.repo, 60, "._-")) continue;
            if (k.pkg.isNotEmpty() && !plain(k.pkg, 60, " ._-!")) continue;
            if (k.uninstall.isNotEmpty() && !plain(k.uninstall, 60, " ._-!")) k.uninstall.clear();
            if (k.receipt.isNotEmpty() && !plain(k.receipt, 80, ".-_")) continue;
            if (k.bundle.isNotEmpty() && !plain(k.bundle, 40, "._-")) continue;
            if (k.file.isNotEmpty() && !plain(k.file, 200, " ._-/\\~%")) continue;
            if (k.appid.isNotEmpty() && !plain(k.appid, 60, "{}-_ ")) continue;
            if (auto* f = o["formats"].getDynamicObject())
                for (auto& p : f->getProperties())
                    if (plainId(p.name.toString()) && plainId(p.value.toString())) k.formats[p.name.toString()] = p.value.toString();
            if (auto* al = o["always"].getArray())
                for (auto& x : *al) if (plainId(x.toString())) k.always.add(x.toString());
#if JUCE_WINDOWS
            k.valid = k.appid.isNotEmpty();
#else
            k.valid = k.pkg.isNotEmpty();
#endif
            if (k.valid) known[k.repo.toLowerCase()] = k;
        }
}

const ItemDef* Catalog::Snapshot::item(const juce::String& id) const {
    for (auto& i : manifest.items) if (i.id == id) return &i;
    return nullptr;
}

const KnownTool* Catalog::Snapshot::knownFor(const ItemDef& it) const {
    if (it.knownRepo.isEmpty()) return nullptr;
    const auto f = known.find(it.knownRepo.toLowerCase());
    return f == known.end() ? nullptr : &f->second;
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

// Collector's versions.json: { "tools": { "ahh": { "tag", "page", "files": [ { "url", "size" } ] }, ... } }.
// The repository comes from the release page, so no extra list is needed.
void Catalog::parseVersions(const juce::String& json, std::map<juce::String, Newest>& out) {
    out.clear();
    const juce::var root = juce::JSON::parse(json);
    auto* tools = root["tools"].getDynamicObject();
    if (tools == nullptr) return;
    for (auto& p : tools->getProperties()) {
        const juce::var& t = p.value;
        Newest n;
        n.version = t["tag"].toString();
        n.page = t["page"].toString();
        if (!plainTag(n.version) || !httpsUrl(n.page) || !n.page.startsWith("https://github.com/")) continue;
        const juce::StringArray parts = juce::StringArray::fromTokens(n.page.fromFirstOccurrenceOf("https://github.com/", false, false), "/", "");
        if (parts.size() < 2) continue;
        const juce::String repo = parts[0] + "/" + parts[1];
        if (auto* fs = t["files"].getArray())
            for (auto& f : *fs) if (httpsUrl(f["url"].toString())) n.assets.push_back({ f["url"].toString(), (juce::int64)f["size"] });
        out[repo.toLowerCase()] = n;
    }
}

// ---- loading --------------------------------------------------------------------------------------------------------

static juce::Image builtInIcon(const ItemDef& d) {
    // built in: by the item's id (the four dmajorsound tools), or by the file name of its thumbnail ("icons/reaperblue.png")
    juce::StringArray names;
    names.add(d.id);
    if (d.iconPath.isNotEmpty()) names.add(juce::File::createFileWithoutCheckingPath("/" + d.iconPath).getFileNameWithoutExtension());
    for (auto& n : names) {
        int size = 0;
        const juce::String res = n.retainCharacters("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") + "_png";
        if (auto* data = AdaData::getNamedResource(res.toRawUTF8(), size))
            return juce::ImageFileFormat::loadFrom(data, (size_t)size);
    }
    return {};
}

// (2026-12-07, version 0.1.2 beta: "Fixed REAPER and SWS items")
// REAPER and SWS are always in the list, even when the published list doesn't have them
// Why ReaPack too (2026-12-21, Bernd's wish): it belongs with REAPER like SWS, and the list students see comes from Bernd's
// admin on dmajorsound.com - as a fixed item ReaPack shows up without a change there (Bernd can still put it into his list).
static void addFixedItems(Manifest& m) {
    Manifest b;
    if (!Catalog::parse(juce::String::fromUTF8(AdaData::manifest_builtin_json, AdaData::manifest_builtin_jsonSize), b)) return;
    std::vector<ItemDef> add;
    for (auto& d : b.items) {
        if (d.id != "reaper" && d.id != "sws" && d.id != "reapack") continue;
        bool have = false;
        for (auto& x : m.items) have = have || x.id == d.id;
        if (!have) add.push_back(d);
    }
    m.items.insert(m.items.begin(), add.begin(), add.end());
}

static juce::File manifestCache() { return cacheFolder().getChildFile("manifest.json"); }

static void linkKnown(Manifest& m, const std::map<juce::String, KnownTool>& known) {
    for (auto& it : m.items) {
        it.knownRepo.clear();
        if (it.source != "github" || !it.repo.startsWithIgnoreCase("dmajorsound/")) continue;
        const juce::String name = it.repo.fromFirstOccurrenceOf("/", false, false).toLowerCase();
        if (known.count(name)) it.knownRepo = name;
    }
}

Catalog::Catalog() : juce::Thread("Assembler catalog") {
    // the list from last time (or the built-in one) first, so the window is never empty
    parseKnown(juce::String::fromUTF8(AdaData::collector_tools_json, AdaData::collector_tools_jsonSize), s.known);
    Manifest m;
    const juce::String cached = manifestCache().loadFileAsString();
    if (!(cached.isNotEmpty() && parse(cached, m)))
        parse(juce::String::fromUTF8(AdaData::manifest_builtin_json, AdaData::manifest_builtin_jsonSize), m);
    addFixedItems(m);
    linkKnown(m, s.known);
    s.manifest = m;
    for (auto& d : m.items) if (auto img = builtInIcon(d); img.isValid()) s.icons[d.id] = img;
    startThread(juce::Thread::Priority::normal);
}

Catalog::~Catalog() { cancelPendingUpdate(); stopThread(15000); }

void Catalog::refresh() {
    if (isThreadRunning()) return;
    { std::lock_guard<std::mutex> l(mu); s.loading = true; s.problem.clear(); s.remote.clear(); }
    triggerAsyncUpdate();
    startThread(juce::Thread::Priority::normal);
}

Catalog::Snapshot Catalog::snapshot() const { std::lock_guard<std::mutex> l(mu); return s; }

void Catalog::handleAsyncUpdate() { if (onChange) onChange(); }

void Catalog::run() {
    const auto cancelled = [this] { return threadShouldExit(); };
    // 1. the manifest, and Collector's list of the dmajorsound installers
    juce::String body; int status = 0;
    Manifest m;
    // Why (2026-12-08, version 0.1.7 beta): the list Bernd publishes is read from dmajorsound.com first; GitHub is the fallback.
    bool fromNet = httpGet(juce::String(kServer) + "manifest.json", body, status, 8000, cancelled, 1000000) && parse(body, m);
    if (!fromNet && !threadShouldExit()) { m = Manifest(); fromNet = httpGet(juce::String(kRaw) + "manifest.json", body, status, 8000, cancelled, 1000000) && parse(body, m); }
    if (threadShouldExit()) return;
    if (fromNet) { manifestCache().getParentDirectory().createDirectory(); manifestCache().replaceWithText(body); }
    std::map<juce::String, KnownTool> known;
    juce::String kb;
    if (httpGet(kKnownList, kb, status, 6000, cancelled, 300000)) parseKnown(kb, known);
    {   // the newest releases of Bernd's tools: asked fresh every time, the manifest's baked copy is only the fallback
        newest.clear();
        for (auto* url : { kVersionsSite, kVersionsList }) {
            juce::String vb; int vs = 0;
            if (threadShouldExit()) break;
            if (httpGet(url, vb, vs, 6000, cancelled, 300000)) parseVersions(vb, newest);
            if (!newest.empty()) break;
        }
    }
    if (threadShouldExit()) return;
    {
        std::lock_guard<std::mutex> l(mu);
        if (!known.empty()) s.known = known;
        if (fromNet) { addFixedItems(m); s.manifest = m; }
        linkKnown(s.manifest, s.known);
        m = s.manifest;
        known = s.known;
        s.fromNetwork = fromNet;
        if (!fromNet)
            s.problem = status == 404 ? "Assembler can't read its list yet: the Assembler repository is private or has no manifest.json."
                                      : "GitHub can't be reached. Check your internet connection, then try again (arrow at the top right).";
    }
    triggerAsyncUpdate();
    // 2. what is newest, item by item
    for (auto& it : m.items) {
        if (threadShouldExit()) return;
        if (!it.here || !it.visible) continue;
        const Remote r = fetch(it, known);
        { std::lock_guard<std::mutex> l(mu); s.remote[it.id] = r; }
        triggerAsyncUpdate();
    }
    // 3. icons that aren't built in
    for (auto& it : m.items) {
        if (threadShouldExit()) return;
        bool have;
        { std::lock_guard<std::mutex> l(mu); have = s.icons[it.id].isValid(); }
        if (!have) if (auto img = builtInIcon(it); img.isValid()) { std::lock_guard<std::mutex> l(mu); s.icons[it.id] = img; have = true; }
        if (have || it.iconPath.isEmpty()) continue;
        juce::MemoryBlock mb; int st = 0;
        if (httpGetData(juce::String(kServer) + it.iconPath, mb, st, 6000, cancelled, 1000000)
            || httpGetData(juce::String(kRaw) + it.iconPath, mb, st, 6000, cancelled, 1000000)) {
            auto img = juce::ImageFileFormat::loadFrom(mb.getData(), mb.getSize());
            std::lock_guard<std::mutex> l(mu); s.icons[it.id] = img;
        }
    }
    { std::lock_guard<std::mutex> l(mu); s.loading = false; }
    triggerAsyncUpdate();
}

// the text between "begin" and "end" when it starts at the last quote before "end" (a link in a web page)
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
static Remote fetchReaper(const ItemDef& it, const Cancelled& cancelled) {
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
    juce::ignoreUnused(it);
    if (auto p = probe(link, 8000, cancelled); p.ok && p.size > 0) r.size = p.size;
    return r;
}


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

Remote Catalog::fetch(const ItemDef& it, const std::map<juce::String, KnownTool>& known) {
    Remote r;
    const auto cancelled = [this] { return threadShouldExit(); };
    if (it.source == "files") {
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
    if (it.source == "reaper") return fetchReaper(it, cancelled);
    if (it.source == "sws") return fetchSws(it, cancelled);
    if (it.source == "reapack") return fetchReaPack(it, cancelled);
    if (it.source == "url") {
        r.asset = it.link;
        const Probe p = probe(it.link, 8000, cancelled);
        if (it.detect == "manual") {
            r.state = it.version.isNotEmpty() ? 1 : 2;
            r.version = it.version;
            if (r.state == 2) r.error = "no version";
        } else {
            r.state = p.ok ? 1 : 2;
            r.stamp = p.stamp;
            // (2026-12-13, PR #1: when the file at the link last changed, to show green for apps installed without Assembler)
            r.fileDate = p.modified;
            if (!p.ok) r.error = p.error;
        }
        if (p.ok && p.size > 0) r.size = p.size;
        return r;
    }
    // github: the newest release (betas included unless Bernd picked "stable only")
    const bool isKnown = it.knownRepo.isNotEmpty() && known.count(it.knownRepo);
    juce::String body; int status = 0;
    // 0. Collector's list of the newest releases (updated every 15 minutes, not under GitHub's limit; it includes betas)
    if (!it.stableOnly) {
        const auto f = newest.find(it.repo.toLowerCase());
        if (f != newest.end()) {
            r.version = f->second.version; r.page = f->second.page;
            for (auto& a : f->second.assets) if (assetFits(a.first, it, isKnown)) { r.asset = a.first; r.size = a.second; break; }
            r.state = 1;
            if (r.asset.isEmpty()) r.error = "no installer for this system";
            return r;
        }
    }
    // 1. the manifest already knows the newest release
    if (it.relVersion.isNotEmpty()) {
        r.version = it.relVersion; r.page = it.relPage;
        for (auto& a : it.relAssets) if (assetFits(a.first, it, isKnown)) { r.asset = a.first; r.size = a.second; break; }
        r.state = 1;
        if (r.asset.isEmpty()) r.error = "no installer for this system";
        return r;
    }
    // 2. the last answer GitHub gave (kept on this computer), used when GitHub doesn't answer
    const juce::File cacheFile = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Assembler/releases/" + it.repo.replaceCharacter('/', '_') + (it.stableOnly ? "_stable" : "") + ".json");
    const juce::String api = "https://api.github.com/repos/" + it.repo + (it.stableOnly ? "/releases/latest" : "/releases?per_page=1");
    if (httpGet(api, body, status, 6000, cancelled)) {
        const juce::var v = juce::JSON::parse(body);
        const juce::var first = v.isArray() ? (v.size() > 0 ? v[0] : juce::var()) : v;
        r.version = first["tag_name"].toString();
        r.page = first["html_url"].toString();
        if (!plainTag(r.version) || !httpsUrl(r.page)) { r.version.clear(); r.page.clear(); }
        if (auto* files = first["assets"].getArray())
            for (auto& f : *files) {
                const juce::String u = f["browser_download_url"].toString();
                if (assetFits(u, it, isKnown)) { r.asset = u; r.size = (juce::int64)f["size"]; break; }
            }
        r.state = r.version.isNotEmpty() ? 1 : 2;
        if (r.state == 1 && cacheFile.getParentDirectory().createDirectory()) cacheFile.replaceWithText(body);
        if (r.state == 2) r.error = "no release";
        else if (r.asset.isEmpty()) r.error = "no installer for this system";
    } else if (status != 404 && cacheFile.existsAsFile()) {
        // GitHub doesn't answer (the limit for anonymous questions, or no connection): the last known release stays
        const juce::var v = juce::JSON::parse(cacheFile.loadFileAsString());
        const juce::var first = v.isArray() ? (v.size() > 0 ? v[0] : juce::var()) : v;
        r.version = first["tag_name"].toString();
        r.page = first["html_url"].toString();
        if (plainTag(r.version) && httpsUrl(r.page)) {
            if (auto* files = first["assets"].getArray())
                for (auto& f : *files) {
                    const juce::String u = f["browser_download_url"].toString();
                    if (assetFits(u, it, isKnown)) { r.asset = u; r.size = (juce::int64)f["size"]; break; }
                }
            r.state = 1;
            if (r.asset.isEmpty()) r.error = "no installer for this system";
        }
        if (r.state != 1) { r.state = 2; r.error = "no connection"; }
    } else {
        r.state = 2;
        r.error = status == 0 ? "no connection" : status == 404 ? "no release" : status == 403 || status == 429 ? "GitHub limit" : "GitHub answered " + juce::String(status);
    }
    return r;
}

} // namespace ada

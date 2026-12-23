// See Manifest.h: reads and checks manifest.json, Collector's tools.json and its versions.json.
#include "Manifest.h"
#include "MacChip.h"
#include "Util.h"

namespace ada {

#if JUCE_WINDOWS
static constexpr const char* kOs = "win";
#else
static constexpr const char* kOs = "mac";   // (Linux: not shipped; the tests pretend to be a Mac)
#endif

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

static Message parseMessage(const juce::var& v) {
    Message m;
    if (!v.isObject()) return m;
    m.show = flag(v, "show", false);
    m.title = str(v, "title").substring(0, 120);
    m.body = str(v, "body").substring(0, 400);
    m.notes = str(v, "notes").substring(0, 4000);
    m.id = str(v, "id");
    if (!shownText(m.title, 120)) m.show = false;
    if (!shownText(m.body, 400)) m.body.clear();
    return m;
}

// how it is installed and found on this system
static void parseInstall(const juce::var& v, ItemDef& d) {
#if JUCE_WINDOWS
    d.installType = str(v, "winType");
    d.detectId = str(v, "detectWin");
#else
    d.installType = str(v, "macType");
    d.detectId = str(v, "detectMac");
#endif
    d.admin = flag(v, "admin", true);
    if (d.detectId.isNotEmpty() && !plain(d.detectId, 100, " ._-+()")) d.detectId.clear();
    // Windows: the setup's switches - "/" or "-" options only, nothing a shell could read
    juce::StringArray args;
    for (auto& a : juce::StringArray::fromTokens(str(v, "winArgs"), " ", "\""))
        if ((a.startsWith("/") || a.startsWith("-")) && plain(a, 80, "/-=_.:,\\")) args.add(a);
    d.winArgs = args.joinIntoString(" ");
}

// The sources: each reads its own part of the entry and returns false when the item can't be offered

static bool parseLink(const juce::var& src, ItemDef& d) {
    d.detect = str(src, "detect") == "manual" ? "manual" : "auto";
    d.version = str(src, "version");
    d.link = str(src, kOs);
    // a Mac with an Apple chip gets its own download, when the manifest has one ("macArm")
    if (appleSilicon() && httpsUrl(str(src, "macArm"))) d.link = str(src, "macArm");
    if (d.version.isNotEmpty() && !plainTag(d.version)) d.version.clear();
    if (!httpsUrl(d.link)) d.link.clear();
    if (d.link.isEmpty()) d.here = false;            // no link for this system: not offered here
    return knownType(d.installType);
}

static bool parseGitHub(const juce::var& src, ItemDef& d) {
    d.repo = str(src, "repo");
    d.stableOnly = str(src, "channel") == "stable";
    // the admin page looked the newest release up and wrote it down: students' Assembler then doesn't ask GitHub
    // (2026-12-08, version 0.1.6 beta)
    const juce::var rel = src["release"];
    if (rel.isObject() && plainTag(str(rel, "version")) && httpsUrl(str(rel, "page"))) {
        d.relVersion = str(rel, "version");
        d.relPage = str(rel, "page");
        if (auto* as = rel["assets"].getArray())
            for (auto& a : *as) if (httpsUrl(str(a, "url"))) d.relAssets.push_back({ str(a, "url"), (juce::int64)a["size"] });
    }
    return plain(d.repo, 100, "/._-") && d.repo.indexOfChar('/') > 0 && !d.repo.contains("..") && knownType(d.installType);
}

// (2026-12-21, Bernd's decision) SWS (like ReaPack) is copied as a plain extension file, whatever the
// published list says (Bernd's list on dmajorsound.com has "dmg" / "exe" for SWS from before)
static bool parseExtension(const juce::var& src, ItemDef& d) {
    d.detectId = "extension reaper_" + d.source;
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
    if (pin.containsOnly("0123456789.") && plainTag(pin) && pin.containsAnyOf("0123456789")) d.version = pin;
    return true;
}

// Bernd's ReaPack lists (source.lists: [{name, url, on, autoinstall}]); a line ReaPack couldn't read is left out
static std::vector<ReaPackList> parseReaPackLists(const juce::var& lists) {
    auto* ls = lists.getArray();
    if (ls == nullptr) return {};
    juce::String ini = "[remotes]\n";
    int k = 0;
    for (auto& l : *ls) {
        if (k >= 40) break;
        const juce::String name = str(l, "name"), url = str(l, "url");
        if (name.containsAnyOf("|\r\n") || url.containsAnyOf("|\r\n")) continue;
        ini << "remote" << k++ << "=" << name << "|" << url << "|" << (flag(l, "on", true) ? "1" : "0") << "|" << (flag(l, "autoinstall", true) ? "1" : "0") << "\n";
    }
    // (the same check ReaPack's lines get when Assembler reads a reapack.ini)
    return readReaPackLists(ini);
}

static bool parseFiles(const juce::var& entry, ItemDef& d) {
    d.rev = (int)entry["rev"];
    if (auto* fs = entry["files"].getArray())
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
    return true;
}

static bool parseSource(const juce::var& entry, ItemDef& d) {
    const juce::var src = entry["source"];
    if (d.source == "url") return parseLink(src, d);
    if (d.source == "github") return parseGitHub(src, d);
    if (d.source == "files") return parseFiles(entry, d);
    if (d.source == "reaper") return knownType(d.installType);       // (the page that tells the newest version is Assembler's own business)
    if (d.source == "sws") return parseExtension(src, d);
    if (d.source == "reapack") { d.reapackLists = parseReaPackLists(src["lists"]); return parseExtension(src, d); }
    return false;
}

static bool parseItem(const juce::var& t, ItemDef& d) {
    d.id = str(t, "id"); d.name = str(t, "name"); d.what = str(t, "what"); d.group = str(t, "group");
    d.kind = str(t, "kind"); d.iconPath = str(t, "icon"); d.manual = str(t, "manual");
    if (!plainId(d.id) || !shownText(d.name, 40)) return false;
    if (!shownText(d.what, 80)) d.what = d.what.substring(0, 80).replaceCharacters("\r\n\t", "   ");
    if (!shownText(d.group, 40)) d.group = "Apps and extensions";
    if (d.kind != "plugin" && d.kind != "app" && d.kind != "extension" && d.kind != "config") d.kind = "app";
    if (d.iconPath.isNotEmpty() && !repoPath(d.iconPath)) d.iconPath.clear();
    if (d.manual.isNotEmpty() && !httpsUrl(d.manual)) d.manual.clear();
    d.visible = flag(t, "visible", true);
    // (older lists also have "preselect"; not read: Bernd wants nothing ticked when Assembler opens, 2026-12-14, PR #8)
    d.here = flag(t["platforms"], kOs, true);
    d.source = str(t["source"], "type");
    // Why (2026-12-21, Bernd: "Schülerinnen sollen so wenig wie möglich konfigurieren, alles an seinem richtigen
    // Platz, ich will als Admin volle Kontrolle"): for SWS and ReaPack, Bernd's entry decides what students see
    // (shown or hidden, name, text, section, Mac/Windows); how and where they are installed is Assembler's own,
    // so a link or "dmg" in the list can't put a web page or the old disk image in the place of the right file.
    if (d.id == "sws" || d.id == "reapack") {
        d.source = d.id;
        d.kind = "extension";
    }
    parseInstall(t["install"], d);
    return parseSource(t, d);
}

bool Catalog::parse(const juce::String& json, Manifest& m) {
    const juce::var v = juce::JSON::parse(json);
    if (!v.isObject() || (int)v["schema"] != 1) return false;
    m = {};
    m.revision = (int)v["revision"];
    m.message = parseMessage(v["message"]);
    m.vault = parseVault(v["vault"]);
    if (auto* entries = v["items"].getArray())
        for (auto& entry : *entries) {
            ItemDef d;
            if (m.items.size() >= 80 || !parseItem(entry, d)) continue;
            if (std::none_of(m.items.begin(), m.items.end(), [&](const ItemDef& x) { return x.id == d.id; })) m.items.push_back(std::move(d));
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
            k.pkg = str(o, "pkg"); k.receipt = str(o, "receipt");
            k.bundle = str(o, "bundle"); k.file = str(o, "file"); k.appid = str(o, "appid");
            k.admin = flag(o, "admin", true);
            if (!plain(k.repo, 60, "._-")) continue;
            if (k.pkg.isNotEmpty() && !plain(k.pkg, 60, " ._-!")) continue;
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

} // namespace ada

// See Manifest.h: loads the list in the background, then what is newest for every item, then the icons.
#include "Manifest.h"
#include "Net.h"
#include "Util.h"
#include "AdaData.h"

namespace ada {

static const char* kKnownList = "https://raw.githubusercontent.com/dmajorsound/Collector/main/tools.json";
// The newest releases: dmajorsound.com first (its download page asks GitHub itself, at most every 5 minutes, and knows a
// new release within minutes), then Collector's file on the "versions" branch (GitHub runs that action late, sometimes
// hours). Both have the same shape.
// Why (2026-12-10): version 0.1.9 beta added Collector's file (updated every 15 minutes, not under GitHub's limit of 60
// questions an hour that a whole school shares); version 0.1.10 beta put dmajorsound.com in front of it.
static const char* kVersionsSite = "https://dmajorsound.com/software/dl.php?info=all";
static const char* kVersionsList = "https://raw.githubusercontent.com/dmajorsound/Collector/versions/versions.json";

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
        if (!fromNet)
            s.problem = status == 404 ? "Assembler can't read its list yet: the Assembler repository is private or has no manifest.json."
                                      : "GitHub can't be reached. Check your internet connection, then try again (arrow at the top right).";
    }
    triggerAsyncUpdate();
    // 2. what is newest, then the icons that aren't built in.
    // Why several at once (2026-12-23, Bernd's wish: make it faster): most of the time goes into waiting for the servers'
    // answers. One after the other, one slow server held up all tools after it. Four at once is little for every server.
    std::vector<const ItemDef*> shown;
    for (auto& it : m.items) if (it.here && it.visible) shown.push_back(&it);
    runInParallel((int)shown.size(), 4, [&](int i) {
        if (threadShouldExit()) return;
        const ItemDef& it = *shown[(size_t)i];
        const Remote r = fetch(it, known);
        { std::lock_guard<std::mutex> l(mu); s.remote[it.id] = r; }
        triggerAsyncUpdate();
    });
    runInParallel((int)m.items.size(), 4, [&](int i) { if (!threadShouldExit()) loadIcon(m.items[(size_t)i]); });
    if (threadShouldExit()) return;
    { std::lock_guard<std::mutex> l(mu); s.loading = false; }
    triggerAsyncUpdate();
}

void Catalog::loadIcon(const ItemDef& it) {
    { std::lock_guard<std::mutex> l(mu); if (s.icons[it.id].isValid()) return; }
    juce::Image img = builtInIcon(it);
    if (!img.isValid() && it.iconPath.isNotEmpty()) {
        const auto cancelled = [this] { return threadShouldExit(); };
        juce::MemoryBlock mb; int status = 0;
        if (httpGetData(juce::String(kServer) + it.iconPath, mb, status, 6000, cancelled, 1000000)
            || httpGetData(juce::String(kRaw) + it.iconPath, mb, status, 6000, cancelled, 1000000))
            img = juce::ImageFileFormat::loadFrom(mb.getData(), mb.getSize());
    }
    if (img.isValid()) { std::lock_guard<std::mutex> l(mu); s.icons[it.id] = img; }
}

// ---- the state, as the window asks for it ------------------------------------------------------------------------------

const ItemDef* Catalog::Snapshot::item(const juce::String& id) const {
    for (auto& i : manifest.items) if (i.id == id) return &i;
    return nullptr;
}

const KnownTool* Catalog::Snapshot::knownFor(const ItemDef& it) const {
    if (it.knownRepo.isEmpty()) return nullptr;
    const auto f = known.find(it.knownRepo.toLowerCase());
    return f == known.end() ? nullptr : &f->second;
}

} // namespace ada

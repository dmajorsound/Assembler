// Linux only, not shipped: draws ADA's window in a few made-up states into PNG files, so the layout can be checked
// without a Mac or a PC.   ada_snapshot <folder>
#include "MainComponent.h"
#include "Look.h"
#include "AdaData.h"

using namespace ada;

static void shot(MainComponent& c, const juce::File& f, float scale) {
    auto img = c.createComponentSnapshot(c.getLocalBounds(), true, scale);
    f.deleteFile();
    juce::FileOutputStream out(f);
    juce::PNGImageFormat().writeImageToStream(img, out);
}

static ItemDef link(const char* id, const char* name, const char* what, const char* detect, const char* version) {
    ItemDef d;
    d.id = id; d.name = name; d.what = what; d.group = "Apps and extensions"; d.kind = "app";
    d.source = "url"; d.detect = detect; d.version = version; d.link = "https://example.com/" + juce::String(id) + ".dmg";
    d.installType = "dmg";
    return d;
}

static ItemDef files(const char* id, const char* name, const char* what, int rev) {
    ItemDef d;
    d.id = id; d.name = name; d.what = what; d.group = "REAPER setup"; d.kind = "config"; d.source = "files"; d.rev = rev;
    FileDef f; f.name = "x"; f.path = "files/x"; f.target = "{REAPER}/KeyMaps"; f.size = 40000;
    d.files.push_back(f);
    return d;
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File dir(argc > 1 ? juce::String(argv[1]) : juce::String("/tmp/ada-shots"));
    dir.createDirectory();

    Catalog::Snapshot s;
    Catalog::parse(juce::String::fromUTF8(AdaData::manifest_builtin_json, AdaData::manifest_builtin_jsonSize), s.manifest);
    Catalog::parseKnown(juce::String::fromUTF8(AdaData::collector_tools_json, AdaData::collector_tools_jsonSize), s.known);
    for (auto& it : s.manifest.items) it.knownRepo = it.repo.fromFirstOccurrenceOf("/", false, false).toLowerCase();
    s.manifest.items.push_back(link("reapack", "ReaPack", "Package manager", "manual", "1.2.5"));
    s.manifest.items.push_back(link("spitfire-labs", "Spitfire LABS", "Free sample instruments", "auto", ""));
    s.manifest.items.push_back(files("film-keys", "Film Sound shortcuts", "Shortcuts, menus, toolbars", 12));
    s.manifest.items.push_back(files("dialog-scripts", "Dialogue edit scripts", "Dialogue cutting actions", 4));
    s.manifest.message = { true, "New from Bernd: 2 updates are ready", "New Film Sound shortcuts for the Dialogue Edit course, plus Alfred 1.4.0.", "Notes", "12" };
    const char* tags[] = { "v1.3.5", "v1.4.0", "v1.2.0", "v0.9.1" };
    const juce::int64 sizes[] = { 9500000, 360000000, 7000000, 2500000 };
    for (int i = 0; i < 4; i++) {
        Remote r; r.state = 1; r.version = tags[i]; r.asset = "https://github.com/x/y/releases/download/v1/z-mac.dmg"; r.size = sizes[i];
        s.remote[s.manifest.items[(size_t)i].id] = r;
        int sz = 0;
        if (auto* d = AdaData::getNamedResource((s.manifest.items[(size_t)i].id + "_png").toRawUTF8(), sz))
            s.icons[s.manifest.items[(size_t)i].id] = juce::ImageFileFormat::loadFrom(d, (size_t)sz);
    }
    { Remote r; r.state = 1; r.version = "1.2.5"; r.asset = "https://example.com/reapack.dmg"; r.size = 2000000; s.remote["reapack"] = r; }
    { Remote r; r.state = 1; r.stamp = "etag:new"; r.asset = "https://example.com/labs.dmg"; r.size = 150000000; s.remote["spitfire-labs"] = r; }
    { Remote r; r.state = 1; r.version = "r12"; r.size = 60000; s.remote["film-keys"] = r; }
    { Remote r; r.state = 1; r.version = "r4"; r.size = 9400; s.remote["dialog-scripts"] = r; }
    s.loading = false; s.fromNetwork = true;

    std::map<juce::String, InstalledInfo> inst;
    inst["ahh"] = { true, "1.3.5", { "vst3", "au" }, {} };
    inst["alfred"] = { true, "1.3.2", { "vst3" }, {} };
    inst["binocular"] = { false, {}, {}, {} };
    inst["olaaf"] = { true, "0.9.1", {}, {} };
    inst["reapack"] = { false, {}, {}, {} };
    { InstalledInfo i; i.present = true; i.record.exists = true; i.record.stamp = "etag:old"; inst["spitfire-labs"] = i; }
    { InstalledInfo i; i.present = true; i.version = "r11"; i.record.exists = true; i.record.rev = 11; inst["film-keys"] = i; }
    { InstalledInfo i; i.present = true; i.version = "r4"; i.record.exists = true; i.record.rev = 4; inst["dialog-scripts"] = i; }

    for (int dark = 0; dark < 2; dark++) {
        Look::get().setMode(dark ? Look::dark : Look::light);
        const juce::String sfx = dark ? "dark" : "light";
        {
            MainComponent c(true);
            c.setTestState(s, inst, 0, {}, {}, 2000);
            shot(c, dir.getChildFile("pick_" + sfx + ".png"), 2.0f);
        }
        {
            MainComponent c(true);
            c.setTestState(s, inst, 0, {}, {}, 760);
            shot(c, dir.getChildFile("pick_scroll_" + sfx + ".png"), 2.0f);
        }
        {
            std::map<juce::String, ItemStatus> run;
            run["backup"] = { ItemStatus::done, 1.0, "Saved in Documents/ADA Backups" };
            run["alfred"] = { ItemStatus::done, 1.0, {} };
            run["binocular"] = { ItemStatus::downloading, 0.42, {} };
            run["spitfire-labs"] = { ItemStatus::waiting, 0.0, {} };
            run["film-keys"] = { ItemStatus::waiting, 0.0, {} };
            MainComponent c(true);
            c.setTestState(s, inst, 1, run, juce::String(juce::CharPointer_UTF8("2 of 4 \xc2\xb7 Binocular 1.2.0")), 2000);
            shot(c, dir.getChildFile("run_" + sfx + ".png"), 2.0f);
        }
        {
            std::map<juce::String, ItemStatus> run;
            run["alfred"] = { ItemStatus::done, 1.0, {} };
            run["binocular"] = { ItemStatus::done, 1.0, {} };
            run["spitfire-labs"] = { ItemStatus::failed, 0.0, "Download failed: the link opens a web page, not a file" };
            run["film-keys"] = { ItemStatus::done, 1.0, {} };
            MainComponent c(true);
            c.setTestState(s, inst, 2, run, {}, 2000);
            shot(c, dir.getChildFile("done_" + sfx + ".png"), 2.0f);
        }
    }
    Look::get().setMode(Look::system);
    std::printf("snapshots in %s\n", dir.getFullPathName().toRawUTF8());
    return 0;
}

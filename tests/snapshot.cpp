// Linux only, not shipped: draws Assembler's window in a few made-up states into PNG files, so the layout can be checked
// without a Mac or a PC.   ada_snapshot <folder>
#include "MainComponent.h"
#include "Look.h"
#include "AdaData.h"
#include "Vault.h"

using namespace ada;

static void shot(MainComponent& c, const juce::File& f, float scale) {
    auto img = c.createComponentSnapshot(c.getLocalBounds(), true, scale);
    f.deleteFile();
    juce::FileOutputStream out(f);
    juce::PNGImageFormat().writeImageToStream(img, out);
}

static ItemDef mk(const char* id, const char* name, const char* what, const char* group, const char* kind, const char* icon, const char* source) {
    ItemDef d;
    d.id = id; d.name = name; d.what = juce::String::fromUTF8(what); d.group = group; d.kind = kind; d.iconPath = juce::String("icons/") + icon + ".png";
    d.source = source; d.installType = "dmg";
    if (d.source == "url") { d.detect = "manual"; d.version = "1.0"; d.link = "https://example.com/" + juce::String(id) + ".dmg"; }
    if (d.source == "github") d.repo = "dmajorsound/" + juce::String(id);
    if (d.source == "files") { d.rev = 12; FileDef f; f.name = (id == "reaperconfig") ? "BD_config.ReaperConfigZip" : "x"; f.path = "files/x"; f.target = (id == "reaperconfig") ? "{REAPER}/Configurations" : "{REAPER}/KeyMaps"; f.size = 40000; d.files.push_back(f); }
    return d;
}

static void remote(Catalog::Snapshot& s, const char* id, const char* version, juce::int64 mb) {
    Remote r; r.state = 1; r.version = version; r.asset = "https://github.com/x/y/releases/download/v1/z.dmg"; r.size = mb * 1000000; s.remote[id] = r;
}

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File dir(argc > 1 ? juce::String(argv[1]) : juce::String("/tmp/assembler-shots"));
    dir.createDirectory();

    Catalog::Snapshot s;
    Catalog::parseKnown(juce::String::fromUTF8(AdaData::collector_tools_json, AdaData::collector_tools_jsonSize), s.known);
    auto& it = s.manifest.items;
    it.push_back(mk("reaper", "REAPER", "The DAW for class", "REAPER", "app", "reaper", "url"));
    it.push_back(mk("sws", "SWS Extension", "Extra actions for REAPER", "REAPER", "extension", "sws", "url"));
    it.back().installType = "dylib";   // (2026-12-21: SWS is copied as a plain file now, like ReaPack)
    // (2026-12-21, ReaPack wish: the fixed ReaPack item, no icon of its own -> the box glyph)
    it.push_back(mk("reapack", "ReaPack", "Package manager \xc2\xb7 scripts, JSFX, themes", "REAPER", "extension", "", "url"));
    it.back().iconPath.clear(); it.back().installType = "dylib";
    it.push_back(mk("reaperconfig", "REAPER config", "Course settings", "REAPER", "config", "reaperblue", "files"));
    it.push_back(mk("reaperkeys", "REAPER shortcuts", "Film Sound keys and menus", "REAPER", "config", "reaperblue", "files"));
    { FileDef fd; fd.name = "Shortcuts.ReaperKeyMap"; fd.mode = "merge"; fd.target = "{REAPER}/KeyMaps"; it[4].files.push_back(fd); }
    // (2026-12-21, Bernd's wish) sections as in the manifest: Kilohearts, dmajorsound, Soundly tools, other plug-ins
    it.push_back(mk("kilohearts", "Kilohearts", "Free plug-ins \xc2\xb7 you install them yourself", "Kilohearts", "app", "kilohearts", "url"));
    it.push_back(mk("ahh", "Ahh!", "Room simulation, 5.1, Atmos", "dmajorsound", "plugin", "ahh", "github"));
    it.push_back(mk("alfred", "Alfred", "Denoiser for dialogue", "dmajorsound", "plugin", "alfred", "github"));
    it.push_back(mk("binocular", "Binocular", "Correlation and loudness", "dmajorsound", "plugin", "binocular", "github"));
    it.push_back(mk("olaaf", "OLAAF", "AAF import for REAPER", "dmajorsound", "extension", "olaaf", "github"));
    it.push_back(mk("soundly", "Soundly", "Sound library \xc2\xb7 free account", "Soundly tools", "app", "soundly", "url"));
    it.push_back(mk("placeit", "Place it", "Soundly plug-in \xc2\xb7 free", "Soundly tools", "plugin", "soundlyplugins", "url"));
    it.push_back(mk("shapeit", "Shape it", "Soundly plug-in \xc2\xb7 free", "Soundly tools", "plugin", "soundlyplugins", "url"));
    it.push_back(mk("tdrnova", "TDR Nova", "Dynamic EQ \xc2\xb7 free \xc2\xb7 Tokyo Dawn Labs", "Other plug-ins", "plugin", "tdrnova", "url"));
    for (auto& d : it) {
        d.knownRepo = d.repo.fromFirstOccurrenceOf("/", false, false).toLowerCase();
        int sz = 0;
        if (auto* data = AdaData::getNamedResource((d.iconPath.fromLastOccurrenceOf("/", false, false).upToFirstOccurrenceOf(".", false, false) + "_png").toRawUTF8(), sz))
            s.icons[d.id] = juce::ImageFileFormat::loadFrom(data, (size_t)sz);
    }
    s.manifest.message = { true, "New from Bernd:", "2 updates are ready", "", "12" };
    remote(s, "ahh", "v1.3.5", 0); remote(s, "alfred", "v1.4.0", 96); remote(s, "binocular", "v1.2.0", 18); remote(s, "olaaf", "v0.9.1", 0);
    remote(s, "reaper", "", 25); remote(s, "sws", "2.14.0.7", 4); remote(s, "reapack", "1.2.6", 2); remote(s, "soundly", "", 120); remote(s, "placeit", "", 40); remote(s, "shapeit", "", 40);
    remote(s, "kilohearts", "", 60); remote(s, "tdrnova", "", 15);
    { Remote r; r.state = 1; r.version = "r3"; r.size = 2000000; s.remote["reaperconfig"] = r; }
    { Remote r; r.state = 1; r.version = "r12"; r.size = 1000000; s.remote["reaperkeys"] = r; }
    s.loading = false; s.fromNetwork = true;
    s.manifest.items[0].version = "7.40"; s.manifest.items[1].version = "2.14"; s.manifest.items[5].version = "2026.3";
    s.manifest.items[6].version = "1.0"; s.manifest.items[7].version = "1.0"; s.manifest.items[8].version = "2.1"; s.manifest.items[9].version = "2.2.3";
    s.manifest.items[3].rev = 3; s.manifest.items[4].rev = 12;

    std::map<juce::String, InstalledInfo> inst;
    for (auto& d : it) inst[d.id] = { false, {}, {}, {} };
    inst["ahh"] = { true, "1.3.5", { "vst3", "au" }, {} };
    inst["alfred"] = { true, "1.3.5", { "vst3" }, {} };
    inst["olaaf"] = { true, "0.9.1", {}, {} };
    inst["kilohearts"] = { true, {}, {}, {} };   // installed without Assembler, no version to compare: "Installed" (green)
    { InstalledInfo i; i.present = true; i.version = "r11"; i.record.exists = true; i.record.rev = 11; inst["reaperkeys"] = i; }

    const auto run = [&](const juce::String& name, int w, int h, MainComponent::Mode m, MainComponent::Scope sc,
                         const std::map<juce::String, ItemStatus>& rs, const std::vector<juce::String>& q, bool un, const juce::String& query,
                         const std::set<juce::String>& ticks, bool dark) {
        Look::get().setMode(dark ? Look::dark : Look::light);
        MainComponent c(true);
        c.setSize(w, h);
        c.setTestState(s, inst, m, sc, rs, q, un, query, ticks);
        shot(c, dir.getChildFile(name + (dark ? "_dark" : "_light") + ".png"), 1.0f);
    };
    using M = MainComponent;
    for (int dark = 0; dark < 2; dark++) {
        run("pick", 1160, 732, M::picking, M::selScope, {}, {}, false, {}, {}, dark);
        run("pick_min", 960, 672, M::picking, M::selScope, {}, {}, false, {}, {}, dark);
        run("pick_big", 1440, 872, M::picking, M::selScope, {}, {}, false, {}, {}, dark);
        // a few cards picked by hand (the "Untick all" link), and nothing picked at all (a made-up id unticks the rest)
        run("pick_some", 1160, 732, M::picking, M::selScope, {}, {}, false, {}, { "reaper", "alfred" }, dark);
        run("pick_none", 1160, 732, M::picking, M::selScope, {}, {}, false, {}, { "-" }, dark);
        // Bernd's message while nothing is left to update: no green bar; the shortcuts button says "Reinstall shortcuts"
        {
            Look::get().setMode(dark ? Look::dark : Look::light);
            Catalog::Snapshot u = s;
            u.manifest.message = { true, "New Reaper Shortcuts are available! please update", "", "", "6" };
            auto ui = inst;
            { InstalledInfo i; i.present = true; i.version = "r12"; i.record.exists = true; i.record.rev = 12; ui["reaperkeys"] = i; }
            { InstalledInfo i; i.present = true; i.version = "r3"; i.record.exists = true; i.record.rev = 3; ui["reaperconfig"] = i; }
            std::vector<ItemDef> keep;
            for (auto& d : u.manifest.items) if (d.isFiles()) keep.push_back(d);
            u.manifest.items = keep;
            MainComponent c(true);
            c.setSize(1160, 732);
            c.setTestState(u, ui, M::picking, M::selScope, {}, {}, false, {}, {});
            shot(c, dir.getChildFile(juce::String("uptodate") + (dark ? "_dark" : "_light") + ".png"), 1.0f);
        }
        run("search", 1160, 732, M::picking, M::selScope, {}, {}, false, "eq", {}, dark);
        // (2026-12-21, ReaPack wish: the new ReaPack card ticked, and found by the search)
        run("pick_reapack", 1160, 732, M::picking, M::selScope, {}, {}, false, {}, { "reaper", "sws", "reapack" }, dark);
        run("search_reapack", 1160, 732, M::picking, M::selScope, {}, {}, false, "scripts", {}, dark);
        // (2026-12-21) Kilohearts ticked: the side panel says the student installs the plug-ins in the Kilohearts Installer
        {
            Look::get().setMode(dark ? Look::dark : Look::light);
            auto none = inst;
            none["kilohearts"] = { false, {}, {}, {} };
            MainComponent c(true);
            c.setSize(1160, 732);
            c.setTestState(s, none, M::picking, M::selScope, {}, {}, false, {}, { "kilohearts", "tdrnova" });
            shot(c, dir.getChildFile(juce::String("pick_kilohearts") + (dark ? "_dark" : "_light") + ".png"), 1.0f);
        }
        run("remove", 1160, 732, M::picking, M::rmScope, {}, {}, false, {}, { "ahh", "alfred" }, dark);
        run("confirm", 1160, 732, M::confirm, M::rmScope, {}, {}, true, {}, { "ahh", "alfred" }, dark);
        // (2026-12-22: REAPER, shortcuts and a plug-in picked for removing: the backup tick shows)
        {
            Look::get().setMode(dark ? Look::dark : Look::light);
            auto all = inst;
            all["reaper"] = { true, "7.40", {}, {} };
            MainComponent c(true);
            c.setSize(1160, 732);
            c.setTestState(s, all, M::picking, M::rmScope, {}, {}, false, {}, { "reaper", "reaperkeys", "ahh" });
            shot(c, dir.getChildFile(juce::String("remove_backup") + (dark ? "_dark" : "_light") + ".png"), 1.0f);
        }
        std::map<juce::String, ItemStatus> rs;
        rs["reaper"] = { ItemStatus::done, 1.0, {} };
        rs["soundly"] = { ItemStatus::installing, 1.0, {} };
        rs["kilohearts"] = { ItemStatus::waiting, 0.0, {} };
        rs["tdrnova"] = { ItemStatus::waiting, 0.0, {} };
        run("running", 1160, 732, M::running, M::selScope, rs, { "reaper", "soundly", "kilohearts", "tdrnova" }, false, {}, {}, dark);
        std::map<juce::String, ItemStatus> ds;
        for (auto id : { "reaper", "soundly", "kilohearts", "tdrnova", "reaperkeys", "reaperconfig" }) ds[id] = { ItemStatus::done, 1.0, {} };
        run("after", 1160, 732, M::after, M::selScope, ds, { "reaper", "soundly", "kilohearts", "tdrnova", "reaperkeys", "reaperconfig" }, false, {}, {}, dark);
        run("after_tall", 1160, 1072, M::after, M::selScope, ds, { "reaper", "soundly", "kilohearts", "tdrnova", "reaperkeys", "reaperconfig" }, false, {}, {}, dark);
        // the "Almost done" note over the window: after updating two plug-ins, and after a full first install
        for (int k = 0; k < 2; k++) {
            Look::get().setMode(dark ? Look::dark : Look::light);
            MainComponent c(true);
            c.setSize(1160, 732);
            std::map<juce::String, ItemStatus> ns;
            std::vector<juce::String> q = k == 0 ? std::vector<juce::String> { "ahh", "alfred" } : std::vector<juce::String> { "reaper", "soundly", "kilohearts", "tdrnova", "reaperkeys", "reaperconfig" };
            for (auto& id : q) ns[id] = { ItemStatus::done, 1.0, {} };
            c.setTestState(s, inst, M::after, M::selScope, ns, q, false, {}, {});
            c.setTestNote();
            shot(c, dir.getChildFile(juce::String(k == 0 ? "note_plugins" : "note_full") + (dark ? "_dark" : "_light") + ".png"), 1.0f);
        }
        // (2026-12-21) a run with only updates on a computer that has the Kilohearts Installer: Assembler opened it,
        // the note and the side panel show its steps first
        for (int k = 0; k < 2; k++) {
            Look::get().setMode(dark ? Look::dark : Look::light);
            MainComponent c(true);
            c.setSize(1160, 732);
            std::map<juce::String, ItemStatus> ns;
            std::vector<juce::String> q { "ahh", "alfred" };
            for (auto& id : q) ns[id] = { ItemStatus::done, 1.0, {} };
            c.setTestState(s, inst, M::after, M::selScope, ns, q, false, {}, {});
            c.setTestKilohearts(true);
            if (k == 1) c.setTestNote();
            shot(c, dir.getChildFile(juce::String(k == 0 ? "kilohearts_side" : "kilohearts_note") + (dark ? "_dark" : "_light") + ".png"), 1.0f);
        }
        // (2026-12-21, Bernd: students synchronize ReaPack themselves) a run with SWS, ReaPack and the config package
        for (int k = 0; k < 2; k++) {
            Look::get().setMode(dark ? Look::dark : Look::light);
            MainComponent c(true);
            c.setSize(1160, 732);
            std::map<juce::String, ItemStatus> ns;
            std::vector<juce::String> q { "sws", "reapack", "reaperconfig" };
            for (auto& id : q) ns[id] = { ItemStatus::done, 1.0, {} };
            c.setTestState(s, inst, M::after, M::selScope, ns, q, false, {}, {});
            if (k == 1) c.setTestNote();
            shot(c, dir.getChildFile(juce::String(k == 0 ? "reapack_side" : "reapack_note") + (dark ? "_dark" : "_light") + ".png"), 1.0f);
        }
        // after removing: the side panel alone, and with the note over it (REAPER shortcuts and two plug-ins removed)
        for (int k = 0; k < 2; k++) {
            Look::get().setMode(dark ? Look::dark : Look::light);
            MainComponent c(true);
            c.setSize(1160, 732);
            std::map<juce::String, ItemStatus> ns;
            std::vector<juce::String> q { "reaperkeys", "ahh", "alfred" };
            for (auto& id : q) ns[id] = { ItemStatus::done, 1.0, {} };
            c.setTestState(s, inst, M::after, M::rmScope, ns, q, true, {}, {});
            if (k == 1) c.setTestNote();
            shot(c, dir.getChildFile(juce::String(k == 0 ? "removed_side" : "removed_note") + (dark ? "_dark" : "_light") + ".png"), 1.0f);
        }
        std::map<juce::String, ItemStatus> fs = ds;
        fs["tdrnova"] = { ItemStatus::failed, 0.0, "The setup stopped with an error (5)" };
        run("failed", 1160, 732, M::finished, M::selScope, fs, { "reaper", "soundly", "kilohearts", "tdrnova", "reaperkeys", "reaperconfig" }, false, {}, {}, dark);
        // a problem the student fixes alone: a calm log box, no red, no blinking
        std::map<juce::String, ItemStatus> ms = ds;
        ms["tdrnova"] = { ItemStatus::failed, 0.0, "Download failed: no internet connection" };
        run("failed_minor", 1160, 732, M::finished, M::selScope, ms, { "reaper", "soundly", "kilohearts", "tdrnova", "reaperkeys", "reaperconfig" }, false, {}, {}, dark);
        // the log box: blink off, and after the log was saved
        for (int k = 0; k < 2; k++) {
            Look::get().setMode(dark ? Look::dark : Look::light);
            MainComponent c(true);
            c.setSize(1160, 732);
            c.setTestState(s, inst, M::finished, M::selScope, fs, { "reaper", "soundly", "kilohearts", "tdrnova", "reaperkeys", "reaperconfig" }, false, {}, {});
            const juce::File saved = dir.getChildFile("Assembler-log-2026-12-14-0930.txt");
            if (k == 1) saved.replaceWithText("x");
            c.setTestLog(false, k == 1, k == 1 ? saved : juce::File());
            shot(c, dir.getChildFile(juce::String(k == 0 ? "failed_blinkoff" : "failed_saved") + (dark ? "_dark" : "_light") + ".png"), 1.0f);
            saved.deleteFile();
        }
        // the REAPER license and Soundly help (2026-12-21, request): the button in the list while REAPER has no license,
        // the license card (password, wrong password, saved, paste a key, next year's license), the Soundly card
        // (password, the code for students / teachers, no vault)
        {
            Look::get().setMode(dark ? Look::dark : Look::light);
            auto li = inst;
            li["reaper"] = { true, "7.40", {}, {} };
            li["soundly"] = { true, {}, {}, {} };
            Catalog::Snapshot locked = s;
            { VaultGroup g; g.role = "student"; locked.manifest.vault.groups.push_back(g); locked.manifest.vault.label = "2026/27"; locked.manifest.vault.iter = 150000; }
            // state: 0 password, 1 saved, 2 ready, 3 paste, 4 code, 5 moodle (HelpLayer::State); role "" = nothing unlocked
            const auto one = [&](const juce::String& name, const Catalog::Snapshot& sn, int kind, const juce::String& text, int st,
                                 const juce::String& err, const juce::String& role, const juce::String& code, bool renew, bool licensed) {
                MainComponent c(true);
                c.setSize(1160, 732);
                c.setTestState(sn, li, M::picking, M::selScope, {}, {}, false, {}, {});
                c.setTestLicensed(licensed);
                if (role.isNotEmpty()) { VaultValues v; v.role = role; v.reaper = "KEY"; v.soundly = code; c.setTestUnlocked(v, renew); }
                if (kind > 0) c.setTestHelp(kind, text, st, err);
                shot(c, dir.getChildFile(name + (dark ? "_dark" : "_light") + ".png"), 1.0f);
            };
            one("license_button", locked, 0, {}, -1, {}, {}, {}, false, false);
            one("license_password", locked, 1, {}, 0, {}, {}, {}, false, false);
            one("license_wrong", locked, 1, "secret", 0, "This password doesn't fit. Please check it on Moodle (capital letters count).", {}, {}, false, false);
            one("license_saved", locked, 1, {}, 1, {}, {}, {}, false, false);
            one("license_paste", locked, 1, {}, 3, {}, {}, {}, false, false);
            one("license_renew_button", locked, 0, {}, -1, {}, "student", "STUDENT26", true, true);
            one("license_renew", locked, 1, {}, 2, {}, "student", "STUDENT26", true, true);
            one("soundly_password", locked, 2, {}, 0, {}, {}, {}, false, false);
            one("soundly_student", locked, 2, {}, 4, {}, "student", "STUDENT26", false, false);
            one("soundly_teacher", locked, 2, {}, 4, {}, "teacher", "TEACH-2026-XY", false, false);
            one("soundly_moodle", s, 2, {}, 5, {}, {}, {}, false, false);
            // after a first install: REAPER and Soundly with their buttons in the side panel
            MainComponent c(true);
            c.setSize(1160, 732);
            std::map<juce::String, ItemStatus> ns;
            std::vector<juce::String> q { "reaper", "soundly" };
            for (auto& id : q) ns[id] = { ItemStatus::done, 1.0, {} };
            c.setTestState(s, li, M::after, M::selScope, ns, q, false, {}, {});
            c.setTestLicensed(false);
            shot(c, dir.getChildFile(juce::String("license_after") + (dark ? "_dark" : "_light") + ".png"), 1.0f);
        }
    }
    Look::get().setMode(Look::system);
    std::printf("snapshots in %s\n", dir.getFullPathName().toRawUTF8());
    return 0;
}

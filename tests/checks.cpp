// Linux checks (not shipped), run by the GitHub build:
//   1. the built-in manifest and a manifest like the admin page writes are read correctly
//   2. merging shortcuts keeps the student's own, replaces Assembler's old ones and takes out what Bernd removed
//   3. Bernd's file targets stay inside the home folder
//   4. the macOS install script for every kind of download is written into a folder (the build checks it with sh -n and
//      runs it with stand-ins for hdiutil and installer)
//   ada_checks <folder>
#include "MacChip.h"
#include "Manifest.h"
#include "Reaper.h"
#include "Installed.h"
#include "MacScript.h"
#include "Runner.h"
#include "WinSetup.h"
#include "Util.h"
#include "AdaData.h"
#include "Vault.h"
#include <atomic>
#include <cstdio>
#include <memory>

static int failures = 0;
static void expect(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) failures++;
}

static const char* kAdminManifest = R"json({
  "schema": 1, "revision": 12, "updated": "2026-12-03T10:00:00Z",
  "message": { "show": true, "title": "New from Bernd: 2 updates are ready", "body": "New shortcuts.", "notes": "", "id": 12 },
  "items": [
    { "id": "ahh", "name": "Ahh!", "what": "Room simulation", "group": "Plug-ins", "kind": "plugin", "icon": "icons/ahh.png",
      "manual": "", "visible": true, "preselect": true, "platforms": { "mac": true, "win": true },
      "formats": { "vst3": true, "au": true, "clap": true }, "source": { "type": "github", "repo": "dmajorsound/Ahhh", "channel": "latest" },
      "install": { "macType": "dmg", "winType": "exe", "winArgs": "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART", "admin": true, "detectMac": "", "detectWin": "" },
      "files": [], "rev": 0 },
    { "id": "spitfire-labs", "name": "Spitfire LABS", "what": "Free sample instruments", "group": "Apps and extensions", "kind": "app",
      "icon": null, "manual": "", "visible": true, "preselect": true, "platforms": { "mac": true, "win": true }, "formats": {},
      "source": { "type": "url", "detect": "auto", "version": "", "mac": "https://example.com/labs.dmg", "win": "https://example.com/labs.exe" },
      "install": { "macType": "dmg", "winType": "exe", "winArgs": "/S ;rm x \"/D=C:\\\\Program Files\"", "admin": true, "detectMac": "Spitfire Audio", "detectWin": "Spitfire Audio" },
      "files": [], "rev": 0 },
    { "id": "bad id", "name": "x", "source": { "type": "url", "mac": "https://example.com/a.pkg" }, "install": { "macType": "pkg" } },
    { "id": "web-page", "name": "A page", "group": "Apps and extensions", "kind": "app",
      "source": { "type": "url", "detect": "manual", "version": "1.2.5", "mac": "javascript:alert(1)", "win": "" },
      "install": { "macType": "pkg", "winType": "exe" } },
    { "id": "film-keys", "name": "Film Sound shortcuts", "what": "Shortcuts, menus", "group": "REAPER setup", "kind": "config",
      "visible": true, "preselect": true, "platforms": { "mac": true, "win": true }, "source": { "type": "files" },
      "files": [ { "name": "FilmSound.ReaperKeyMap", "path": "files/keys/FilmSound.ReaperKeyMap", "size": 41200,
                   "sha256": "7c249183dc9f7c249183dc9f7c249183dc9f7c249183dc9f7c249183dc9f7c24", "preset": "keymaps",
                   "mac": "{REAPER}/KeyMaps", "win": "{REAPER}\\KeyMaps", "mode": "merge" },
                 { "name": "evil", "path": "../../etc/passwd", "mac": "{REAPER}", "win": "{REAPER}", "mode": "replace" },
                 { "name": "Templates.zip", "url": "https://dmajorsound.com/ada/Templates.zip", "mac": "{REAPER}/ProjectTemplates", "win": "{REAPER}\\ProjectTemplates", "mode": "unzip" },
                 { "name": "x.lua", "url": "http://dmajorsound.com/x.lua", "mac": "{REAPER}", "win": "{REAPER}", "mode": "replace" } ],
      "rev": 12 }
  ]
})json";

int main(int argc, char** argv) {
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File dir(argc > 1 ? juce::String(argv[1]) : juce::String("/tmp/ada-checks"));
    dir.deleteRecursively(); dir.createDirectory();

    // 1. manifests
    ada::Manifest builtIn;
    expect(ada::Catalog::parse(juce::String::fromUTF8(AdaData::manifest_builtin_json, AdaData::manifest_builtin_jsonSize), builtIn)
           && builtIn.items.size() == 12, "built-in manifest: 12 items (ReaPack since 2026-12-21)");
    std::map<juce::String, ada::KnownTool> known;
    {   // Collector's versions.json: the repository comes from the release page
        std::map<juce::String, ada::Catalog::Newest> nv;
        ada::Catalog::parseVersions(R"json({"schema":1,"tools":{
          "ahh":{"tag":"v1.5.4","page":"https://github.com/dmajorsound/Ahhh/releases/tag/v1.5.4",
                 "files":[{"url":"https://github.com/dmajorsound/Ahhh/releases/download/v1.5.4/Ahh_1.5.4_installer_mac.dmg","size":123}]},
          "bad":{"tag":"v1;rm","page":"https://github.com/x/y/releases/tag/v1"}}})json", nv);
        expect(nv.size() == 1 && nv.count("dmajorsound/ahhh"), "versions.json: one valid tool, keyed by repository");
        expect(nv["dmajorsound/ahhh"].version == "v1.5.4" && nv["dmajorsound/ahhh"].assets.size() == 1, "versions.json: newest tag and files");
    }
    ada::Catalog::parseKnown(juce::String::fromUTF8(AdaData::collector_tools_json, AdaData::collector_tools_jsonSize), known);
    expect(known.count("ahhh") && known["ahhh"].pkg == "Install Ahh.pkg" && known["ahhh"].formats.size() == 3, "Collector's tools.json: Ahh!");

    ada::Manifest m;
    expect(ada::Catalog::parse(kAdminManifest, m), "admin manifest parses");
    expect(m.revision == 12 && m.message.show && m.message.id == "12", "message and revision");
    expect(m.items.size() == 4, "the item with a bad id is left out");
    const ada::ItemDef* labs = nullptr; const ada::ItemDef* keys = nullptr; const ada::ItemDef* page = nullptr;
    for (auto& it : m.items) { if (it.id == "spitfire-labs") labs = &it; if (it.id == "film-keys") keys = &it; if (it.id == "web-page") page = &it; }
    expect(labs && labs->source == "url" && labs->detect == "auto" && labs->link == "https://example.com/labs.dmg", "a pasted link (macOS)");
    expect(labs && labs->winArgs == "/S", "Windows switches: only /options survive");
    expect(labs && labs->detectId == "Spitfire Audio", "detect hint");
    expect(page && !page->here, "a link that isn't https is not offered");
    expect(keys && keys->files.size() == 2 && keys->rev == 12 && keys->files[0].mode == "merge", "Bernd's files: the bad path and the http link are left out");
    expect(keys && keys->files[1].url == "https://dmajorsound.com/ada/Templates.zip" && keys->files[1].mode == "unzip" && keys->files[1].path.isEmpty(), "a file on Bernd's server, unpacked");

    // 2. merging shortcuts
    const juce::String student = "KEY 1 65 40001 0\nKEY 1 66 40002 0\nSCR 4 0 RS1 \"Custom: old\" old.lua\n";
    const juce::String bernd = "KEY 1 65 40100 0\nKEY 1 67 40101 0\nSCR 4 0 RS1 \"Custom: new\" new.lua\n";
    juce::StringArray written;
    juce::String out = ada::mergeKeymap(student, bernd, true, {}, written);
    expect(out.contains("KEY 1 65 40001 0") && !out.contains("KEY 1 65 40100 0"), "keep own: the student's key A stays");
    expect(out.contains("KEY 1 67 40101 0") && out.contains("KEY 1 66 40002 0"), "new keys are added, other keys stay");
    expect(out.contains("new.lua") && !out.contains("old.lua"), "scripts with the same id are replaced");
    out = ada::mergeKeymap(student, bernd, false, {}, written);
    expect(out.contains("KEY 1 65 40100 0") && !out.contains("KEY 1 65 40001 0"), "without keep own: Bernd's key A wins");
    // the next update: Bernd changed key C and dropped the script; Assembler's old lines are not "the student's own"
    juce::StringArray written2;
    const juce::String bernd2 = "KEY 1 67 40999 0\n";
    const juce::String out2 = ada::mergeKeymap(out, bernd2, true, written, written2);
    expect(out2.contains("KEY 1 67 40999 0") && !out2.contains("KEY 1 67 40101 0"), "Assembler's old key is updated, even with keep own");
    expect(!out2.contains("new.lua") && !out2.contains("KEY 1 65 40100 0"), "what Bernd removed is taken out");
    expect(out2.contains("KEY 1 66 40002 0"), "the student's other keys stay");

    // 3. targets
    expect(ada::resolveTarget("{REAPER}/KeyMaps") == ada::reaperFolder().getChildFile("KeyMaps"), "{REAPER}/KeyMaps");
    expect(ada::resolveTarget("{REAPER}\\Scripts\\Assembler") == ada::reaperFolder().getChildFile("Scripts/Assembler"), "{REAPER}\\Scripts\\Assembler");
    expect(ada::resolveTarget("/etc") == juce::File(), "outside the home folder: not allowed");
    expect(ada::resolveTarget("{REAPER}/../../x") == juce::File(), "..: not allowed");

    // 4. the macOS install script: a known tool, a pkg link, a dmg link, a zip link
    std::vector<ada::PlanItem> items;
    {
        ada::PlanItem p; p.item = m.items[0]; p.known = known["ahhh"]; p.isKnown = true;
        for (auto& [f, c] : p.known.formats) { p.choices.add(c); if (f != "clap") p.on.add(c); }
        items.push_back(p);
    }
    for (auto* type : { "pkg", "dmg", "zip" }) {
        ada::PlanItem p; p.item = *labs; p.item.id = juce::String("link-") + type; p.item.installType = type;
        items.push_back(p);
    }
    std::vector<ada::PlanItem*> ptrs;
    for (auto& it : items) ptrs.push_back(&it);
    const auto sh = ada::macInstallScript(ptrs, dir, dir.getChildFile("status.txt"), dir.getChildFile("log.txt"));
    dir.getChildFile("install.sh").replaceWithText(sh, false, false, "\n");
    expect(sh.contains("'Install Ahh.pkg'") && sh.contains("-applyChoiceChangesXML"), "script: Ahh! with its choices");
    expect(sh.contains("link-zip.zip") && sh.contains("install_from"), "script: zip and dmg links");
    expect(ada::downloadName(items[1]) == "link-pkg.pkg", "download name");

    // 4b. Alfred 0.55: its installer is driven without restore/sidon; the old Enhance model files go after an update
    {
        const auto& al = known["alfred-denoiser"];
        expect(known.count("alfred-denoiser") && al.always.size() == 1 && al.always[0] == "neural", "Collector's tools.json: Alfred, neural always on");
        const auto alfredScript = [&](const juce::String& version) {
            ada::PlanItem p; p.item = m.items[0]; p.item.id = "alfred"; p.known = al; p.isKnown = true; p.remote.version = version;
            for (auto& [f, c] : p.known.formats) { p.choices.add(c); p.on.add(c); }
            for (auto& c : p.known.always) { p.choices.add(c); p.on.add(c); }
            std::vector<ada::PlanItem*> one { &p };
            return ada::macInstallScript(one, dir, dir.getChildFile("status.txt"), dir.getChildFile("log.txt"));
        };
        const auto plist = [&] { return dir.getChildFile("alfred-choices.plist").loadFileAsString(); };
        const auto s55 = alfredScript("v0.55-beta");
        dir.getChildFile("install-alfred.sh").replaceWithText(s55, false, false, "\n");
        expect(s55.contains("'Install Alfred.pkg'") && !plist().contains("restore") && !plist().contains("sidon") && plist().contains("neural"),
               "Alfred: the choices name neither restore nor sidon");
        expect(s55.contains("/bin/rm -f \"$D/sidon-vocoder.onnx\"") && s55.contains("pkgutil --forget com.dmajorsound.alfred.restore"),
               "Alfred 0.55: the old Enhance models are deleted");
        expect(s55.contains("if [ -e \"$D/sidon-vocoder.onnx\" ]") && s55.contains("--pkg-info com.dmajorsound.alfred.sidon"),
               "Alfred 0.55: only what Alfred's installer left is deleted");
        expect(!alfredScript("v0.54-beta").contains("sidon"), "Alfred 0.54: nothing is deleted");
        expect(!alfredScript("").contains("sidon"), "Alfred, version unknown: nothing is deleted");
        expect(alfredScript("v0.56").contains("restore.fp16.onnx"), "Alfred 0.56: deleted too");
    }

    // 5. a REAPER configuration package: shortcuts merged, not replaced; reaper.ini cleaned; computer files left out
    {
        const juce::File rf = dir.getChildFile("REAPER"), backup = dir.getChildFile("backup"), work = dir.getChildFile("work");
        rf.createDirectory(); work.createDirectory();
        rf.getChildFile("reaper-kb.ini").replaceWithText(student, false, false, "\n");
        rf.getChildFile("reaper.ini").replaceWithText("[REAPER]\nmine=1\n", false, false, "\n");
        juce::MemoryOutputStream ini, kbText, plugins, script;
        ini << "[REAPER]\nautosave=1\ndevnew=Bernds Interface\nlastproject=/Users/bernd/x.rpp\n";
        kbText << bernd;
        plugins << "[vstcache]\nbernd=1\n";
        script << "-- lua\n";
        juce::ZipFile::Builder b;
        b.addEntry(std::make_unique<juce::MemoryInputStream>(ini.getMemoryBlock(), true), 9, "reaper.ini", juce::Time());
        b.addEntry(std::make_unique<juce::MemoryInputStream>(kbText.getMemoryBlock(), true), 9, "reaper-kb.ini", juce::Time());
        b.addEntry(std::make_unique<juce::MemoryInputStream>(plugins.getMemoryBlock(), true), 9, "reaper-vstplugins64.ini", juce::Time());
        b.addEntry(std::make_unique<juce::MemoryInputStream>(script.getMemoryBlock(), true), 9, "Scripts/x.lua", juce::Time());
        const juce::File zip = dir.getChildFile("test.ReaperConfigZip");
        { juce::FileOutputStream os(zip); os.setPosition(0); os.truncate(); b.writeToStream(os, nullptr); }

        auto cr = ada::applyConfigZip(zip, rf, backup, work, true, {});
        const juce::String kb = rf.getChildFile("reaper-kb.ini").loadFileAsString();
        expect(cr.problem.isEmpty() && cr.taken == 3, "config: three files taken, the plug-in list left out");
        expect(!rf.getChildFile("reaper-vstplugins64.ini").exists() && rf.getChildFile("Scripts/x.lua").existsAsFile(), "config: scripts in, plug-in list out");
        expect(cr.kbMerged && kb.contains("KEY 1 65 40001 0") && !kb.contains("KEY 1 65 40100 0"), "config + keep own: the student's key A stays");
        expect(kb.contains("KEY 1 66 40002 0") && kb.contains("KEY 1 67 40101 0"), "config: the student's other keys stay, Bernd's new key is in");
        const juce::String iniNow = rf.getChildFile("reaper.ini").loadFileAsString();
        expect(iniNow.contains("autosave=1") && !iniNow.contains("devnew") && !iniNow.contains("lastproject"), "config: reaper.ini without Bernd's audio device and projects");
        expect(backup.getChildFile("reaper-kb.ini").loadFileAsString() == student, "config: the student's old shortcuts are in the backup");

        cr = ada::applyConfigZip(zip, rf, juce::File(), work, false, cr.kbWritten);
        expect(rf.getChildFile("reaper-kb.ini").loadFileAsString().contains("KEY 1 65 40100 0"), "config without keep own: Bernd's key A wins");

        // the row knows the package is in (Assembler's record), also with a record from an older Assembler
        ada::ItemDef cfg; cfg.id = "zz-check-config"; cfg.source = "files";
        ada::FileDef fd; fd.name = "Bernd.ReaperConfigZip"; cfg.files.push_back(fd);
        ada::removeRecord(cfg.id);
        expect(!ada::detectInstalled(cfg, nullptr).present, "config: not installed before");
        ada::Record old; old.rev = 3;
        ada::writeRecord(cfg.id, old);
        expect(ada::detectInstalled(cfg, nullptr).present, "config: installed after (a record without files)");
        ada::removeRecord(cfg.id);
    }

    // 6. dates: the server's Last-Modified, and when a file was put on this computer
    {
        const juce::Time t = ada::httpDate("Mon, 05 May 2025 13:52:29 GMT");
        expect(t == juce::Time(2025, 4, 5, 13, 52, 29, 0, false), "Last-Modified is read (GMT)");
        expect(ada::httpDate("") == juce::Time() && ada::httpDate("yesterday") == juce::Time(), "a date that can't be read: unknown");
        const juce::File f = dir.getChildFile("installed.vst3");
        f.replaceWithText("x");
        const juce::Time now = juce::Time::getCurrentTime();
        expect(ada::installTime(f) >= now - juce::RelativeTime::minutes(1) && ada::installTime(f) <= now + juce::RelativeTime::minutes(1), "install time of a file just put there");
        expect(ada::installTime(dir.getChildFile("missing")) == juce::Time(), "install time of a missing file: unknown");
    }

    // the REAPER license from Assembler (2026-12-21, request), in a made-up home folder
    {
        const juce::File home = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("ada-license-check");
        home.deleteRecursively();
        home.createDirectory();
        const juce::String realHome = juce::SystemStats::getEnvironmentVariable("HOME", {});
        setenv("HOME", home.getFullPathName().toRawUTF8(), 1);
        expect(!ada::reaperLicensed(), "license: none at first");
        expect(ada::writeReaperLicense("  ").isNotEmpty() && !ada::reaperLicensed(), "license: an empty paste is refused");
        expect(ada::writeReaperLicense("ABC-123").isNotEmpty() && !ada::reaperLicensed(), "license: a few letters are refused");
        const juce::String key = "--- REAPER LICENSE ---\r\nname: Test Student\r\nKEY1234567890ABCDEFGHIJ\r\n";
        expect(ada::writeReaperLicense("\n" + key + "\n\n").isEmpty() && ada::reaperLicensed(), "license: a key is saved");
        expect(ada::reaperLicenseFile().loadFileAsString() == "--- REAPER LICENSE ---\nname: Test Student\nKEY1234567890ABCDEFGHIJ\n",
               "license: saved without the spaces around it, with plain line breaks");
        expect(ada::writeReaperLicense("a second key, long enough to be one 123456").isEmpty()
               && ada::reaperFolder().getChildFile("reaper-license.rk.old").loadFileAsString().contains("Test Student"),
               "license: the license that was there is kept as .old");
        setenv("HOME", realHome.toRawUTF8(), 1);
        home.deleteRecursively();
    }

    // the locked licenses (2026-12-21, request): a vault the admin page's code made (node, admin/index.html's makeVault)
    {
        // HMAC-SHA256 test case 2 of RFC 4231
        const juce::MemoryBlock h = ada::hmacSha256(juce::MemoryBlock("Jefe", 4), juce::MemoryBlock("what do ya want for nothing?", 28));
        expect(juce::String::toHexString(h.getData(), (int)h.getSize(), 0) == "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843", "vault: HMAC-SHA256");
        const juce::MemoryBlock pk = ada::pbkdf2Sha256("pw", juce::MemoryBlock("salt", 4), 2, 64);
        expect(juce::String::toHexString(pk.getData(), (int)pk.getSize(), 0).startsWith("061df616343cb988307172e2c3074be6"), "vault: PBKDF2-HMAC-SHA256");
        const juce::String json = juce::String::fromUTF8("{\"v\":1,\"label\":\"2026/27\",\"iter\":60000,\"groups\":[{\"role\":\"student\",\"salt\":\"SZ6gRVYs2TBdK7NCb+BUFA==\",\"nonce\":\"qHloNejVssB+gz3El60frg==\",\"data\":\"mYfi5psc+42hnaHWYyUdX8TtIxmflZmGw3ehj3fSCzJ7JZ0zwvkzEH85Nm4KDx/dTSWnQ1KdGM/qC6YbQ8C+YEsnUKOv+4nBcLTwF2VuI1fm4sBme52w1fGGa4aXxoGettS2mLthOYO4KA==\",\"tag\":\"DIWdYczaufBztHrTizv5QiRlCXnsOL00Wz8VXgGNN6U=\"},{\"role\":\"teacher\",\"salt\":\"uAaxqcQDBykbHs0nLZbHDg==\",\"nonce\":\"fKadMQsBikOS8zpQnORp+w==\",\"data\":\"hYtpnbCi5T2jdrE1n+VOGj8K+FhsmHatBgrvlnbLSHd5MwkMvyjeZaSxslCLyIDHYDCbdfHvhbG648vKtya7xHsQcU48mS55vtwpR7tJUDBPYs7ySMduOW9/lSv8/41EQeFYzAisxJk=\",\"tag\":\"Dfnam+Jwl1VlyffIIBm70lN0rlwGr+zKbTS9mYVX4ug=\"}]}");
        const ada::Vault v = ada::parseVault(juce::JSON::parse(json));
        expect(v.groups.size() == 2 && v.label == "2026/27", "vault: two groups and the school year");
        ada::VaultValues out;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const bool st = ada::openVault(v, juce::String::fromUTF8("F\xc3\xbcnf gr\xc3\xbcne F\xc3\xbc" "chse h\xc3\xb6ren Musik"), out);
        std::printf("      (opening took %.0f ms)\n", juce::Time::getMillisecondCounterHiRes() - t0);
        expect(st && out.role == "student" && out.soundly == "STUDENT26" && out.reaper.contains("HTL Spengergasse\nKEY1234567890"), "vault: the students' password opens their values");
        ada::VaultValues tv;
        expect(ada::openVault(v, "teacher pass phrase 2026", tv) && tv.role == "teacher" && tv.soundly == "TEACH26" && tv.reaper == out.reaper, "vault: the teachers' password opens theirs");
        ada::VaultValues no;
        expect(!ada::openVault(v, "wrong", no) && no.reaper.isEmpty(), "vault: a wrong password opens nothing");
        juce::var bad = juce::JSON::parse(json);
        bad["groups"][0].getDynamicObject()->setProperty("data", "AAAA" + bad["groups"][0]["data"].toString().substring(4));
        expect(!ada::openVault(ada::parseVault(bad), juce::String::fromUTF8("F\xc3\xbcnf gr\xc3\xbcne F\xc3\xbc" "chse h\xc3\xb6ren Musik"), no), "vault: a changed byte opens nothing");
        // a vault the admin page itself locked in a browser: ADA_VAULT_FILE=<json> ADA_VAULT_PW=<password> ada_checks
        const juce::String vf = juce::SystemStats::getEnvironmentVariable("ADA_VAULT_FILE", {});
        if (vf.isNotEmpty()) {
            ada::VaultValues pv;
            const bool ok = ada::openVault(ada::parseVault(juce::JSON::parse(juce::File(vf).loadFileAsString())),
                                           juce::SystemStats::getEnvironmentVariable("ADA_VAULT_PW", {}), pv);
            std::printf("      (page vault: %s, %s, %s)\n", pv.role.toRawUTF8(), pv.soundly.toRawUTF8(), pv.reaper.replace("\n", " | ").toRawUTF8());
            expect(ok, "vault: the admin page's own vault opens");
        }
    }

    // 7. ReaPack's package list (index.xml): newest stable version and the right file for each computer
    // (2026-12-21, ReaPack wish; the sample is shaped like reapack.com/index.xml and the ReaTeam Extensions list)
    {
        const char* xml = R"xml(<?xml version="1.0" encoding="utf-8"?>
<index version="1" name="ReaPack">
  <category name="Extensions">
    <reapack name="ReaPack.ext" type="extension">
      <version name="1.2.5" time="2025-01-01T00:00:00Z">
        <source platform="darwin-arm64" file="reaper_reapack-arm64.dylib">https://github.com/cfillion/reapack/releases/download/v1.2.5/reaper_reapack-arm64.dylib</source>
      </version>
      <version name="1.2.6" time="2025-09-08T13:12:30Z">
        <source platform="darwin64" file="reaper_reapack-x86_64.dylib">https://github.com/cfillion/reapack/releases/download/v1.2.6/reaper_reapack-x86_64.dylib</source>
        <source platform="darwin-arm64" file="reaper_reapack-arm64.dylib">https://github.com/cfillion/reapack/releases/download/v1.2.6/reaper_reapack-arm64.dylib</source>
        <source platform="win64" file="reaper_reapack-x64.dll">https://github.com/cfillion/reapack/releases/download/v1.2.6/reaper_reapack-x64.dll</source>
        <source platform="win64" type="script" file="../API/x.py">https://example.com/x.py</source>
      </version>
      <version name="1.3rc1" time="2026-01-01T00:00:00Z">
        <source platform="win64" file="reaper_reapack-x64.dll">https://example.com/beta.dll</source>
      </version>
    </reapack>
  </category>
</index>)xml";
        juce::String v, l, t;
        expect(ada::Catalog::readReaPackIndex(xml, "ReaPack.ext", "win64", v, l, t) && v == "1.2.6"
               && l.endsWith("/v1.2.6/reaper_reapack-x64.dll") && t == "2025-09-08T13:12:30Z", "ReaPack: Windows gets 1.2.6 x64, not the rc");
        expect(ada::Catalog::readReaPackIndex(xml, "ReaPack.ext", "darwin-arm64", v, l, t) && v == "1.2.6" && l.endsWith("arm64.dylib"),
               "ReaPack: Apple chip gets the arm64 file");
        expect(ada::Catalog::readReaPackIndex(xml, "ReaPack.ext", "darwin64", v, l, t) && l.endsWith("x86_64.dylib"), "ReaPack: Intel Mac gets x86_64");
        expect(!ada::Catalog::readReaPackIndex(xml, "Other.ext", "win64", v, l, t), "ReaPack: a package that isn't in the list");
        // (2026-12-21, Bernd's decision: the admin can hold it at one version)
        expect(ada::Catalog::readReaPackIndex(xml, "ReaPack.ext", "darwin-arm64", v, l, t, "1.2.5") && v == "1.2.5" && l.contains("/v1.2.5/"),
               "ReaPack: held at 1.2.5 gets exactly 1.2.5");
        expect(!ada::Catalog::readReaPackIndex(xml, "ReaPack.ext", "win64", v, l, t, "1.2.5"), "ReaPack: a held version without a file for this computer");
        expect(!ada::Catalog::readReaPackIndex(xml, "ReaPack.ext", "win64", v, l, t, "1.3rc1"), "ReaPack: a beta can't be held either");
        expect(!ada::Catalog::readReaPackIndex("<html>not a list</html>", "ReaPack.ext", "win64", v, l, t), "ReaPack: a web page instead of the list");
        // which REAPER is on a Mac: the file to pick depends on it (Intel-only REAPER on an Apple chip -> the Intel file)
        const uint8_t armThin[] = { 0xcf, 0xfa, 0xed, 0xfe, 0x0c, 0x00, 0x00, 0x01 };
        const uint8_t intelThin[] = { 0xcf, 0xfa, 0xed, 0xfe, 0x07, 0x00, 0x00, 0x01 };
        const uint8_t universal[] = { 0xca, 0xfe, 0xba, 0xbe, 0, 0, 0, 2,  1, 0, 0, 7, 0, 0, 0, 3, 0, 0, 0x40, 0, 0, 0, 0, 0, 0, 0, 0, 14,
                                      1, 0, 0, 12, 0, 0, 0, 0, 0, 0, 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 14 };
        const uint8_t intelFat[] = { 0xca, 0xfe, 0xba, 0xbe, 0, 0, 0, 1,  1, 0, 0, 7, 0, 0, 0, 3, 0, 0, 0x40, 0, 0, 0, 0, 0, 0, 0, 0, 14 };
        expect(ada::machoChip(armThin, sizeof(armThin)) == 1 && ada::machoChip(intelThin, sizeof(intelThin)) == 0
               && ada::machoChip(universal, sizeof(universal)) == 1 && ada::machoChip(intelFat, sizeof(intelFat)) == 0
               && ada::machoChip("#!/bin/sh", 9) == -1, "Mac REAPER: Apple chip, Intel only, universal, not a program");
        // SWS from the ReaTeam Extensions list (2026-12-21, Bernd's decision): the extension file, not its Python helper
        const char* rt = R"xml(<index version="1" name="ReaTeam Extensions"><category name="Extensions">
<reapack name="reaper-oss_SWS.ext" type="extension"><version name="2.14.0.7" time="2025-09-07T20:58:38Z">
<source platform="darwin-arm64" file="reaper_sws-arm64.dylib">https://github.com/reaper-oss/sws/releases/download/v2.14.0.7/reaper_sws-arm64.dylib</source>
<source platform="win64" type="script" file="../API/sws.py">https://github.com/reaper-oss/sws/releases/download/v2.14.0.7/sws_python64.py</source>
<source platform="win64" file="reaper_sws-x64.dll">https://github.com/reaper-oss/sws/releases/download/v2.14.0.7/reaper_sws-x64.dll</source>
<source type="data" file="Grooves/x.rgt">https://github.com/reaper-oss/sws/raw/v2.14.0.7/FingersExtras/Grooves/x.rgt</source>
</version></reapack></category></index>)xml";
        expect(ada::Catalog::readReaPackIndex(rt, "reaper-oss_SWS.ext", "win64", v, l, t) && v == "2.14.0.7" && l.endsWith("/reaper_sws-x64.dll"),
               "SWS: Windows gets the x64 extension file from the ReaTeam list");
        expect(ada::Catalog::readReaPackIndex(rt, "reaper-oss_SWS.ext", "darwin-arm64", v, l, t) && l.endsWith("/reaper_sws-arm64.dylib"),
               "SWS: Apple chip gets the arm64 file");
        bool swsFile = false;
        for (auto& d : builtIn.items) swsFile = swsFile || (d.id == "sws" && d.installType == "dylib" && !d.admin);
        expect(swsFile, "SWS: installed as a plain extension file, no password");
        {   // Bernd's published list still says "dmg" for SWS: copied as a file all the same
            ada::Manifest old;
            const bool okOld = ada::Catalog::parse(R"json({ "schema": 1, "revision": 3, "items": [ { "id": "sws", "name": "SWS Extension",
                "group": "REAPER", "kind": "extension", "source": { "type": "sws" },
                "install": { "macType": "dmg", "winType": "exe", "winArgs": "/S", "admin": true, "detectMac": "extension reaper_sws" } } ] })json", old);
            expect(okOld && old.items.size() == 1 && old.items[0].installType == "dylib" && !old.items[0].admin, "SWS: an old list's \"dmg\" becomes a file copy");
            ada::Manifest pinned;
            ada::Catalog::parse(R"json({ "schema": 1, "revision": 5, "items": [ { "id": "sws", "name": "SWS Extension", "source": { "type": "sws", "version": "2.14.0.7" } },
                { "id": "reapack", "name": "ReaPack", "source": { "type": "reapack", "version": "1.2;rm" } } ] })json", pinned);
            expect(pinned.items.size() == 2 && pinned.items[0].version == "2.14.0.7" && pinned.items[1].version.isEmpty(),
                   "SWS / ReaPack: the version Bernd holds them at is read, a bad one is ignored (newest stable)");
        }
        {   // a ReaPack entry as a plain link to the web page (like the admin page's old sample): Assembler's own way wins,
            // Bernd's texts and "hidden" stay
            ada::Manifest lk;
            const bool okLk = ada::Catalog::parse(R"json({ "schema": 1, "revision": 4, "items": [ { "id": "reapack", "name": "ReaPack (course)",
                "what": "For the scripts we use", "group": "REAPER", "kind": "app", "visible": false,
                "source": { "type": "url", "detect": "manual", "version": "1.2.5", "mac": "https://reapack.com/", "win": "https://reapack.com/" },
                "install": { "macType": "dmg", "winType": "exe" } } ] })json", lk);
            expect(okLk && lk.items.size() == 1 && lk.items[0].source == "reapack" && lk.items[0].installType == "dylib"
                   && lk.items[0].link.isEmpty() && lk.items[0].name == "ReaPack (course)" && !lk.items[0].visible
                   && lk.items[0].detectId == "extension reaper_reapack", "ReaPack: a link entry installs the right file; Bernd's text and hiding stay");
        }
        // a real list, downloaded by hand: ADA_INDEX_FILE=<index.xml> ADA_INDEX_PACKAGE=<name> ada_checks
        const juce::String ixf = juce::SystemStats::getEnvironmentVariable("ADA_INDEX_FILE", {});
        if (ixf.isNotEmpty()) {
            const juce::String pkgName = juce::SystemStats::getEnvironmentVariable("ADA_INDEX_PACKAGE", "ReaPack.ext");
            const juce::String text = juce::File(ixf).loadFileAsString();
            for (auto pf : { "darwin-arm64", "darwin64", "win64" }) {
                const bool ok = ada::Catalog::readReaPackIndex(text, pkgName, pf, v, l, t);
                std::printf("      (%s %s: %s %s %s)\n", pkgName.toRawUTF8(), pf, v.toRawUTF8(), l.toRawUTF8(), t.toRawUTF8());
                expect(ok, "a real package list: a version for this system");
            }
        }
        bool fixed = false;
        for (auto& d : builtIn.items) fixed = fixed || (d.id == "reapack" && d.source == "reapack" && d.installType == "dylib");
        expect(fixed, "ReaPack: in the built-in list as an extension (dylib)");
    }

    // 8. ReaPack lists (2026-12-21, "Beides: Paket plus Listen"): Bernd's lists go into reapack.ini, the student's stay
    {
        const juce::String studentRp = "[about]\nstate=1 1\n\n[general]\nversion=4\n\n[install]\nautoinstall=0\n\n[remotes]\n"
                                       "remote0=ReaPack|https://reapack.com/index.xml|1|2\n"
                                       "remote1=My own|https://example.org/mine.xml|1|0\n"
                                       "remote2=reateam scripts|https://old.example.org/rs.xml|0|0\n"
                                       "remote10=Tenth|https://example.org/10.xml|1|1\n"
                                       "remote3=Bad|name|1|1\nsize=11\n";
        auto lists = ada::readReaPackLists(studentRp);
        expect(lists.size() == 4 && lists[0].name == "ReaPack" && lists[3].name == "Tenth" && !lists[2].on && lists[0].autoinstall,
               "ReaPack lists: read in ReaPack's order, a broken line left out, autoinstall 2 = on");
        std::vector<ada::ReaPackList> bernds { { "ReaTeam Scripts", "https://github.com/ReaTeam/ReaScripts/raw/master/index.xml", true, true },
                                               { "MPL Scripts", "https://github.com/MichaelPilyavskiy/ReaScripts/raw/master/index.xml", true, true },
                                               { "Bad|one", "https://x.org/a.xml", true, true } };
        juce::StringArray w;
        const juce::String m = ada::mergeReaPackIni(studentRp, bernds, {}, w);
        auto now = ada::readReaPackLists(m);
        bool mine = false, rsTwice = false, rsBernd = false; int rs = 0;
        for (auto& l : now) {
            if (l.name == "My own") mine = true;
            if (l.name.equalsIgnoreCase("ReaTeam Scripts")) { rs++; rsBernd = l.on && l.url.contains("github.com/ReaTeam"); }
        }
        rsTwice = rs > 1;
        expect(mine && rsBernd && !rsTwice && now.size() == 5 && w.size() == 2, "ReaPack lists: Bernd's in, the student's own stay, none twice");
        expect(m.contains("[about]\nstate=1 1") && m.contains("autoinstall=0") && m.contains("size=5") && !m.contains("size=11")
               && m.contains("remote4=MPL Scripts|"), "ReaPack lists: the other settings stay, numbered new");
        // Bernd takes MPL out of his list: out again; the student's own stays
        juce::StringArray w2;
        auto now2 = ada::readReaPackLists(ada::mergeReaPackIni(m, { bernds[0] }, w, w2));
        bool mpl = false, mine2 = false;
        for (auto& l : now2) { mpl = mpl || l.name == "MPL Scripts"; mine2 = mine2 || l.name == "My own"; }
        expect(!mpl && mine2 && w2.size() == 1, "ReaPack lists: one Bernd took out is taken out again, the student's own stays");
        // no reapack.ini yet: ReaPack's settings with version=4 (no first-start window)
        juce::StringArray w3;
        const juce::String fresh = ada::mergeReaPackIni({}, bernds, {}, w3);
        expect(fresh.startsWith("[general]\nversion=4") && fresh.contains("[remotes]\nremote0=ReaTeam Scripts|") && fresh.contains("size=2"),
               "ReaPack lists: a new reapack.ini gets ReaPack's settings and Bernd's lists");

        // the config package: only its lists go in, the student's ReaPack settings and lists stay
        const juce::File rf = dir.getChildFile("REAPER-rp"), work = dir.getChildFile("work-rp");
        rf.createDirectory(); work.createDirectory();
        rf.getChildFile("reapack.ini").replaceWithText(studentRp, false, false, "\n");
        juce::MemoryOutputStream pkgRp;
        pkgRp << "[general]\nversion=4\n\n[manager]\nstate=bernd\n\n[remotes]\nremote0=ReaPack|https://reapack.com/index.xml|1|1\n"
                 "remote1=X-Raym Scripts|https://github.com/X-Raym/REAPER-ReaScripts/raw/master/index.xml|1|1\n"
                 "remote2=MPL Scripts|https://github.com/MichaelPilyavskiy/ReaScripts/raw/master/index.xml|1|1\nsize=3\n";
        juce::ZipFile::Builder b;
        b.addEntry(std::make_unique<juce::MemoryInputStream>(pkgRp.getMemoryBlock(), true), 9, "reapack.ini", juce::Time());
        const juce::File zip = dir.getChildFile("rp.ReaperConfigZip");
        { juce::FileOutputStream os(zip); os.setPosition(0); os.truncate(); b.writeToStream(os, nullptr); }
        // (MPL Scripts came from Bernd's admin the last time: the package leaves it alone)
        auto cr = ada::applyConfigZip(zip, rf, juce::File(), work, true, {}, {}, { "MPL Scripts" });
        const juce::String rpNow = rf.getChildFile("reapack.ini").loadFileAsString();
        expect(cr.problem.isEmpty() && cr.rpMerged && cr.rpWritten.size() == 2 && rpNow.contains("My own|") && rpNow.contains("X-Raym Scripts|")
               && !rpNow.contains("state=bernd") && rpNow.contains("autoinstall=0") && !rpNow.contains("MPL"),
               "config: the package's ReaPack lists merged in, the student's settings and lists stay, the admin's left alone");

        // the admin's lists in the manifest
        ada::Manifest rm;
        ada::Catalog::parse(R"json({ "schema": 1, "revision": 6, "items": [ { "id": "reapack", "name": "ReaPack", "source": { "type": "reapack",
            "lists": [ { "name": "ReaTeam Scripts", "url": "https://github.com/ReaTeam/ReaScripts/raw/master/index.xml", "on": true, "autoinstall": true },
                       { "name": "Premium LKC Tools", "url": "http://premium.lkc.tools", "on": false, "autoinstall": false },
                       { "name": "evil|x", "url": "https://a.org/i.xml" }, { "name": "No url", "url": "ftp://a.org" } ] } } ] })json", rm);
        expect(rm.items.size() == 1 && rm.items[0].reapackLists.size() == 2 && !rm.items[0].reapackLists[1].on
               && rm.items[0].reapackLists[0].autoinstall, "manifest: Bernd's ReaPack lists read, broken ones left out");
    }

    // Why (2026-12-22, bug): REAPER's setup ended with 1223 on Bernd's computer although REAPER was installed
    expect(ada::setupWorked("reaper", 1223, "7.86", "7.86") && ada::setupWorked("reaper", 1223, "7.86", "7.87"), "setup: REAPER 1223, but installed = worked");
    expect(!ada::setupWorked("reaper", 1223, "7.86", "7.80") && !ada::setupWorked("reaper", 1223, "7.86", {}) && !ada::setupWorked("reaper", 1223, {}, "7.86")
           && !ada::setupWorked("reaper", 2, "7.86", "7.86") && !ada::setupWorked("ahhh", 1223, "1.0", "1.0"), "setup: 1223 without the new REAPER, other codes and other items stay errors");
    expect(ada::setupWorked("ahhh", 0, {}, {}) && ada::setupWorked("ahhh", 3010, {}, {}), "setup: 0 and 3010 = worked");

    // Why (2026-12-22, Bernd's wish): on Windows Assembler runs the programs' own uninstallers
    {
        juce::String exe; juce::StringArray a;
        expect(ada::silentUninstall("\"C:\\Program Files\\REAPER (x64)\\Uninstall.exe\"", "nsis", exe, a) && exe == "C:\\Program Files\\REAPER (x64)\\Uninstall.exe"
               && a == juce::StringArray("/S"), "uninstall: REAPER runs silently");
        expect(ada::silentUninstall("C:\\Program Files\\Soundly\\Uninstall.exe /S", "nsis", exe, a) && exe == "C:\\Program Files\\Soundly\\Uninstall.exe" && a.size() == 1,
               "uninstall: a path without quotes");
        expect(ada::silentUninstall("\"C:\\ProgramData\\dmajorsound\\Alfred\\unins000.exe\" /SILENT", {}, exe, a) && a[0] == "/VERYSILENT" && a.size() == 3, "uninstall: Inno Setup without a window");
        expect(ada::silentUninstall("MsiExec.exe /I{12345678-1234-1234-1234-1234567890AB}", {}, exe, a) && a[0] == "/x" && a[1] == "{12345678-1234-1234-1234-1234567890AB}", "uninstall: msi removes, never repairs");
        expect(!ada::silentUninstall("MsiExec.exe /I{12 & calc}", {}, exe, a) && !ada::silentUninstall("\"C:\\x\\remove.exe\"", {}, exe, a) && !ada::silentUninstall("cmd /c del", {}, exe, a),
               "uninstall: an unknown kind isn't started");
        expect(ada::sameProgram("REAPER (x64)", "REAPER") && ada::sameProgram("Soundly", "Soundly") && ada::sameProgram("TDR Nova version 2.2.3", "TDR Nova") && ada::sameProgram("Soundly 1.9", "Soundly")
               && !ada::sameProgram("Soundly Place it", "Soundly") && !ada::sameProgram("REAPER Tools", "REAPER") && !ada::sameProgram("Soundlyx", "Soundly") && !ada::sameProgram("x", {}),
               "uninstall: only the program with exactly this name");
        const juce::File vst = ada::pluginFolders(false)["vst3"];
        expect(ada::mayRemoveAsAdmin(vst.getChildFile("Alfred.vst3")) && ada::mayRemoveAsAdmin(vst.getChildFile("Kilohearts")) && !ada::mayRemoveAsAdmin(vst)
               && !ada::mayRemoveAsAdmin(vst.getChildFile("Other")) && !ada::mayRemoveAsAdmin(juce::File("/etc/x.vst3")), "uninstall: only plug-ins are deleted with administrator rights");
    }

    // Why (2026-12-22, bug): four ReaTeam scripts have names too long for Windows and stopped Bernd's whole config package
    {
        const juce::String rf = "C:/Users/Laptop/AppData/Roaming/REAPER";
        const juce::String send = "triode_Adjust selected tracks sends via send window (or fader volume if no send window)";
        expect(ada::tooLongForWindows(rf, "Scripts/ReaTeam Scripts/Tracks Properties/" + send + "/triode_Subtract 1db from selected tracks sends via send window (or fader volume if no send window).lua")
               && !ada::tooLongForWindows(rf, "Scripts/ReaTeam Scripts/FX/short.lua")
               && !ada::tooLongForWindows("C:", juce::String::repeatedString("a", 200) + "/" + juce::String::repeatedString("b", 55))
               && ada::tooLongForWindows("C:", juce::String::repeatedString("a", 200) + "/" + juce::String::repeatedString("b", 56))
               && ada::tooLongForWindows("C:", juce::String::repeatedString("a", 246) + "/b"), "config: paths too long for Windows are found");
    }

    // (2026-12-23: the newest versions are asked for several at a time)
    {
        std::vector<int> done(50, 0);
        std::atomic<int> now { 0 }, most { 0 };
        ada::runInParallel(50, 4, [&](int i) {
            const int n = ++now;
            for (int m = most; n > m && !most.compare_exchange_weak(m, n);) {}
            juce::Thread::sleep(2);
            done[(size_t)i]++;
            --now;
        });
        ada::runInParallel(0, 4, [&](int) { done.clear(); });
        expect(done == std::vector<int>(50, 1) && now == 0 && most >= 2 && most <= 4, "parallel: every job once, never more than four at a time");
    }

    std::printf("%s\n", failures == 0 ? "all checks passed" : "SOME CHECKS FAILED");
    return failures == 0 ? 0 : 1;
}

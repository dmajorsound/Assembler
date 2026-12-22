// See Installed.h.
#include "Installed.h"
#include "Reaper.h"
#include "Util.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace ada {

// ---- Assembler's own record -----------------------------------------------------------------------------------------------

Record readRecord(const juce::String& id) {
    Record r;
    const juce::var v = juce::JSON::parse(settings().getValue("rec." + id));
    if (!v.isObject()) return r;
    r.exists = true;
    r.version = v["version"].toString();
    r.stamp = v["stamp"].toString();
    r.rev = (int)v["rev"];
    if (auto* a = v["files"].getArray()) for (auto& x : *a) r.files.add(x.toString());
    if (auto* a = v["kb"].getArray()) for (auto& x : *a) r.kbLines.add(x.toString());
    if (auto* a = v["configs"].getArray()) for (auto& x : *a) r.configs.add(x.toString());
    if (auto* a = v["rp"].getArray()) for (auto& x : *a) r.reapackLists.add(x.toString());
    return r;
}

void writeRecord(const juce::String& id, const Record& r) {
    auto* o = new juce::DynamicObject();
    o->setProperty("version", r.version);
    o->setProperty("stamp", r.stamp);
    o->setProperty("rev", r.rev);
    juce::Array<juce::var> f, k, c, rp;
    for (auto& x : r.files) f.add(x);
    for (auto& x : r.kbLines) k.add(x);
    for (auto& x : r.configs) c.add(x);
    for (auto& x : r.reapackLists) rp.add(x);
    o->setProperty("files", f);
    o->setProperty("kb", k);
    o->setProperty("configs", c);
    o->setProperty("rp", rp);
    o->setProperty("when", juce::Time::getCurrentTime().toISO8601(true));
    settings().setValue("rec." + id, juce::JSON::toString(juce::var(o), true));
    settings().saveIfNeeded();
}

void removeRecord(const juce::String& id) { settings().removeValue("rec." + id); settings().saveIfNeeded(); }

// ---- plug-in folders --------------------------------------------------------------------------------------------------

juce::String pluginExtension(const juce::String& format) {
    if (format == "vst3") return ".vst3";
    if (format == "au") return ".component";
    if (format == "clap") return ".clap";
    return {};
}

std::map<juce::String, juce::File> pluginFolders(bool userLevel) {
    std::map<juce::String, juce::File> m;
#if JUCE_WINDOWS
    juce::ignoreUnused(userLevel);
    const juce::File common = juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory).getSiblingFile("Common Files");
    juce::File cf = juce::File(juce::SystemStats::getEnvironmentVariable("CommonProgramFiles", common.getFullPathName()));
    m["vst3"] = cf.getChildFile("VST3");
    m["clap"] = cf.getChildFile("CLAP");
#else
    const juce::File base = userLevel ? juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Library/Audio/Plug-Ins")
                                      : juce::File("/Library/Audio/Plug-Ins");
    m["vst3"] = base.getChildFile("VST3");
    m["au"] = base.getChildFile("Components");
    m["clap"] = base.getChildFile("CLAP");
#endif
    return m;
}

// ---- macOS: package receipts and apps ------------------------------------------------------------------------------

#if JUCE_MAC
// "version: 1.4.0" from pkgutil --pkg-info <id>; "" when the package isn't known
static juce::String receiptVersion(const juce::String& id, bool* known = nullptr) {
    if (known) *known = false;
    juce::ChildProcess p;
    if (!p.start(juce::StringArray { "/usr/sbin/pkgutil", "--pkg-info", id }, juce::ChildProcess::wantStdOut)) return {};
    const juce::String out = p.readAllProcessOutput();
    p.waitForProcessToFinish(5000);
    for (auto& line : juce::StringArray::fromLines(out)) {
        if (line.startsWith("package-id:") && known) *known = true;
        if (line.startsWith("version:")) return line.fromFirstOccurrenceOf(":", false, false).trim();
    }
    return {};
}

// an app in /Applications or ~/Applications and its version (CFBundleShortVersionString)
static bool appVersion(juce::String name, juce::String& version, juce::File* where = nullptr) {
    if (!name.endsWithIgnoreCase(".app")) name << ".app";
    for (auto base : { juce::File("/Applications"), juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Applications") }) {
        const juce::File app = base.getChildFile(name);
        if (!app.isDirectory()) continue;
        if (where != nullptr) *where = app;
        const juce::File plist = app.getChildFile("Contents/Info.plist");
        if (auto x = juce::XmlDocument::parse(plist)) {
            if (auto* dict = x->getChildByName("dict"))
                for (auto* e = dict->getFirstChildElement(); e != nullptr; e = e->getNextElement())
                    if (e->hasTagName("key") && e->getAllSubText() == "CFBundleShortVersionString")
                        if (auto* val = e->getNextElement()) version = val->getAllSubText().trim();
        }
        return true;
    }
    return false;
}
#endif

// ---- Windows: the Apps list -------------------------------------------------------------------------------------------

#if JUCE_WINDOWS
// DisplayVersion of an Inno Setup uninstall entry
static juce::String innoVersion(const juce::String& appid, bool admin) {
    const juce::String key = "\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\" + appid + "_is1\\DisplayVersion";
    juce::String v = juce::WindowsRegistry::getValue((admin ? "HKEY_LOCAL_MACHINE" : "HKEY_CURRENT_USER") + key, {}, juce::WindowsRegistry::WoW64_64bit);
    if (v.isEmpty()) v = juce::WindowsRegistry::getValue((admin ? "HKEY_CURRENT_USER" : "HKEY_LOCAL_MACHINE") + key, {}, juce::WindowsRegistry::WoW64_64bit);
    return v;
}

// the entry in "Apps" whose name starts with the given text: its version ("" when there is none)
static bool appsListEntry(const juce::String& name, juce::String& version, juce::Time* installed = nullptr) {
    const HKEY roots[] = { HKEY_LOCAL_MACHINE, HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER };
    const REGSAM views[] = { KEY_WOW64_64KEY, KEY_WOW64_32KEY, 0 };
    for (int i = 0; i < 3; i++) {
        HKEY key;
        if (RegOpenKeyExW(roots[i], L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall", 0, KEY_READ | views[i], &key) != ERROR_SUCCESS) continue;
        wchar_t sub[256];
        for (DWORD n = 0;; n++) {
            DWORD len = 256;
            if (RegEnumKeyExW(key, n, sub, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            HKEY k2;
            if (RegOpenKeyExW(key, sub, 0, KEY_READ | views[i], &k2) != ERROR_SUCCESS) continue;
            wchar_t buf[512]; DWORD sz = sizeof(buf), type = 0;
            juce::String display;
            if (RegQueryValueExW(k2, L"DisplayName", nullptr, &type, (LPBYTE)buf, &sz) == ERROR_SUCCESS && type == REG_SZ)
                display = juce::String(buf, (size_t)(sz / sizeof(wchar_t))).trimCharactersAtEnd(juce::String::charToString(0));
            if (display.startsWithIgnoreCase(name)) {
                sz = sizeof(buf);
                if (RegQueryValueExW(k2, L"DisplayVersion", nullptr, &type, (LPBYTE)buf, &sz) == ERROR_SUCCESS && type == REG_SZ)
                    version = juce::String(buf, (size_t)(sz / sizeof(wchar_t))).trimCharactersAtEnd(juce::String::charToString(0)).trim();
                // InstallDate "20261210": the end of that day (it says the day only)
                sz = sizeof(buf);
                if (installed != nullptr && RegQueryValueExW(k2, L"InstallDate", nullptr, &type, (LPBYTE)buf, &sz) == ERROR_SUCCESS && type == REG_SZ) {
                    const juce::String d = juce::String(buf, (size_t)(sz / sizeof(wchar_t))).trimCharactersAtEnd(juce::String::charToString(0)).trim();
                    if (d.length() == 8 && d.containsOnly("0123456789"))
                        *installed = juce::Time(d.substring(0, 4).getIntValue(), d.substring(4, 6).getIntValue() - 1, d.substring(6, 8).getIntValue(), 23, 59, 59, 0, true);
                }
                RegCloseKey(k2);
                RegCloseKey(key);
                return true;
            }
            RegCloseKey(k2);
        }
        RegCloseKey(key);
    }
    return false;
}
#endif

// ---- Windows: a program's own uninstaller ------------------------------------------------------------------------------

// Why exact (2026-12-22): finding a program may be generous, removing one may not. "Soundly" must never remove "Soundly
// Place it".
bool sameProgram(const juce::String& displayName, const juce::String& name) {
    if (name.isEmpty() || !displayName.startsWithIgnoreCase(name)) return false;
    const juce::String rest = displayName.substring(name.length()).trimStart();
    if (rest.isEmpty() || rest.startsWithChar('(')) return true;
    const juce::String v = rest.startsWithIgnoreCase("version ") ? rest.substring(8) : rest.startsWithIgnoreCase("v") ? rest.substring(1) : rest;
    return displayName[name.length()] == ' ' && v.containsOnly("0123456789.") && juce::CharacterFunctions::isDigit(v[0]);
}

#if JUCE_WINDOWS
static juce::String regText(HKEY key, const wchar_t* value) {
    wchar_t buf[2048]; DWORD sz = sizeof(buf), type = 0;
    if (RegQueryValueExW(key, value, nullptr, &type, (LPBYTE)buf, &sz) != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) return {};
    return juce::String(buf, (size_t)(sz / sizeof(wchar_t))).trimCharactersAtEnd(juce::String::charToString(0)).trim();
}
#endif

UninstallEntry findUninstaller(const juce::String& appid, const juce::String& name, bool allUsers) {
    UninstallEntry out;
#if JUCE_WINDOWS
    const wchar_t* const base = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
    for (const bool wow32 : { false, true }) {
        if (wow32 && !allUsers) break;   // (the student's own entries have no 32-bit part)
        const REGSAM view = allUsers ? (wow32 ? KEY_WOW64_32KEY : KEY_WOW64_64KEY) : 0;
        HKEY key;
        if (RegOpenKeyExW(allUsers ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER, base, 0, KEY_READ | view, &key) != ERROR_SUCCESS) continue;
        wchar_t subKey[256];
        for (DWORD n = 0; out.command.isEmpty(); n++) {
            DWORD len = 256;
            if (RegEnumKeyExW(key, n, subKey, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            const juce::String id(subKey);
            HKEY k2;
            if (RegOpenKeyExW(key, subKey, 0, KEY_READ | view, &k2) != ERROR_SUCCESS) continue;
            if (appid.isNotEmpty() ? id.equalsIgnoreCase(appid + "_is1") : sameProgram(regText(k2, L"DisplayName"), name)) {
                out.command = regText(k2, L"QuietUninstallString");
                if (out.command.isEmpty()) out.command = regText(k2, L"UninstallString");
                out.keyPath = juce::String(base) + "\\" + id;
                out.wow32 = wow32;
            }
            RegCloseKey(k2);
        }
        RegCloseKey(key);
        if (out.command.isNotEmpty()) { out.keyPath = juce::String(allUsers ? "HKEY_LOCAL_MACHINE\\" : "HKEY_CURRENT_USER\\") + out.keyPath; return out; }
    }
#else
    juce::ignoreUnused(appid, name, allUsers);
#endif
    return {};
}

bool uninstallerGone(const UninstallEntry& e) {
#if JUCE_WINDOWS
    const bool all = e.keyPath.startsWith("HKEY_LOCAL_MACHINE");
    HKEY key;
    const juce::String path = e.keyPath.fromFirstOccurrenceOf("\\", false, false);
    if (RegOpenKeyExW(all ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER, path.toWideCharPointer(), 0,
                      KEY_READ | (all ? (e.wow32 ? KEY_WOW64_32KEY : KEY_WOW64_64KEY) : 0), &key) != ERROR_SUCCESS) return true;
    RegCloseKey(key);
    return false;
#else
    juce::ignoreUnused(e);
    return true;
#endif
}

juce::File kiloheartsCopy() {
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getSiblingFile("Local")
        .getChildFile("Programs/Kilohearts/Kilohearts Installer.exe");
}

// ---- when something was installed ---------------------------------------------------------------------------------

// Why (2026-12-13, PR #1): Kilohearts, Place it, Shape it, Soundly and SWS installed without Assembler showed a grey
// "Installed". Bernd wants every up-to-date item green, so Assembler compares this time with when the newest file went
// online. Known limit: Windows keeps a file's first creation date, so an update made outside Assembler may not count.
juce::Time installTime(const juce::File& f) {
    if (!f.exists()) return {};
#if JUCE_MAC
    {   // installed from a package: the receipt says when ("install-time: 1765400000")
        juce::ChildProcess p;
        if (p.start(juce::StringArray { "/usr/sbin/pkgutil", "--file-info", f.getFullPathName() }, juce::ChildProcess::wantStdOut)) {
            juce::int64 newest = 0;
            for (auto& line : juce::StringArray::fromLines(p.readAllProcessOutput()))
                if (line.startsWith("install-time:")) newest = juce::jmax(newest, line.fromFirstOccurrenceOf(":", false, false).trim().getLargeIntValue());
            p.waitForProcessToFinish(5000);
            if (newest > 1000000000) return juce::Time(newest * 1000);
        }
    }
    {   // copied by hand (an app from a disk image): when it was added to its folder ("2026-12-10 14:03:11 +0000")
        juce::ChildProcess p;
        if (p.start(juce::StringArray { "/usr/bin/mdls", "-raw", "-name", "kMDItemDateAdded", f.getFullPathName() }, juce::ChildProcess::wantStdOut)) {
            const juce::String out = p.readAllProcessOutput().trim();
            p.waitForProcessToFinish(5000);
            const auto t = juce::StringArray::fromTokens(out, " -:", "");
            if (t.size() >= 6 && t[0].length() == 4 && t[0].containsOnly("0123456789"))
                return juce::Time(t[0].getIntValue(), t[1].getIntValue() - 1, t[2].getIntValue(), t[3].getIntValue(), t[4].getIntValue(), t[5].getIntValue(), 0, false);
        }
    }
#endif
    return juce::jmax(f.getCreationTime(), f.getLastModificationTime());
}

// the earliest install time of several files (the oldest one decides)
static juce::Time earliestInstall(const juce::Array<juce::File>& files) {
    juce::Time t;
    for (auto& f : files) {
        const juce::Time x = installTime(f);
        if (x != juce::Time() && (t == juce::Time() || x < t)) t = x;
    }
    return t;
}

// ---- the dmajorsound tools: exactly like Collector -------------------------------------------------------------

static InstalledInfo detectKnown(const KnownTool& o) {
    InstalledInfo r;
    if (o.plugin) {
        for (bool user : { false, true })
            for (auto& [fmt, dir] : pluginFolders(user))
                if (o.formats.count(fmt) && dir.getChildFile(o.bundle + pluginExtension(fmt)).exists())
                    r.formats.addIfNotAlreadyThere(fmt);
        r.present = !r.formats.isEmpty();
    } else if (o.file.isNotEmpty()) {
        r.present = expandPath(o.file).exists();
    }
    if (!r.present) return r;
#if JUCE_MAC
    if (o.plugin) {
        for (auto& f : r.formats) {
            const juce::String v = receiptVersion(o.receipt + "." + f);
            if (v.isNotEmpty() && (r.version.isEmpty() || newer(v, r.version))) r.version = v;
        }
    } else r.version = receiptVersion(o.receipt);
#elif JUCE_WINDOWS
    r.version = innoVersion(o.appid, o.admin);
#endif
    return r;
}

// (2026-12-07, version 0.1.1 beta: Place it and Shape it are found by the name of their plug-ins)
// A plug-in of another vendor: the hint "plugin Place it" matches any plug-in file in the usual folders whose name contains
// those words (spaces, dashes and case ignored). Used for items without a known file name.
juce::Array<juce::File> pluginsByName(const juce::String& hint, juce::StringArray* formats) {
    juce::Array<juce::File> out;
    const auto norm = [](const juce::String& x) { juce::String o; for (auto c : x.toLowerCase()) if (juce::CharacterFunctions::isLetterOrDigit(c)) o += c; return o; };
    const juce::String want = norm(hint);
    if (want.isEmpty()) return out;
    for (bool user : { false, true })
        for (auto& [fmt, dir] : pluginFolders(user))
            for (auto& f : dir.findChildFiles(juce::File::findFilesAndDirectories, false))
                if (f.getFileExtension().equalsIgnoreCase(pluginExtension(fmt)) && norm(f.getFileNameWithoutExtension()).contains(want)) {
                    out.addIfNotAlreadyThere(f);
                    if (formats != nullptr) formats->addIfNotAlreadyThere(fmt);
                }
    return out;
}

// Pro Tools plug-ins (AAX): Assembler never installs them, but takes them away again when a tool is uninstalled
juce::File aaxFolder() {
#if JUCE_WINDOWS
    const juce::File common = juce::File::getSpecialLocation(juce::File::globalApplicationsDirectory).getSiblingFile("Common Files");
    return juce::File(juce::SystemStats::getEnvironmentVariable("CommonProgramFiles", common.getFullPathName())).getChildFile("Avid/Audio/Plug-Ins");
#else
    return juce::File("/Library/Application Support/Avid/Audio/Plug-Ins");
#endif
}

juce::Array<juce::File> aaxByName(const juce::String& hint) {
    juce::Array<juce::File> out;
    const auto norm = [](const juce::String& x) { juce::String o; for (auto c : x.toLowerCase()) if (juce::CharacterFunctions::isLetterOrDigit(c)) o += c; return o; };
    const juce::String want = norm(hint);
    if (want.isEmpty()) return out;
    for (auto& f : aaxFolder().findChildFiles(juce::File::findFilesAndDirectories, false))
        if (f.hasFileExtension("aaxplugin") && norm(f.getFileNameWithoutExtension()).contains(want)) out.addIfNotAlreadyThere(f);
    return out;
}

InstalledInfo detectInstalled(const ItemDef& it, const KnownTool* known) {
    InstalledInfo r;
    r.record = readRecord(it.id);
    if (known != nullptr) {
        r = detectKnown(*known);
        r.record = readRecord(it.id);
        return r;
    }
    if (it.isFiles()) {
        // Bernd's files: there when Assembler copied them and they are still in place (a configuration package
        // goes into REAPER's own files, so the record of it is enough - also one written by Assembler 0.1.10 and older)
        // (2026-12-13, PR #1, bug: the config package showed "Not installed" after it was installed)
        bool config = !r.record.configs.isEmpty();
        for (auto& f : it.files) config = config || f.name.endsWithIgnoreCase(".ReaperConfigZip");
        bool all = r.record.exists && (!r.record.files.isEmpty() || config);
        for (auto& f : r.record.files) all = all && juce::File(f).exists();
        r.present = all;
        r.version = all ? "r" + juce::String(r.record.rev) : juce::String();
        return r;
    }
    if (it.installType == "dylib" || it.installType == "dll") {
        // a REAPER extension: the file in UserPlugins
        bool all = r.record.exists && !r.record.files.isEmpty();
        for (auto& f : r.record.files) all = all && juce::File(f).exists();
        r.present = all;
        r.version = all ? r.record.version : juce::String();
        if (all || it.detectId.isEmpty()) return r;
    }
    if (it.detectId.startsWithIgnoreCase("extension ")) {
        // a REAPER extension that someone else's installer put into UserPlugins (like SWS): a file that starts with the given name
        const juce::String prefix = it.detectId.fromFirstOccurrenceOf("extension ", false, true).trim();
        bool found = false;
        juce::Array<juce::File> got;
        if (prefix.isNotEmpty())
            for (auto& f : reaperFolder().getChildFile("UserPlugins").findChildFiles(juce::File::findFiles, false, prefix + "*"))
                if (f.hasFileExtension("dylib;dll")) { found = true; got.add(f); }
        r.present = found;
        if (found) r.since = earliestInstall(got);
        r.version = found ? (r.record.exists ? r.record.version : juce::String()) : juce::String();
        return r;
    }
    if (it.detectId.startsWithIgnoreCase("plugin ")) {
        const auto files = pluginsByName(it.detectId.fromFirstOccurrenceOf("plugin ", false, true), &r.formats);
        const bool found = !files.isEmpty();
        r.present = found;
        if (found) r.since = earliestInstall(files);
        r.version = found ? (r.record.exists ? r.record.version : juce::String()) : juce::String();
        return r;
    }
    if (it.detectId.isNotEmpty()) {
        juce::String v;
        bool found = false;
#if JUCE_MAC
        const bool looksLikeId = it.detectId.containsChar('.') && !it.detectId.endsWithIgnoreCase(".app") && !it.detectId.containsChar(' ');
        if (looksLikeId) { v = receiptVersion(it.detectId, &found); }
        juce::File app;
        if (!found) { found = appVersion(it.detectId, v, &app); if (found) r.since = installTime(app); }
#elif JUCE_WINDOWS
        found = appsListEntry(it.detectId, v, &r.since);
#endif
        if (found) {
            r.present = true;
            r.version = v.isNotEmpty() ? v : (r.record.exists ? r.record.version : juce::String());
            return r;
        }
        // the Kilohearts Installer may be deleted after use: its plug-in folder then shows that Kilohearts is installed
        // (2026-12-07, in version 0.1.2 beta)
        if (it.id == "kilohearts") {
            juce::Array<juce::File> got;
#if JUCE_WINDOWS
            // (2026-12-22: the installer app Assembler keeps counts as installed, like the app in Applications on the Mac)
            if (kiloheartsCopy().existsAsFile()) { found = true; got.add(kiloheartsCopy()); }
#endif
            for (bool user : { false, true })
                for (auto& [fmt, dir] : pluginFolders(user))
                    if (dir.getChildFile("Kilohearts").isDirectory()) { found = true; got.add(dir.getChildFile("Kilohearts")); }
            if (found) r.since = earliestInstall(got);
            if (found) { r.present = true; r.version = r.record.exists ? r.record.version : juce::String(); return r; }
        }
        // the hint is the computer's own answer: not found means not installed (even if Assembler installed it once)
        r.present = false;
        return r;
    }
    // nothing to look at but Assembler's own record
    r.present = r.record.exists;
    r.version = r.record.version;
    return r;
}

} // namespace ada

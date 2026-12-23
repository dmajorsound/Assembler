// Taking things off this computer again (see Runner.h).
#include "Runner.h"
#include "Reaper.h"
#include "WinSetup.h"
#include "Util.h"
#include <algorithm>

namespace ada {

// ---- taking things off this computer ---------------------------------------------------------------------------------------
// Only paths that Assembler worked out itself are removed: the plug-in files of the known tools, the files Assembler copied
// (its record), the app from the Applications folder, and what a package receipt lists (macOS).

static bool safePathText(const juce::String& s) { return s.length() > 8 && !s.containsAnyOf("\"'\\$`;&|<>*?\n\r"); }

static bool removeNow(const juce::File& f) {
    if (!f.exists() && !f.isSymbolicLink()) return true;
    return f.isDirectory() ? f.deleteRecursively() : f.deleteFile();
}

#if JUCE_MAC
// one password for everything that sits in a folder the student can't write to
static bool removeAsAdmin(const juce::StringArray& paths) {
    if (paths.isEmpty()) return true;
    juce::String cmd = "/bin/rm -rf";
    for (auto& p : paths) { if (!safePathText(p) || !p.startsWith("/")) return false; cmd << " '" << p << "'"; }
    juce::ChildProcess pr;
    const juce::String script = "do shell script \"" + cmd + "\" with administrator privileges with prompt \"Assembler wants to remove what you picked.\"";
    if (!pr.start(juce::StringArray { "/usr/bin/osascript", "-e", script }, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr)) return false;
    pr.readAllProcessOutput();
    pr.waitForProcessToFinish(60000);
    return pr.getExitCode() == 0;
}

// the plug-in bundles and apps a package put on the computer (top level only), from its receipt
static juce::StringArray receiptBundles(const juce::String& pkgId) {
    juce::StringArray out;
    if (!plainId(pkgId.replaceCharacter('.', '-'))) return out;
    juce::ChildProcess info;
    juce::String loc = "/";
    if (info.start(juce::StringArray { "/usr/sbin/pkgutil", "--pkg-info", pkgId }, juce::ChildProcess::wantStdOut)) {
        for (auto& l : juce::StringArray::fromLines(info.readAllProcessOutput()))
            if (l.startsWith("location:")) loc = "/" + l.fromFirstOccurrenceOf(":", false, false).trim();
        info.waitForProcessToFinish(5000);
    }
    juce::ChildProcess files;
    if (!files.start(juce::StringArray { "/usr/sbin/pkgutil", "--files", pkgId }, juce::ChildProcess::wantStdOut)) return out;
    for (auto& l : juce::StringArray::fromLines(files.readAllProcessOutput())) {
        const juce::String rel = l.trim();
        if (rel.isEmpty() || rel.contains("/Contents/") || rel.containsChar('\n')) continue;
        const bool top = rel.endsWith(".vst3") || rel.endsWith(".component") || rel.endsWith(".clap") || rel.endsWith(".app");
        if (!top) continue;
        const juce::File f = juce::File(loc).getChildFile(rel);
        const juce::String p = f.getFullPathName();
        if (p.startsWith("/Library/Audio/Plug-Ins/") || p.startsWith("/Applications/") || p.contains("/Library/Audio/Plug-Ins/")) out.addIfNotAlreadyThere(p);
    }
    files.waitForProcessToFinish(5000);
    return out;
}
#endif

#if JUCE_WINDOWS
// in the copy with administrator rights. The job file only says which program: Assembler looks up its uninstaller here again,
// and only among the entries that need an administrator to write (nobody can slip in another program through the job file).
void Runner::runRemovals(const juce::var& root, const std::function<void(const juce::String&)>& step) {
    auto* list = root["remove"].getArray();
    if (list == nullptr) return;
    for (auto& j : *list) {
        const juce::String id = j["id"].toString();
        if (!plainId(id)) continue;
        step("start " + id);
        const UninstallEntry e = findUninstaller(j["appid"].toString(), j["name"].toString(), true);
        bool ok = e.command.isEmpty() || runUninstaller(id, e);
        if (auto* files = j["files"].getArray())
            for (auto& x : *files) {
                if (!juce::File::isAbsolutePath(x.toString())) continue;
                const juce::File f(x.toString());
                if (!f.exists()) continue;   // (the uninstaller took it)
                const bool done = mayRemoveAsAdmin(f) && removeNow(f);
                logLine(id + (done ? ": removed " : ": couldn't remove ") + f.getFullPathName());
                ok = ok && done;
            }
        step((ok ? "ok " : "fail ") + id + (ok ? "" : " remove"));
    }
}

void Runner::removeElevated() {
    if (removals.empty()) return;
    std::vector<PlanItem*> items;
    juce::Array<juce::var> list;
    for (auto& r : removals) {
        if (stopRequested.load()) { set(r.id, ItemStatus::cancelled); continue; }
        auto* o = new juce::DynamicObject();
        o->setProperty("id", r.id); o->setProperty("name", r.name); o->setProperty("appid", r.appid);
        juce::Array<juce::var> f; for (auto& x : r.files) f.add(x);
        o->setProperty("files", f);
        list.add(juce::var(o));
        for (auto& it : plan.items) if (it.item.id == r.id) items.push_back(&it);
    }
    removals.clear();
    if (list.isEmpty()) return;
    const juce::File dir = workFolder(), status = dir.getChildFile("status.txt"), jobs = dir.getChildFile("jobs.json");
    dir.createDirectory();
    status.replaceWithText({});
    auto* root = new juce::DynamicObject();
    root->setProperty("status", status.getFullPathName());
    root->setProperty("remove", list);
    jobs.replaceWithText(juce::JSON::toString(juce::var(root)));
    const bool refused = !runSelfElevated(jobs, [&] { readStatusFile(status, items); });
    for (auto* it : items) {
        const auto s = get(it->item.id);
        if (s.phase == ItemStatus::done) { removeRecord(it->item.id); set(it->item.id, ItemStatus::done, 1.0, "Removed"); }
        else if (s.phase != ItemStatus::failed)
            set(it->item.id, refused ? ItemStatus::cancelled : ItemStatus::failed, 0, refused ? "Cancelled" : "Couldn't be removed (see the log)");
    }
}
#else
void Runner::runRemovals(const juce::var&, const std::function<void(const juce::String&)>&) {}
void Runner::removeElevated() {}
#endif

// everything of the item that is on this computer (some of it may be gone already)
static juce::Array<juce::File> whatToRemove(const PlanItem& it, const Record& rec) {
    juce::Array<juce::File> out;
    const auto add = [&out](const juce::Array<juce::File>& files) { for (auto& f : files) out.addIfNotAlreadyThere(f); };
    if (it.isKnown) {
        if (it.known.plugin) {
            for (bool user : { true, false })
                for (auto& [fmt, dir] : pluginFolders(user))
                    if (it.known.formats.count(fmt)) out.add(dir.getChildFile(it.known.bundle + pluginExtension(fmt)));
        } else if (it.known.file.isNotEmpty()) out.add(expandPath(it.known.file));
    }
    for (auto& f : rec.files) out.addIfNotAlreadyThere(juce::File(f));
    if (it.isKnown || it.item.isFiles()) return out;

    // (2026-12-08, version 0.1.3 beta: so that removing Place it, Shape it, Kilohearts and TDR Nova also takes their
    // plug-ins; Assembler knows no file names for them)
    // another vendor's plug-ins (hint "plugin Place it"): every plug-in file with that name in the usual folders
    if (const auto name = it.item.pluginHint(); name.isNotEmpty()) {
        add(pluginsByName(name));
        // (AAX: none on install, removed on uninstall - since 2026-12-08, version 0.1.4 beta)
        add(aaxByName(name));   // (Pro Tools versions come out too)
    }
    // Why (2026-12-21, ReaPack wish): an extension put into UserPlugins by someone else (by hand, by ReaPack itself or by
    // SWS's own installer) has no record from Assembler; removing it then did nothing. Hint "extension reaper_reapack":
    // the extension files with that name in UserPlugins come out too (only .dylib / .dll; ReaPack's own folder with the
    // student's package list stays).
    add(extensionsByName(it.item.extensionHint()));
    if (it.item.id == "kilohearts") {
        // Kilohearts: its plug-ins sit in their own folder inside the plug-in folders (the installer app itself is handled below)
        add(kiloheartsFolders());
#if JUCE_WINDOWS
        out.addIfNotAlreadyThere(kiloheartsCopy());   // (put there by keepKilohearts)
#endif
    }
#if JUCE_MAC
    if (it.item.detectsPackage()) for (auto& p : receiptBundles(it.item.detectId)) out.addIfNotAlreadyThere(juce::File(p));
    else if (it.item.detectId.isNotEmpty()) {
        juce::String n = it.item.detectId;
        if (!n.endsWithIgnoreCase(".app")) n << ".app";
        for (auto& base : applicationFolders()) if (base.getChildFile(n).exists()) out.addIfNotAlreadyThere(base.getChildFile(n));
    }
#endif
    return out;
}

// Bernd's shortcuts: the lines Assembler wrote come out of reaper-kb.ini again
static void removeShortcuts(const Record& rec) {
    const juce::File kb = reaperKb();
    if (rec.kbLines.isEmpty() || !kb.existsAsFile()) return;
    juce::StringArray written;
    kb.replaceWithText(mergeKeymap(kb.loadFileAsString(), {}, true, rec.kbLines, written), false, false, "\n");
}

void Runner::uninstallItem(PlanItem& it) {
    const juce::String id = it.item.id;
    set(id, ItemStatus::installing, 1.0);
    int removed = 0;
#if JUCE_WINDOWS
    // the program's own uninstaller comes first: it also takes out its entry in the Apps list and its shortcuts
    if (id == "reaper" && reaperIsRunning()) { set(id, ItemStatus::failed, 1.0, "REAPER is open. Quit it, then try again."); return; }
    Removal later;
    later.id = id;
    if (it.isKnown) later.appid = it.known.appid;
    else if (!it.item.isFiles() && it.item.extensionHint().isEmpty())
        later.name = it.item.pluginHint().isNotEmpty() ? it.item.pluginHint() : it.item.detectId;
    const bool hasEntry = later.appid.isNotEmpty() || later.name.isNotEmpty();
    if (hasEntry)
        if (const auto e = findUninstaller(later.appid, later.name, false); e.command.isNotEmpty() && runUninstaller(id, e)) removed++;
#endif
    const Record rec = readRecord(id);
    juce::StringArray left;
    for (auto& f : whatToRemove(it, rec)) {
        if (!f.exists()) continue;
        // apps go to the Trash (the student can still get them back), everything else is deleted
        if ((f.hasFileExtension("app") && f.moveToTrash()) || removeNow(f)) { removed++; logLine(id + ": removed " + f.getFullPathName()); }
        else left.add(f.getFullPathName());
    }
#if JUCE_MAC
    if (!left.isEmpty()) {
        if (removeAsAdmin(left)) { removed += left.size(); left.clear(); }
        else if (stopRequested.load()) { set(id, ItemStatus::cancelled); return; }
    }
#endif
    removeShortcuts(rec);
#if JUCE_WINDOWS
    // the rest needs administrator rights: collected, so that Windows asks only once (removeElevated)
    const bool elevated = hasEntry && findUninstaller(later.appid, later.name, true).command.isNotEmpty();
    const bool allowed = std::all_of(left.begin(), left.end(), [](const juce::String& p) { return mayRemoveAsAdmin(juce::File(p)); });
    if (elevated || (!left.isEmpty() && allowed)) {
        later.files = left;
        removals.push_back(later);
        set(id, ItemStatus::waiting);
        return;
    }
    if (!left.isEmpty()) { set(id, ItemStatus::failed, 1.0, "Some files couldn't be removed. Quit REAPER, then try again."); return; }
    if (removed == 0 && !it.isKnown && it.item.detectId.isNotEmpty() && !it.item.isFiles()) {
        set(id, ItemStatus::failed, 1.0, "Remove it in Windows Settings, Apps.");
        return;
    }
#else
    if (!left.isEmpty()) { set(id, ItemStatus::failed, 1.0, "Some files couldn't be removed. Details are in the log."); return; }
#endif
    removeRecord(id);
    set(id, ItemStatus::done, 1.0, removed > 0 ? "Removed" : "Nothing to remove");
}

} // namespace ada

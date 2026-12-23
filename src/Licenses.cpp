// See Licenses.h.
#include "Licenses.h"
#include "Reaper.h"
#include "Util.h"
#include <juce_cryptography/juce_cryptography.h>
#include <juce_events/juce_events.h>

namespace ada {

static juce::String keyHash(const juce::String& key) { return juce::SHA256(key.trim().toUTF8()).toHexString(); }

void Licenses::openInBackground(const juce::String& password, std::function<void(bool, const VaultValues&)> done) {
    juce::Thread::launch([v = vault, password, done = std::move(done)] {
        VaultValues values;
        const bool ok = openVault(v, password, values);
        juce::MessageManager::callAsync([ok, values, done] { done(ok, values); });
    });
}

// the password saved on this computer opens this year's vault in the background (it takes a moment on purpose)
void Licenses::setVault(const Vault& v) {
    if (triedSaved && v == vault) return;
    vault = v;
    if (vault.empty()) return;
    const juce::String password = settings().getValue("vault.password");
    if (password.isEmpty()) return;
    triedSaved = true;
    openInBackground(password, [w = juce::WeakReference<Licenses>(this), v](bool ok, const VaultValues& values) {
        if (w == nullptr || !(w->vault == v)) return;   // (a newer list arrived meanwhile: its own answer counts)
        w->isOpen = ok;
        w->opened = ok ? values : VaultValues();
        w->refresh();
        if (w->onChange) w->onChange();
    });
}

void Licenses::unlock(const juce::String& password, std::function<void(bool)> done) {
    openInBackground(password, [w = juce::WeakReference<Licenses>(this), password, done](bool ok, const VaultValues& values) {
        if (w == nullptr) return;
        if (ok) {
            w->opened = values;
            w->isOpen = true;
            w->triedSaved = true;
            settings().setValue("vault.password", password);
            settings().saveIfNeeded();
            w->refresh();
        }
        done(ok);
    });
}

// Rationale (2026-12-21, request): "the licenses change every year" (Bernd). Assembler offers the new license only
// to students whose REAPER license came from Assembler (it remembers which one); a student with an own license is
// never asked, and neither is someone who already has this year's license.
bool Licenses::lookForNewOne() const {
    if (testNew >= 0) return testNew == 1;
    if (!isOpen || opened.reaper.isEmpty() || !isActivated) return false;
    const juce::String applied = settings().getValue("license.applied");
    if (applied.isEmpty()) return false;
    const juce::String now = keyHash(opened.reaper);
    return now != applied && keyHash(reaperLicenseFile().loadFileAsString()) != now;
}

bool Licenses::refresh() {
    const bool wasActivated = isActivated, wasNew = isNewWaiting;
    isActivated = testActivated >= 0 ? testActivated == 1 : reaperLicensed();
    isNewWaiting = lookForNewOne();
    return isActivated != wasActivated || isNewWaiting != wasNew;
}

bool Licenses::applyUnlocked(juce::String& problem) {
    problem = writeReaperLicense(opened.reaper);
    if (problem.isNotEmpty()) return false;
    settings().setValue("license.applied", keyHash(opened.reaper));
    settings().saveIfNeeded();
    refresh();
    return true;
}

juce::String Licenses::applyPasted(const juce::String& key) {
    const juce::String problem = writeReaperLicense(key);
    if (problem.isEmpty()) {
        // Why (2026-12-22, check of the whole app): the student's own key isn't one from Assembler any more, so next
        // year's class license is not offered in its place (the rule at lookForNewOne)
        settings().removeValue("license.applied");
        settings().saveIfNeeded();
        refresh();
    }
    return problem;
}

} // namespace ada

#pragma once
// The REAPER license and the Soundly code on this computer: opens the locked part of the list (Vault.h) with the student's
// password, writes REAPER's license and knows when a new one is waiting. No window code: the help cards are in HelpLayer.
// Rationale (2026-12-21, request): Bernd asked whether students can enter the REAPER license and the Soundly code
// through Assembler, as an optional extra button for those who haven't activated yet, so nobody is asked on every run.
// REAPER: Assembler writes the key the student pastes into REAPER's license file (see Reaper.h). Soundly takes its
// code only in its own window, so Assembler can only help: show the steps, copy the code, open Soundly.
#include "Vault.h"
#include <functional>

namespace ada {

class Licenses {
public:
    std::function<void()> onChange;              // something changed (message thread)

    // The locked part of the list, as it is now: opens it with the password saved on this computer, in the background.
    // Why it remembers what it tried (2026-12-23, Bernd's wish: make it faster): the window calls this for every tool the
    // list learns something about. Opening takes a moment on purpose (0.15 s per group and more), and before, it started
    // again each time until it was open - with an outdated password about 15 times at every start, for nothing.
    void setVault(const Vault& v);
    // the student typed this password: opens the vault in the background; done(ok) comes on the message thread
    void unlock(const juce::String& password, std::function<void(bool ok)> done);

    bool locked() const { return !vault.empty(); }            // there is something to open
    bool open() const { return isOpen; }
    const VaultValues& values() const { return opened; }       // what the password opened (role, license, Soundly code)
    juce::String year() const { return vault.label.isNotEmpty() ? " for " + vault.label : juce::String(); }

    bool activated() const { return isActivated; }             // REAPER's license file is there
    bool newOneWaiting() const { return isNewWaiting; }        // Bernd put a new license in (next school year)
    // looks at REAPER's license file again; true when one of the two answers above changed.
    // Why kept (2026-12-23): before, every drawing of the window read the file and worked out checksums.
    bool refresh();

    bool applyUnlocked(juce::String& problem);                 // writes the opened license as REAPER's and remembers it
    juce::String applyPasted(const juce::String& key);         // writes the student's own key; returns the problem or ""

    // (the tests: made-up answers instead of this computer's)
    void pretendActivated(bool on) { testActivated = on ? 1 : 0; refresh(); }
    void pretendOpen(const VaultValues& v, bool newLicense) { opened = v; isOpen = true; testNew = newLicense ? 1 : 0; refresh(); }
    void pretendVault(const Vault& v) { vault = v; testNew = juce::jmax(0, testNew); refresh(); }

private:
    bool lookForNewOne() const;
    void openInBackground(const juce::String& password, std::function<void(bool, const VaultValues&)> done);

    Vault vault;
    VaultValues opened;
    bool isOpen = false, isActivated = false, isNewWaiting = false, triedSaved = false;
    int testActivated = -1, testNew = -1;                      // -1: the real answer
    JUCE_DECLARE_WEAK_REFERENCEABLE(Licenses)
};

} // namespace ada

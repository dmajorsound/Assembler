#pragma once
// The locked part of the manifest: this school year's REAPER license and the Soundly codes, one locked copy per group
// (students, teachers), each opened with that group's password.
// Rationale (2026-12-21, request, Bernd's decision): Bernd wants to manage the REAPER license and the Soundly codes in
// the admin tool and change them every school year; teachers and students get different Soundly codes. The manifest
// and the website are public, so the values go in only locked with a password (Bernd puts the passwords on Moodle).
// Rejected: the license only in Bernd's browser (students would keep pasting it from Moodle) and the codes readable in
// the public list (anyone could take the REAPER license). Honest limit: whoever has a password can read that group's
// values, and a short password can be guessed by trying - the admin tool asks for a long one.
//
// The lock (the same in admin/index.html, checked by tests/checks.cpp against a copy the admin page's code made):
//   key   = PBKDF2-HMAC-SHA256(password, salt, iter, 64 bytes); first 32 bytes lock, last 32 bytes seal
//   data  = the values as JSON, XOR with HMAC-SHA256(lock, nonce + 4-byte block number) blocks
//   tag   = HMAC-SHA256(seal, nonce + data): a wrong password or a changed byte never opens
#include <juce_core/juce_core.h>
#include <vector>

namespace ada {

struct VaultGroup {
    juce::String role;                   // "student" | "teacher"
    juce::MemoryBlock salt, nonce, data, tag;
    bool operator==(const VaultGroup& o) const { return role == o.role && salt == o.salt && nonce == o.nonce && data == o.data && tag == o.tag; }
};

struct Vault {
    juce::String label;                  // the school year, e.g. "2026/27" (shown to the student, not secret)
    int iter = 0;
    std::vector<VaultGroup> groups;
    bool empty() const { return groups.empty(); }
    bool operator==(const Vault& o) const { return label == o.label && iter == o.iter && groups == o.groups; }
};

// what a group's password opens
struct VaultValues {
    juce::String role;                   // "student" | "teacher"
    juce::String reaper;                 // the REAPER license key ("" = none this year)
    juce::String soundly;                // this group's Soundly activation code ("" = none)
};

// reads "vault" from the manifest; an invalid vault comes back empty
Vault parseVault(const juce::var& v);

// tries the password on every group; true and the values when one opens
bool openVault(const Vault& vault, const juce::String& password, VaultValues& out);

// the building blocks (also used by the checks)
juce::MemoryBlock hmacSha256(const juce::MemoryBlock& key, const juce::MemoryBlock& msg);
juce::MemoryBlock pbkdf2Sha256(const juce::String& password, const juce::MemoryBlock& salt, int iter, int bytes);

} // namespace ada

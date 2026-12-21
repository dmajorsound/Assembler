// See Vault.h.
#include "Vault.h"
#include <juce_cryptography/juce_cryptography.h>

namespace ada {

static juce::MemoryBlock fromB64(const juce::String& s) {
    juce::MemoryOutputStream out;
    if (!juce::Base64::convertFromBase64(out, s.trim())) return {};
    return out.getMemoryBlock();
}

juce::MemoryBlock hmacSha256(const juce::MemoryBlock& keyIn, const juce::MemoryBlock& msg) {
    juce::MemoryBlock key = keyIn;
    if (key.getSize() > 64) key = juce::SHA256(key).getRawData();
    key.ensureSize(64, true);
    juce::MemoryBlock in(64 + msg.getSize()), outer(64 + 32);
    for (size_t i = 0; i < 64; i++) {
        in[i] = (char)(key[i] ^ 0x36);
        outer[i] = (char)(key[i] ^ 0x5c);
    }
    if (msg.getSize() > 0) in.copyFrom(msg.getData(), 64, msg.getSize());
    const juce::MemoryBlock inner = juce::SHA256(in).getRawData();
    outer.copyFrom(inner.getData(), 64, 32);
    return juce::SHA256(outer).getRawData();
}

juce::MemoryBlock pbkdf2Sha256(const juce::String& password, const juce::MemoryBlock& salt, int iter, int bytes) {
    const juce::MemoryBlock pw(password.toRawUTF8(), password.getNumBytesAsUTF8());
    juce::MemoryBlock out;
    for (int block = 1; (int)out.getSize() < bytes; block++) {
        juce::MemoryBlock s = salt;
        const char be[4] = { (char)(block >> 24), (char)(block >> 16), (char)(block >> 8), (char)block };
        s.append(be, 4);
        juce::MemoryBlock u = hmacSha256(pw, s), t = u;
        for (int i = 1; i < iter; i++) {
            u = hmacSha256(pw, u);
            for (size_t k = 0; k < 32; k++) t[k] = (char)(t[k] ^ u[k]);
        }
        out.append(t.getData(), 32);
    }
    out.setSize((size_t)bytes);
    return out;
}

Vault parseVault(const juce::var& v) {
    Vault out;
    if (!v.isObject() || (int)v["v"] != 1) return out;
    out.label = v["label"].toString().trim().substring(0, 40);
    out.iter = (int)v["iter"];
    // (at least 50 000 rounds, so guessing a password costs time; at most 2 million, so Assembler never hangs)
    if (out.iter < 50000 || out.iter > 2000000) return {};
    if (auto* a = v["groups"].getArray())
        for (auto& g : *a) {
            VaultGroup vg;
            vg.role = g["role"].toString().trim().toLowerCase();
            vg.salt = fromB64(g["salt"].toString());
            vg.nonce = fromB64(g["nonce"].toString());
            vg.data = fromB64(g["data"].toString());
            vg.tag = fromB64(g["tag"].toString());
            if ((vg.role == "student" || vg.role == "teacher") && vg.salt.getSize() >= 16 && vg.nonce.getSize() == 16
                && vg.tag.getSize() == 32 && vg.data.getSize() > 0 && vg.data.getSize() < 20000)
                out.groups.push_back(vg);
        }
    return out;
}

bool openVault(const Vault& vault, const juce::String& password, VaultValues& out) {
    if (password.isEmpty()) return false;
    for (auto& g : vault.groups) {
        const juce::MemoryBlock key = pbkdf2Sha256(password, g.salt, vault.iter, 64);
        const juce::MemoryBlock lock(key.getData(), 32), seal(static_cast<const char*>(key.getData()) + 32, 32);
        juce::MemoryBlock signedPart = g.nonce;
        signedPart.append(g.data.getData(), g.data.getSize());
        const juce::MemoryBlock tag = hmacSha256(seal, signedPart);
        // compare every byte (no early stop), then decide
        int diff = 0;
        for (size_t i = 0; i < 32; i++) diff |= (tag[i] ^ g.tag[i]);
        if (diff != 0) continue;
        juce::MemoryBlock plain(g.data.getSize());
        for (size_t off = 0, block = 0; off < g.data.getSize(); off += 32, block++) {
            juce::MemoryBlock n = g.nonce;
            const char be[4] = { (char)(block >> 24), (char)(block >> 16), (char)(block >> 8), (char)block };
            n.append(be, 4);
            const juce::MemoryBlock ks = hmacSha256(lock, n);
            for (size_t k = 0; k < 32 && off + k < g.data.getSize(); k++) plain[off + k] = (char)(g.data[off + k] ^ ks[k]);
        }
        const juce::var j = juce::JSON::parse(plain.toString());
        if (!j.isObject()) continue;
        out.role = g.role;
        out.reaper = j["reaper"].toString().trim().substring(0, 8000);
        out.soundly = j["soundly"].toString().trim().substring(0, 60);
        return true;
    }
    return false;
}

} // namespace ada

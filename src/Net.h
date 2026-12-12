#pragma once
// Assembler's network calls: read a small text (manifest.json, GitHub's release list), look at a download link without
// downloading it (to notice a new file behind the same link), and download a file. All can be cancelled from another thread.
#include <juce_core/juce_core.h>
#include <functional>

namespace ada {

using Cancelled = std::function<bool()>;

// Reads a text of at most maxBytes. status: the HTTP status (0 = no connection). Gives up after timeoutMs.
bool httpGetData(const juce::String& url, juce::MemoryBlock& data, int& status, int timeoutMs = 8000,
                 const Cancelled& cancelled = {}, int maxBytes = 2000000);
bool httpGet(const juce::String& url, juce::String& body, int& status, int timeoutMs = 8000,
             const Cancelled& cancelled = {}, int maxBytes = 2000000);

// What the server says about the file behind a link, without downloading it: its ETag, last change and size.
// stamp: one line made of these, the same as long as the file is the same ("" when the server says nothing useful).
struct Probe {
    bool ok = false;
    int status = 0;
    juce::String stamp, finalUrl, error;
    juce::int64 size = -1;
    juce::Time modified;           // Last-Modified: when the file at the link last changed (juce::Time() = not said)
};
Probe probe(const juce::String& url, int timeoutMs = 8000, const Cancelled& cancelled = {});

// Downloads url into target: first as "<target>.part", renamed only when the whole file arrived (as long as the
// server said). progress: 0..1, or -1 while the size is unknown. Gives up when nothing arrives for 30 s.
// stamp: the file's stamp (see Probe), for noticing later that the link has a new file. error: a short reason.
bool download(const juce::String& url, const juce::File& target, const std::function<void(double)>& progress,
              const Cancelled& cancelled, juce::String& error, juce::String* stamp = nullptr);

// the stamp for a set of response headers (ETag, Last-Modified, Content-Length)
juce::String stampFrom(const juce::StringPairArray& headers, juce::int64 size);

} // namespace ada

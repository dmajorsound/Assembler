// See Net.h. The download is the one from Collector, which comes from Ahh! and OLAAF.
#include "Net.h"
#include "Util.h"

namespace ada {

static juce::String userAgent() { return "User-Agent: Assembler/" ADA_VERSION_FULL " (HTL Spengergasse)\r\n"; }

static bool allowed(const juce::String& url) { return httpsUrl(url); }

bool httpGetData(const juce::String& url, juce::MemoryBlock& data, int& status, int timeoutMs, const Cancelled& cancelled, int maxBytes) {
    status = 0;
    data.reset();
    if (!allowed(url)) return false;
    const bool api = url.startsWith("https://api.github.com/");
    juce::WebInputStream in(juce::URL(url), false);
    in.withExtraHeaders((api ? juce::String("Accept: application/vnd.github+json\r\n") : juce::String("Cache-Control: no-cache\r\n")) + userAgent())
      .withConnectionTimeout(timeoutMs)
      .withNumRedirectsToFollow(5);
    if (!in.connect(nullptr)) return false;
    status = in.getStatusCode();
    if (status != 200) return false;
    juce::MemoryOutputStream out;
    const double until = juce::Time::getMillisecondCounterHiRes() + timeoutMs * 2.0;
    while (!in.isExhausted() && (int)out.getDataSize() < maxBytes) {
        if (cancelled && cancelled()) return false;
        char buf[8192];
        const int n = in.read(buf, (int)sizeof(buf));
        if (n <= 0) break;
        out.write(buf, (size_t)n);
        if (juce::Time::getMillisecondCounterHiRes() > until) return false;
    }
    if (in.isError()) return false;
    data = out.getMemoryBlock();
    return true;
}

bool httpGet(const juce::String& url, juce::String& body, int& status, int timeoutMs, const Cancelled& cancelled, int maxBytes) {
    juce::MemoryBlock mb;
    body.clear();
    if (!httpGetData(url, mb, status, timeoutMs, cancelled, maxBytes)) return false;
    body = mb.toString();
    return true;
}

static juce::String header(const juce::StringPairArray& h, const char* name) {
    for (auto& k : h.getAllKeys())
        if (k.equalsIgnoreCase(name)) return h[k].trim();
    return {};
}

juce::String stampFrom(const juce::StringPairArray& headers, juce::int64 size) {
    // ETag first (it changes with the file), then the last change; the size only when there's nothing else
    juce::String etag = header(headers, "ETag"), mod = header(headers, "Last-Modified");
    if (etag.startsWith("W/")) etag = etag.substring(2);
    etag = etag.unquoted();
    juce::StringArray parts;
    if (etag.isNotEmpty()) parts.add("etag:" + etag.substring(0, 120));
    if (mod.isNotEmpty()) parts.add("mod:" + mod.substring(0, 60));
    if (size > 0) parts.add("size:" + juce::String(size));
    if (etag.isEmpty() && mod.isEmpty() && size <= 0) return {};
    return parts.joinIntoString(" ");
}

Probe probe(const juce::String& url, int timeoutMs, const Cancelled& cancelled) {
    Probe p;
    if (!allowed(url)) { p.error = "not a usable link"; return p; }
    // HEAD: the headers only. Some servers don't answer HEAD - then a GET that is closed right after the headers.
    for (int attempt = 0; attempt < 2; attempt++) {
        if (cancelled && cancelled()) { p.error = "cancelled"; return p; }
        juce::WebInputStream in(juce::URL(url), false);
        in.withExtraHeaders(userAgent()).withConnectionTimeout(timeoutMs).withNumRedirectsToFollow(8);
        if (attempt == 0) in.withCustomRequestCommand("HEAD");
        if (!in.connect(nullptr)) { p.error = "no connection"; continue; }
        p.status = in.getStatusCode();
        if (p.status != 200) { p.error = "the server answered " + juce::String(p.status); continue; }
        const auto h = in.getResponseHeaders();
        p.size = in.getTotalLength();
        const juce::String type = header(h, "Content-Type").toLowerCase();
        if (type.startsWith("text/html")) { p.error = "the link opens a web page, not a file"; p.ok = false; return p; }
        p.stamp = stampFrom(h, p.size);
        p.modified = httpDate(header(h, "Last-Modified"));
        p.ok = true;
        p.error.clear();
        return p;
    }
    return p;
}

bool download(const juce::String& url, const juce::File& target, const std::function<void(double)>& progress,
              const Cancelled& cancelled, juce::String& error, juce::String* stamp) {
    const juce::File part = target.getSiblingFile(target.getFileName() + ".part");
    error = "no connection";
    if (!allowed(url)) { error = "not a usable link"; return false; }
    if (!target.getParentDirectory().createDirectory()) { error = "the folder can't be written"; return false; }
    part.deleteFile();
    juce::int64 total = -1, done = 0;
    bool whole = false;
    {
        juce::WebInputStream in(juce::URL(url), false);
        in.withExtraHeaders(userAgent())
          .withConnectionTimeout(30000)      // also: gives up when nothing arrives for 30 s
          .withNumRedirectsToFollow(8);      // vendors and GitHub hand files out from other hosts
        if (!(cancelled && cancelled()) && in.connect(nullptr)) {
            const int code = in.getStatusCode();
            const auto h = in.getResponseHeaders();
            if (code != 200) error = "the server answered " + juce::String(code);
            else if (header(h, "Content-Type").toLowerCase().startsWith("text/html")) error = "the link opens a web page, not a file";
            else if (auto out = part.createOutputStream(0x10000)) {
                total = in.getTotalLength();
                if (stamp != nullptr) *stamp = stampFrom(h, total);
                juce::HeapBlock<char> buf(0x10000);
                error = "the connection broke off";
                while (!in.isExhausted() && !in.isError()) {
                    if (cancelled && cancelled()) break;
                    const int n = in.read(buf.get(), 0x10000);
                    if (n <= 0) break;
                    if (!out->write(buf.get(), (size_t)n)) { error = "the disk is full or the folder can't be written"; done = -1; break; }
                    done += n;
                    if (progress) progress(total > 0 ? juce::jlimit(0.0, 1.0, (double)done / (double)total) : -1.0);
                    if (total > 0 && done >= total) break;
                }
                out->flush();
                out.reset();
                // whole: exactly as long as the server said (without a length: anything that arrived without an error)
                whole = done > 0 && !in.isError() && (total > 0 ? done == total && part.getSize() == total : true);
            } else error = "the folder can't be written";
        }
    }
    if (cancelled && cancelled()) { part.deleteFile(); error = "cancelled"; return false; }
    if (!whole) { part.deleteFile(); return false; }
    target.deleteFile();
    if (!part.moveFileTo(target)) { part.deleteFile(); error = "the file can't be saved"; return false; }
    error.clear();
    return true;
}

} // namespace ada

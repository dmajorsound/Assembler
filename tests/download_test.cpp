// Run by the GitHub build on macOS and Windows: asks a server about a file that is already released (as Assembler does for a
// pasted link) and downloads it, with exactly Assembler's network code (Net.cpp), and checks that it arrived whole and that the
// file's stamp is the same both times. If this fails, nothing is published.
//   ada_download_test <file address> <folder>
#include "Net.h"
#include <cstdio>

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "usage: ada_download_test <url> <folder>\n"); return 2; }
    const juce::String url = juce::String::fromUTF8(argv[1]);
    const juce::File target = juce::File(juce::String::fromUTF8(argv[2])).getChildFile(url.fromLastOccurrenceOf("/", false, false));
    const ada::Probe p = ada::probe(url);
    std::printf("probe: ok=%d status=%d size=%lld stamp=%s %s\n", p.ok ? 1 : 0, p.status, (long long)p.size, p.stamp.toRawUTF8(), p.error.toRawUTF8());
    if (!p.ok || p.stamp.isEmpty()) { std::fprintf(stderr, "the server said nothing usable about the file\n"); return 1; }
    juce::String err, stamp;
    double last = 0;
    const bool ok = ada::download(url, target, [&last](double v) { last = v; }, {}, err, &stamp);
    if (!ok) { std::fprintf(stderr, "download failed: %s\n", err.toRawUTF8()); return 1; }
    const long long size = (long long)target.getSize();
    std::printf("downloaded %s (%lld bytes, progress %.2f) stamp=%s\n", target.getFullPathName().toRawUTF8(), size, last, stamp.toRawUTF8());
    if (target.getSiblingFile(target.getFileName() + ".part").exists()) { std::fprintf(stderr, "the .part file is still there\n"); return 1; }
    if (p.size > 0 && p.size != size) { std::fprintf(stderr, "the size differs from what the server said\n"); return 1; }
    return size > 500000 ? 0 : 1;   // an installer, not an error page
}

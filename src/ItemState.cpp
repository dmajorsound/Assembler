// See ItemState.h.
#include "ItemState.h"
#include "Draw.h"
#include "Util.h"

namespace ada {

juce::Colour ItemState::colour(const Palette& p) const {
    switch (tone) {
        case action:  return p.accent;
        case good:    return p.green;
        case problem: return p.redText;
        default:      return p.sub;
    }
}

static juce::String newestShown(const ItemDef& it, const Remote* r) {
    if (it.isFiles()) return "r" + juce::String(it.rev);
    if (r != nullptr && r->state == 1 && r->version.isNotEmpty()) return shownVersion(r->version);
    if (it.source == "url" && it.detect == "manual" && it.version.isNotEmpty()) return shownVersion(it.version);
    return it.isWatchedLink() ? juce::String() : kDash;
}

static bool downloadable(const ItemDef& it, const Remote* r) {
    if (it.isFiles()) return r == nullptr || r->state != 2;
    if (it.source == "url") return it.link.isNotEmpty() && !(r != nullptr && r->state == 2 && r->error.contains("web page"));
    return r != nullptr && r->state == 1 && r->asset.isNotEmpty();
}

static juce::String whyNot(const Remote* r) {
    if (r == nullptr || r->state == 0) return "Checking" + kEllipsis;
    if (r->error.contains("web page")) return "Link is a web page";
    if (r->error == "no release") return "No release yet";
    if (r->error == "no installer for this system") return "Not for this system";
    if (r->error == "GitHub limit") return "GitHub busy, try later";
    return "No answer";
}

// The answer for something that is here: a newer one is out, it is the newest, or Assembler can't tell
enum class Compared { update, newest, unknown };

static Compared compare(const ItemDef& it, const Remote* r, const InstalledInfo& in) {
    const bool known = r != nullptr && r->state == 1;
    // both sides noted which file it is, and it is another one now
    const bool otherFile = known && r->stamp.isNotEmpty() && in.record.stamp.isNotEmpty() && r->stamp != in.record.stamp;
    if (it.isFiles()) return in.record.rev < it.rev || otherFile ? Compared::update : Compared::newest;

    // installed without Assembler (no record to compare with): up to date when it was put on this computer after
    // the newest file went online. (Older than that: Assembler can't tell, so it just says "Installed".)
    // (2026-12-13, PR #1. Never a false "Update": when in doubt it says "Installed".)
    const bool installedAfterOnline = known && in.since != juce::Time() && r->fileDate != juce::Time() && in.since >= r->fileDate;
    const Compared guess = installedAfterOnline ? Compared::newest : Compared::unknown;
    if (it.isWatchedLink()) {
        if (otherFile) return Compared::update;
        if (!in.record.exists) return guess;
        return known ? Compared::newest : Compared::unknown;
    }
    if (known && r->version.isNotEmpty() && in.version.isNotEmpty() && newer(r->version, in.version)) return Compared::update;
    // Why (2026-12-21, ReaPack wish): REAPER extensions remember which file they got ("platform darwin64"). When the Mac's
    // REAPER changed (Intel-only -> universal), the other file is needed: "Update". Only records with such a note count,
    // so SWS installed by older Assembler versions never shows a false "Update".
    if (otherFile && r->stamp.startsWith("platform ") && in.record.stamp.startsWith("platform ")) return Compared::update;
    if (it.source == "url" && it.version.isNotEmpty() && in.version.isNotEmpty() && newer(it.version, in.version)) return Compared::update;
    return in.version.isEmpty() ? guess : Compared::newest;
}

ItemState itemState(const ItemDef& it, const Remote* r, const InstalledInfo* in, bool looking) {
    ItemState s;
    s.top = newestShown(it, r);
    s.available = downloadable(it, r);
    if (!s.available) {
        s.status = whyNot(r);
        if (r != nullptr && r->state != 0 && r->error.contains("web page")) s.tone = ItemState::problem;
        return s;
    }
    if (looking || in == nullptr) { s.status = "Looking" + kEllipsis; return s; }
    if (!in->present) { s.status = "Not installed"; s.tone = ItemState::action; s.needed = true; return s; }

    const Compared c = compare(it, r, *in);
    if (c == Compared::update) { s.status = "Update"; s.tone = ItemState::problem; s.update = s.needed = true; return s; }
    // installed, but Assembler can't tell whether it is the newest: green as well (Bernd: everything that is there is green;
    // 2026-12-14, PR #8 - before, it was grey, e.g. Kilohearts)
    s.status = c == Compared::newest ? "Up to date" : "Installed";
    s.tone = ItemState::good;
    s.check = true;
    return s;
}

} // namespace ada

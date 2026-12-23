// See MainComponent.h: the hooks of the snapshot test (tests/snapshot.cpp) and the click test (tests/click_test.cpp).
#include "MainComponent.h"

namespace ada {

void MainComponent::setTestState(const Catalog::Snapshot& s, const std::map<juce::String, InstalledInfo>& inst, Mode m, Scope sc,
                                 const std::map<juce::String, ItemStatus>& run, const std::vector<juce::String>& queue, bool uninstall,
                                 const juce::String& query, const std::set<juce::String>& ticks) {
    testMode = true;
#if JUCE_LINUX
    if (std::getenv("ADA_TEST_UPDATE") != nullptr && !self) self = std::make_unique<SelfUpdate>();
#endif
    snap = s; installed = inst; detecting = false;
    licenses.pretendVault(s.manifest.vault);
    mode = m; scope = sc; runStatus = run; runQueue = queue; runUninstall = uninstall;
    if (!ticks.empty()) { ticked = ticks; rmTicked.insert(ticks.begin(), ticks.end()); }
    searchBox.setText(query, false);
    relayout();
}

void MainComponent::setTestLog(bool blink, bool handled, const juce::File& saved) {
    blinkOn = blink; logHandled = handled; savedLog = saved;
    logBlinks = seriousFailures(runStatus) > 0 ? 8 : 0;
    relayout();
}

void MainComponent::setTestHelp(int kind, const juce::String& pasted, int state, const juce::String& error) {
    showHelp(kind == 1 ? HelpLayer::license : HelpLayer::soundly);
    helpLayer->pretend(state >= 0 ? (HelpLayer::State)state : helpLayer->state(), pasted, error);
    if (state == HelpLayer::saved) setTestLicensed(true);   // saved: the button in the list is gone
}

std::vector<std::pair<int, juce::Rectangle<int>>> MainComponent::testHelpButtons() const {
    std::vector<std::pair<int, juce::Rectangle<int>>> r;
    if (helpLayer != nullptr) for (auto& b : helpLayer->buttons()) r.push_back({ b.id, b.r });
    return r;
}

juce::Point<int> MainComponent::testCard(const juce::String& id) const {
    for (auto& h : hits) if (h.kind == card && itemAt(h.index).id == id) return onScreen(h).getCentre();
    return { -1, -1 };
}

juce::Point<int> MainComponent::testTab(int i) const {
    for (auto& h : hits) if (h.kind == scopeBtn && h.index == i) return onScreen(h).getCentre();
    return { -1, -1 };
}

juce::StringArray MainComponent::testPicked() const {
    juce::StringArray r;
    for (auto i : picked()) r.add(itemAt(i).id);
    return r;
}

juce::StringArray MainComponent::testDeadHits() const {
    juce::StringArray bad;
    for (auto& h : hits) {
        const auto r = onScreen(h);
        // (what is scrolled out of view: nothing to click there now)
        if ((h.region == cardsPart && !mainRect().contains(r.getCentre())) || (h.region == sidePart && !sideList.contains(r.getCentre()))) continue;
        if (hitAt(r.getCentre()) != &h || !getLocalBounds().contains(r)) bad.add("kind " + juce::String((int)h.kind) + " index " + juce::String(h.index) + " at " + r.toString());
    }
    return bad;
}

} // namespace ada

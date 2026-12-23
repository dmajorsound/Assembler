// See HelpLayer.h.
#include "HelpLayer.h"

namespace ada {

static constexpr int CARD_W = 540, PAD_X = 32, BUTTON_H = 38;
static const juce::String kChecking = "Checking" + kDots;

HelpLayer::HelpLayer(Kind k, Licenses& l, const juce::Image& i) : kind(k), licenses(l), icon(i) {
    setWantsKeyboardFocus(true);
    keyBox.setBorder({});
    keyBox.onTextChange = [this] { if (problem.isNotEmpty()) show({}); };
    keyBox.onReturnKey = [this] { if (st == password) go(); };
    // Why (2026-12-22, found with the dead buttons): the text box swallows Esc, so keyPressed below never saw it
    keyBox.onEscapeKey = [this] { if (onClose) onClose(); };
    addChildComponent(keyBox);
    if (kind == license) setState(licenses.open() && licenses.values().reaper.isNotEmpty() ? ready : licenses.locked() ? password : paste);
    else setState(licenses.open() ? code : licenses.locked() ? password : moodle);
}

void HelpLayer::setState(State s) {
    st = s;
    const bool pasting = st == paste;
    keyBox.setMultiLine(pasting, true);
    keyBox.setReturnKeyStartsNewLine(pasting);
    keyBox.setScrollbarsShown(pasting);
    keyBox.setPasswordCharacter(st == password ? (juce::juce_wchar)0x2022 : 0);
    keyBox.setIndents(pasting ? 10 : 12, pasting ? 8 : 9);
    keyBox.clear();
    restyle();
    place();
    focusTextBox();
}

void HelpLayer::restyle() {
    const auto& L = Look::get();
    styleTextBox(keyBox, st == paste ? L.mono(12.0f) : L.sans(14.0f), st == paste ? "Paste your REAPER license key here" : "Assembler password");
    repaint();
}

void HelpLayer::pretend(State s, const juce::String& text, const juce::String& problemShown) {
    setState(s);
    keyBox.setText(text, false);
    show(problemShown);
}

// ---- the card ----------------------------------------------------------------------------------------------------------

struct HelpLayer::Pass {
    HelpLayer& h;
    juce::Graphics* g;             // nullptr: only measures
    const juce::Rectangle<int> r;  // the card
    const int x, w;                // the text: left edge and width
    int y;                         // how far down the card is laid out

    void steps(const Steps& list) { y += numberedSteps(g, list, x, y, w); }

    enum Style { quiet, solid, link };
    static int widthOf(const juce::String& label) { return (int)textW(Look::get().sans(13.0f, 700), label) + 48; }
    static int linkWidth(const juce::String& label) { return (int)textW(Look::get().sans(12.5f, 700), label) + 6; }

    void button(juce::Rectangle<int> b, const juce::String& label, Style style, int id) {
        if (g == nullptr) { h.btns.push_back({ b, id }); return; }
        const auto& L = Look::get();
        const auto& p = L.pal();
        const bool hov = h.hover == id;
        if (style == link) {   // text only
            g->setColour(hov ? p.ink : p.accent);
            g->setFont(L.sans(12.5f, 700));
            g->drawText(label, b, juce::Justification::centredLeft, false);
            return;
        }
        if (style == solid) {
            g->setColour(hov ? p.accent.darker(0.12f) : p.accent);
            g->fillRoundedRectangle(b.toFloat(), 9.0f);
            g->setColour(juce::Colours::white);
        } else {
            g->setColour(p.line); g->drawRoundedRectangle(b.toFloat().reduced(0.6f), 9.0f, 1.2f);
            g->setColour(p.ink.withMultipliedAlpha(hov ? 0.75f : 1.0f));
        }
        g->setFont(L.sans(13.0f, 700));
        g->drawText(label, b, juce::Justification::centred, false);
    }

    // the frame around the text field, and what went wrong below it
    void textBox(int height) {
        const auto& p = Look::get().pal();
        const juce::Rectangle<int> box(x, y, w, height);
        const bool bad = h.problem.isNotEmpty();
        if (g == nullptr) h.boxArea = box;
        else {
            g->setColour(bad ? p.redText : p.line);
            g->drawRoundedRectangle(box.toFloat().reduced(0.6f), 9.0f, bad ? 1.6f : 1.2f);
        }
        y += height + 8;
        if (bad) y += (int)para(g, h.problem, 12.5f, p.redText, (float)x, (float)y, (float)w) + 4;
    }

    // the buttons at the bottom right: [second] [first]
    void foot(const juce::String& first, int firstId, const juce::String& second = {}, int secondId = 0) {
        const int w1 = juce::jmax(widthOf(first), 96);
        button({ r.getRight() - PAD_X - w1, y, w1, BUTTON_H }, first, solid, firstId);
        if (second.isNotEmpty()) {
            const int w2 = widthOf(second);
            button({ r.getRight() - PAD_X - w1 - 10 - w2, y, w2, BUTTON_H }, second, quiet, secondId);
        }
        y += BUTTON_H + 26;
    }
};

// lays out (g == nullptr) or draws the card into r; returns its height
int HelpLayer::lay(juce::Graphics* g, juce::Rectangle<int> r) {
    if (g == nullptr) btns.clear();
    Pass c { *this, g, r, r.getX() + PAD_X, r.getWidth() - 2 * PAD_X, r.getY() + 28 };
    layHead(c);
    if (st == password) layPassword(c);
    else if (kind == soundly) laySoundly(c);
    else if (st == saved) laySaved(c);
    else if (st == ready) layReady(c);
    else layPaste(c);
    return c.y - r.getY();
}

void HelpLayer::layHead(Pass& c) const {
    const auto& L = Look::get();
    if (c.g != nullptr) {
        const bool renew = licenses.newOneWaiting();
        juce::String title = "Activate Soundly", sub = "Soundly takes the code in its own window.";
        if (kind == license && st == saved) { title = "REAPER is activated"; sub = "Your license is saved on this computer."; }
        else if (kind == license && renew) { title = "New REAPER license"; sub = "Your teacher put in the license" + licenses.year() + "."; }
        else if (kind == license) { title = "Activate REAPER"; sub = "Optional: only if REAPER still asks for a license."; }
        const juce::Rectangle<float> place((float)c.x, (float)c.y, 40, 40);
        if (icon.isValid()) drawThumb(*c.g, icon, place, 10.0f);
        else if (L.appIcon() != nullptr) L.appIcon()->drawWithin(*c.g, place, juce::RectanglePlacement::centred, 1.0f);
        drawCardHead(*c.g, title, sub, c.x, c.y, c.w);
        c.g->setColour(L.pal().line);
        c.g->fillRect(c.x, c.y + 40 + 18, c.w, 1);
    }
    c.y += 40 + 18 + 18;
}

void HelpLayer::laySaved(Pass& c) {
    c.steps({ { "Is REAPER open? Quit it and open it again", "REAPER reads the license when it starts." },
              { "REAPER doesn't ask for a license any more", "Your settings, projects and shortcuts stay as they are." } });
    c.y += 8;
    c.foot("OK", bGo);
}

void HelpLayer::layReady(Pass& c) {
    const bool renew = licenses.newOneWaiting();
    c.steps({ { renew ? "Click *Update license*" : "Click *Activate*",
                "Assembler puts the license" + licenses.year() + " where REAPER looks for it. Nothing else changes." },
              { "Restart REAPER if it is open", "REAPER reads the license when it starts." } });
    c.y += 8;
    c.foot(renew ? "Update license" : "Activate", bGo, "Cancel", bCancel);
}

void HelpLayer::layPassword(Pass& c) {
    if (kind == license)
        c.steps({ { "Type the Assembler password", "It is in your REAPER course on Moodle. You type it only once on this computer." },
                  { "Click *Activate*", "Assembler unlocks the license" + licenses.year() + " and saves it where REAPER looks for it." } });
    else
        c.steps({ { "Type the Assembler password", "It is in your Soundly course on Moodle. You type it only once on this computer." },
                  { "Click *Show my code*", "Assembler shows the Soundly code that is meant for you." } });
    c.y += 2;
    c.textBox(42);
    c.y += 12;
    if (kind == license) {
        const juce::String instead = "Paste a key instead";
        const int y = c.y;
        c.foot(busy ? kChecking : juce::String("Activate"), bGo, "Cancel", bCancel);
        c.button({ c.x, y, Pass::linkWidth(instead), BUTTON_H }, instead, Pass::link, bPaste);
    } else c.foot(busy ? kChecking : juce::String("Show my code"), bGo, "Close", bCancel);
}

// paste the key itself
void HelpLayer::layPaste(Pass& c) {
    c.steps({ { "Copy your license key", "From the mail you got with your own license, or from Moodle. Copy the whole key." },
              { "Paste it into the box and click *Activate*", "Assembler saves it where REAPER looks for it." } });
    c.y += 2;
    c.textBox(118);
    c.y += 4;
    c.y += (int)para(c.g, "Your key stays on this computer. Assembler sends it nowhere.", 12.0f, Look::get().pal().sub, (float)c.x, (float)c.y, (float)c.w) + 18;
    const juce::String file = "Choose file" + kDots, back = "Use the password";
    const int w = Pass::widthOf(file);
    c.button({ c.x, c.y, w, BUTTON_H }, file, Pass::quiet, bFile);
    if (licenses.locked()) c.button({ c.x + w + 16, c.y, Pass::linkWidth(back), BUTTON_H }, back, Pass::link, bBack);
    c.foot("Activate", bGo, "Cancel", bCancel);
}

// Soundly: the steps, then the code (or where to find it)
void HelpLayer::laySoundly(Pass& c) {
    const juce::String soundlyCode = licenses.values().soundly;
    const bool showCode = st == code && soundlyCode.isNotEmpty();
    c.steps({ { "Open *Soundly*", "Click *Open Soundly* below, or find it with your other apps." },
              { "Sign in with your Soundly account", "No account yet? Create a free one in the app." },
              { "Enter the activation code", showCode ? "Copy it here and paste it where Soundly asks for a code."
                                             : st == code ? "There is no Soundly code for you this year yet. Ask your teacher."
                                                          : "Your code is in your Soundly course on Moodle. Paste it where Soundly asks for a code." } });
    if (showCode) {
        c.y += 2;
        const int w = juce::jmax(Pass::widthOf("Copy code"), Pass::widthOf("Copied"));
        const juce::Rectangle<int> box(c.x, c.y, c.w, 52);
        if (c.g != nullptr) {
            const auto& L = Look::get();
            const auto& p = L.pal();
            c.g->setColour(p.line); c.g->drawRoundedRectangle(box.toFloat().reduced(0.6f), 9.0f, 1.2f);
            c.g->setColour(p.sub); c.g->setFont(L.sans(11.5f, 700));
            c.g->drawText(licenses.values().role == "teacher" ? "YOUR CODE (TEACHERS)" : "YOUR CODE", c.x + 16, c.y + 8, c.w - w - 40, 14, juce::Justification::centredLeft, false);
            c.g->setColour(p.ink); c.g->setFont(L.mono(15.0f));
            c.g->drawText(soundlyCode, c.x + 16, c.y + 22, c.w - w - 40, 22, juce::Justification::centredLeft, true);
        }
        c.button({ box.getRight() - 8 - w, c.y + 8, w, 36 }, copied ? "Copied" : "Copy code", Pass::quiet, bCopy);
        c.y += 52 + 12;
    }
    c.y += 12;
    c.foot("Open Soundly", bOpen, "Close", bCancel);
}

// Why (2026-12-22, bug: "Choose file", "Cancel" and "Activate" did nothing, Bernd on Windows; on the Mac it was the
// same): measuring the card fills btns with places counted from the window's top left corner. paint() measured
// again each time, so after the first drawing every click area lay away from its button. Now only place() measures,
// keeps the result in cardArea and then puts the click areas in the right place; paint() only draws.
void HelpLayer::place() {
    const int w = juce::jmin(CARD_W, getWidth() - 80);
    const int h = juce::jmin(lay(nullptr, { 0, 0, w, 2000 }), getHeight() - 40);
    cardArea = { (getWidth() - w) / 2, (getHeight() - h) / 2, w, h };
    boxArea = {};
    lay(nullptr, cardArea);   // (after measuring: this one says where the buttons and the text box really are)
    keyBox.setVisible(st == password || (kind == license && st == paste));
    keyBox.setBounds(boxArea.reduced(2));
}

void HelpLayer::paint(juce::Graphics& g) {
    drawCardOverWindow(g, cardArea);
    lay(&g, cardArea);
}

void HelpLayer::show(const juce::String& newProblem) {
    problem = newProblem;
    place();
    repaint();
}

// ---- mouse and keys ----------------------------------------------------------------------------------------------------

int HelpLayer::buttonAt(juce::Point<int> p) const {
    for (auto& b : btns) if (b.r.contains(p)) return b.id;
    return 0;
}

void HelpLayer::setHover(int id) {
    if (id == hover) return;
    for (auto& b : btns) if (b.id == id || b.id == hover) repaint(b.r);
    hover = id;
}

void HelpLayer::mouseMove(const juce::MouseEvent& e) {
    const int id = buttonAt(e.getPosition());
    setMouseCursor(id != 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    setHover(id);
}

void HelpLayer::mouseUp(const juce::MouseEvent& e) {
    if (!e.mouseWasClicked()) return;
    switch (buttonAt(e.getPosition())) {
        case bCancel: if (onClose) onClose(); return;
        case bGo: go(); return;
        case bFile: chooseFile(); return;
        case bPaste: problem.clear(); setState(paste); return;
        case bBack: problem.clear(); setState(password); return;
        case bCopy:
            juce::SystemClipboard::copyTextToClipboard(licenses.values().soundly);
            copied = true;
            show(problem);
            return;
        case bOpen: if (onOpenSoundly) onOpenSoundly(); return;
        default: return;
    }
}

bool HelpLayer::keyPressed(const juce::KeyPress& k) {
    if (k == juce::KeyPress::escapeKey && onClose) onClose();
    return true;
}

// ---- what the buttons do -------------------------------------------------------------------------------------------------

// the main button: OK / Activate / Update license / Show my code
void HelpLayer::go() {
    if (busy) return;
    if (st == saved) { if (onClose) onClose(); return; }
    if (st == ready) { useUnlocked(); return; }
    if (st == paste) { activatePasted(keyBox.getText()); return; }
    if (st != password) return;
    if (keyBox.getText().isEmpty()) { show("Please type the password first."); return; }
    // opening takes a moment on purpose (it makes guessing slow): in the background, the card says "Checking ..."
    busy = true;
    place();
    repaint();
    licenses.unlock(keyBox.getText(), [w = juce::Component::SafePointer<HelpLayer>(this)](bool ok) { if (w != nullptr) w->passwordTried(ok); });
}

void HelpLayer::passwordTried(bool ok) {
    busy = false;
    if (!ok) { show("This password doesn't fit. Please check it on Moodle (capital letters count)."); return; }
    if (kind == soundly) { setState(code); changed(); return; }
    if (licenses.values().reaper.isEmpty()) {
        setState(paste);
        show("There is no REAPER license for you this year yet. Paste a key, or ask your teacher.");
        return;
    }
    useUnlocked();
}

void HelpLayer::useUnlocked() {
    if (juce::String why; licenses.applyUnlocked(why)) { problem.clear(); setState(saved); changed(); }
    else show(why);
}

void HelpLayer::activatePasted(const juce::String& text) {
    const juce::String why = licenses.applyPasted(text);
    if (why.isNotEmpty()) { show(why); return; }
    problem.clear();
    setState(saved);
    changed();
}

// a reaper-license.rk the student saved from the mail: the same as pasting its text
void HelpLayer::chooseFile() {
    if (onChooseFile && onChooseFile()) return;
    chooser = std::make_unique<juce::FileChooser>("Choose your REAPER license file",
                                                  juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Downloads"), "*.rk;*.txt");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                         [w = juce::Component::SafePointer<HelpLayer>(this)](const juce::FileChooser& fc) {
        if (w != nullptr) w->fileChosen(fc.getResult());
    });
}

void HelpLayer::fileChosen(const juce::File& f) {
    if (!f.existsAsFile()) return;   // (the dialog was cancelled)
    if (f.getSize() > 64000) { show("This file is much bigger than a REAPER license file."); return; }
    keyBox.setText(f.loadFileAsString(), false);
    activatePasted(keyBox.getText());
}

} // namespace ada

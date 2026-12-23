#pragma once
// The help cards over the window: enter the REAPER license, activate Soundly with the class code.
// Rationale (2026-12-21, request): a card over the window in Assembler's own look, like the "Almost done" note, so it
// looks the same on macOS and Windows. Nobody has to use it: it only opens from the "Enter REAPER license" and
// "Activate Soundly" buttons, never by itself, so a student who already activated is never asked again.
// Rationale (2026-12-21, request, Bernd's decision): the license and the codes come locked in the manifest (Vault.h).
// The student types the Assembler password from Moodle once; Assembler keeps it on this computer, so next school
// year's license is offered with one click. Pasting the key itself stays possible (a link on the card), for a
// student with their own license or when Bernd hasn't put this year's license in yet.
#include "Draw.h"
#include "Licenses.h"

namespace ada {

class HelpLayer final : public juce::Component {
public:
    enum Kind { license, soundly };
    // license: password -> saved; ready (the saved password opened it) -> saved; paste -> saved
    // soundly: password -> code; code; moodle (no vault)
    enum State { password, saved, ready, paste, code, moodle };
    enum ButtonId { bCancel = 1, bGo, bFile, bCopy, bOpen, bPaste, bBack };
    struct Button { juce::Rectangle<int> r; int id; };

    HelpLayer(Kind k, Licenses& l, const juce::Image& icon);
    std::function<void()> onClose, onOpenSoundly;
    std::function<void()> onChange;              // a license was saved or the vault opened: the window behind changes
    std::function<bool()> onChooseFile;          // (the click test: true = no real dialog, please)

    State state() const { return st; }
    void setState(State s);
    void restyle();                              // light / dark changed
    void focusTextBox() { if (keyBox.isVisible()) keyBox.grabKeyboardFocus(); }
    void fileChosen(const juce::File& f);

    // (for the tests)
    const std::vector<Button>& buttons() const { return btns; }
    juce::Rectangle<int> card() const { return cardArea; }
    const juce::String& problemText() const { return problem; }
    void pretend(State s, const juce::String& text, const juce::String& problemShown);

    void paint(juce::Graphics& g) override;
    void resized() override { place(); }
    void mouseMove(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent&) override { setHover(0); }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override {}
    void mouseUp(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& k) override;

private:
    // One pass over the card, from top to bottom: with g it draws, without it only measures and notes where the buttons are
    struct Pass;
    int lay(juce::Graphics* g, juce::Rectangle<int> r);
    void layHead(Pass& c) const;
    void laySaved(Pass& c);
    void layReady(Pass& c);
    void layPassword(Pass& c);
    void layPaste(Pass& c);
    void laySoundly(Pass& c);

    void place();
    void show(const juce::String& newProblem);   // places and draws again with this problem ("" = none)
    void setHover(int id);
    int buttonAt(juce::Point<int> p) const;
    void go();
    void useUnlocked();
    void passwordTried(bool ok);
    void activatePasted(const juce::String& text);
    void chooseFile();
    void changed() { if (onChange) onChange(); }

    const Kind kind;
    Licenses& licenses;
    const juce::Image icon;
    State st = password;
    int hover = 0;
    bool copied = false, busy = false;
    juce::String problem;
    std::vector<Button> btns;
    juce::Rectangle<int> cardArea, boxArea;
    juce::TextEditor keyBox;
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace ada

#ifndef UI_NAMEPICKER_H
#define UI_NAMEPICKER_H

#ifdef PIRATES_MODERN

// Typing a name without a keyboard (docs/features/gamepad.md, "Name entry"): the screens that take a typed name
// (menu/NewGame.cpp's EnterPlayerName and EnterShipName) hold a TextEntryScope while they run and a NamePicker beside
// their own key handling.

// While one is alive the game is taking typed text. A key typed meanwhile does not make the keyboard the device in
// use (input/Input.cpp's message filter): an on-screen keyboard types with keys while the player holds the pad, and
// the prompts are to stay the pad's. On Linux SDL's text input is on for as long (platform/SdlHost.h, "Typed text").
// The rectangle is the field typed into, in HUD units.
class TextEntryScope {
public:
    TextEntryScope(int x, int y, int width, int height);
    ~TextEntryScope();

private:
    TextEntryScope(const TextEntryScope&);
    TextEntryScope& operator=(const TextEntryScope&);
};
bool IsTextEntryActive();

// A grid of the characters a name takes (the letters, the digits, the space: what the keyboard's path accepts), walked
// with the pad's arrows. It turns the pad's keys into the keys the entry screen already takes from the keyboard, so
// the screen's own rules (the characters, the longest name, the sounds) are the only ones: A on a character is that
// character typed, X (or the Delete cell) Backspace, Start (or the Done cell) Enter; B stays Escape, which clears the
// name. Y (or its cell) turns the letters' case over for the next one; without it a word starts with a capital and
// goes on in small letters.
//
// Shown while the pad is the device in use and the last thing the entry took was not a typed character: a name typed
// on a keyboard (a real one, or an on-screen one that sends keys) puts the grid away, and the pad's arrows, X or Y
// bring it back. While it is away the pad's A is Enter as it was before the grid existed.
class NamePicker {
public:
    NamePicker();
    bool IsShown() const;
    // Every input the entry reads (GetInput("Menu")), before the entry looks at it; the key the entry is to take
    // instead (0: none). name is the name as it stands.
    int HandleKey(int key, const char* name);
    // The grid in its dialog frame, centred on centreX with its top at top (HUD units); nothing while not shown.
    void Draw(const char* name, int centreX, int top);
    // The entry's legend (ui/PadLegend.h) as the picker stands.
    const char* GetLegend() const;
    // The frame's size, for the screen's layout.
    static int GetWidth();
    static int GetHeight();

private:
    bool IsUpperCase(const char* name) const;

    int m_row;
    int m_column;         // the column the player is in: a wide cell covers several
    bool m_bTyped;        // the last character came from a keyboard
    int m_caseFlipLength; // the name's length when Y turned the case over (-1: not turned)
};

#endif

#endif

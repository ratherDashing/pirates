#ifndef UI_PADGLYPHS_H
#define UI_PADGLYPHS_H

#ifdef PIRATES_MODERN

#include <NiColor.h>
#include <NiTexture.h>

#include "platform/Gamepad.h"

class FFont;
class FFontText;

// The pad's buttons in texts and on the controls page (docs/features/gamepad.md D28-D33). A text names a button with
// a tag in the game's markup, as the Xbox build's own strings do ("<A> SELL ALL"): <A> <B> <X> <Y> <LB> <RB> <LT> <RT>
// <LS> <RS> <L3> <R3> <DPAD> <DPADUP> <DPADDOWN> <DPADLEFT> <DPADRIGHT> <BACK> <START>. The names are the Xbox
// controller's by position (D8); the glyph drawn is the active pad family's (platform/Gamepad.h), at about 1.2 times
// the line's height, and takes a glyph's room in the line: MeasureText, WrapText and BuildFontText count it,
// DrawHudText draws it.
enum ePadButton {
    PADB_A = 0,        // the bottom face button
    PADB_B = 1,        // right
    PADB_X = 2,        // left
    PADB_Y = 3,        // top
    PADB_LB = 4,       // White
    PADB_RB = 5,       // Black
    PADB_LT = 6,
    PADB_RT = 7,
    PADB_LS = 8,       // the left stick moved
    PADB_RS = 9,
    PADB_L3 = 10,      // the left stick pressed
    PADB_R3 = 11,
    PADB_DPAD = 12,
    PADB_DPADUP = 13,
    PADB_DPADDOWN = 14,
    PADB_DPADLEFT = 15,
    PADB_DPADRIGHT = 16,
    PADB_BACK = 17,    // View, Create, Minus
    PADB_START = 18,   // Menu, Options, Plus
    PAD_BUTTON_COUNT = 19,
};

// The button whose tag starts text (at its '<'), its length in length; -1 when it is not one.
int ParsePadButtonTag(const char* text, unsigned int* length);
// The button's tag ("<A>").
const char* GetPadButtonTag(int button);
// The room a button's glyph takes in a line of the font, and the glyph's size, in the font's texture pixels.
float GetPadGlyphAdvance(const FFont* font);
float GetPadGlyphSize(const FFont* font);

// The glyph of the button for the active pad family (the button's label on that pad: on a Nintendo pad read by its
// labels, the game's A draws the pad's A), NULL when its picture is missing.
NiTexture* GetPadGlyphTexture(int button);
// The picture's name for the button in the active family ("a", "cross", "minus"): also its anchor on the controls
// page's controller picture.
const char* GetPadButtonArtName(int button);
// The family whose art is drawn: the active pad's (platform/Gamepad.h's eGamepadFamily), generic pads as Xbox.
enum ePadArtFamily {
    PAD_ART_Xbox = 0,
    PAD_ART_PlayStation = 1,
    PAD_ART_Nintendo = 2,
    PAD_ART_Deck = 3,   // the Steam Deck and Valve's Steam Controllers
    PAD_ART_FAMILY_COUNT = 4,
};
int GetPadArtFamily();
// "xbox", "ps", "nin" or "deck": the art's file prefix.
const char* GetPadArtPrefix();

// Draws the glyphs of the text that DrawHudText has just placed, over it, in its alpha (a black text, a shadow pass,
// draws them black).
void DrawFontTextPadGlyphs(FFontText* text, const NiColorA& colour);

// A quad in HUD units (y down; moved by the current HudAnchorScope as DrawHudQuad's are), drawn this frame over what
// was drawn before: the texture's (u0, v0)-(u1, v1) part (NULL: untextured) at the corners, given bottom left, bottom
// right, top left, top right. Mipmapped textures are filtered trilinearly.
void DrawHudQuadCorners(NiTexture* texture, const float x[4], const float y[4], float u0, float v0, float u1, float v1,
                        const NiColorA& colour);
// The rectangle (x, y, width, height) of the same.
void DrawHudRect(NiTexture* texture, float x, float y, float width, float height, float u0, float v0, float u1,
                 float v1, const NiColorA& colour);
// A line from (x0, y0) to (x1, y1), width wide.
void DrawHudLine(float x0, float y0, float x1, float y1, float width, const NiColorA& colour);
// A picture of pirates64_assets\pad\ (name without the extension), loaded with its mipmaps; NULL when missing.
NiTexture* LoadPadArt(const char* name);

// Whether the prompts name the pad's buttons: the controller is on and was the device used last.
bool UsePadPrompts();
// The prompt for the device in use: pad (with button tags) or keyboard.
inline const char* ChoosePrompt(const char* keyboard, const char* pad)
{
    // The pad's while its button was the last one used: a mouse move alone does not change them (platform/Gamepad.h).
    return ShowPadPrompts() ? pad : keyboard;
}

#endif

#endif

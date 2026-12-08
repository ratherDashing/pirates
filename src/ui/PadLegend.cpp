#include "ui/PadLegend.h"

#ifdef PIRATES_MODERN

#include <string.h>

#include <NiNode.h>

#include "game/GameGlobals.h"
#include "menu/PauseMenu.h"
#include "platform/Gamepad.h"
#include "render/HudDraw.h"
#include "render/Widescreen.h"
#include "ui/NamePicker.h"
#include "ui/PadGlyphs.h"

// The scopes' legends, outermost first.
static const int s_padLegendMaxDepth = 16;
static const int s_padLegendMaxLength = 192;
static char s_padLegends[s_padLegendMaxDepth][s_padLegendMaxLength];
static int s_padLegendDepth;

// The bar, in the 640 x 480 interface: right-aligned, its text's top at s_padLegendY, or at s_padLegendPauseMenuY
// over the pause menu's tabs (which take the bottom of the screen).
static const int s_padLegendRight = 622;
static const int s_padLegendY = 450;
static const int s_padLegendPauseMenuY = 404;
static const int s_padLegendPauseMenuRight = 596;
// Capitals of 12 pixels on an 800-pixel-high screen (the Steam Deck's), the least Valve asks for; at 72 they were 10.
static const int s_padLegendSize = 84;
// The pause menu's LB / RB over the ends of its tab bar, as the Xbox's banner had its tab buttons' glyphs (D37); the
// pages' legends leave them out.
static const int s_padLegendTabLeftX = 24;
static const int s_padLegendTabRightX = 616;
static const int s_padLegendTabY = 396;
static const int s_padLegendTabSize = 120;
static const unsigned int s_padLegendColour = 0xffffffff;
static const unsigned int s_padLegendShadow = 0xc0000000;

PadLegendScope::PadLegendScope(const char* legend)
{
    m_depth = s_padLegendDepth < s_padLegendMaxDepth ? s_padLegendDepth : -1;
    s_padLegendDepth++;
    Set(legend);
}

PadLegendScope::~PadLegendScope()
{
    s_padLegendDepth--;
}

void PadLegendScope::Set(const char* legend)
{
    if (m_depth < 0) {
        return;
    }
    if (legend == NULL) {
        legend = "";
    }
    strncpy(s_padLegends[m_depth], legend, s_padLegendMaxLength - 1);
    s_padLegends[m_depth][s_padLegendMaxLength - 1] = '\0';
}

static int s_padLegendHidden;
// What the legend draws, under the frame's HUD node: its own node, emptied and filled again each frame, so that a
// screen that keeps its HUD between frames does not keep a legend that has changed or gone, and a snapshot can be
// taken without it. Held by a reference never given back: a static smart pointer would release it at exit, after the
// engine has gone.
static NiNode* s_pPadLegendNode;

PadLegendHidden::PadLegendHidden()
{
    if (s_padLegendHidden++ == 0 && s_pPadLegendNode != NULL) {
        s_pPadLegendNode->SetAppCulled(true);
    }
}

PadLegendHidden::~PadLegendHidden()
{
    if (--s_padLegendHidden == 0 && s_pPadLegendNode != NULL) {
        s_pPadLegendNode->SetAppCulled(false);
    }
}

bool IsPadLegendShown()
{
    return s_padLegendHidden == 0 && s_padLegendDepth > 0 && s_padLegendDepth <= s_padLegendMaxDepth
        && s_padLegends[s_padLegendDepth - 1][0] != '\0' && ShowPadPrompts();
}

void DrawPadLegend()
{
    if (s_pPadLegendNode == NULL) {
        s_pPadLegendNode = new NiNode;
        s_pPadLegendNode->IncRefCount();
    }
    for (unsigned int i = 0; i < s_pPadLegendNode->GetArrayCount(); i++) {
        s_pPadLegendNode->DetachChildAt(i);
    }
    if (!IsPadLegendShown() || g_spInterfaceRoot == NULL) {
        return;
    }
    const char* legend = s_padLegends[s_padLegendDepth - 1];
    // DrawHudText attaches to the interface root's first child (the frame's HUD): the legend's node stands in for it
    // while the legend is drawn, then goes under it.
    NiAVObjectPtr spHud = g_spInterfaceRoot->DetachChildAt(0);
    g_spInterfaceRoot->AttachChild(s_pPadLegendNode, true);
    // Over the pause menu's tabs while they are shown (a message box over a page hides them, and a name typed from a
    // page, as the Fleet tab's rename, covers the whole screen).
    int y = s_padLegendY;
    int right = s_padLegendRight;
    bool tabs = g_pPauseMenu != NULL && g_pPauseMenu->m_open && g_pPauseMenu->m_widgets != NULL
        && !g_pPauseMenu->m_widgets->m_root->GetAppCulled() && !IsTextEntryActive();
    if (tabs) {
        // Left of the RB glyph at the bar's end.
        y = s_padLegendPauseMenuY;
        right = s_padLegendPauseMenuRight;
    }
    int savedShiftX = g_hudDrawShiftX;
    int savedShiftY = g_hudDrawShiftY;
    int savedSize = g_hudTextSize;
    g_hudDrawShiftX = 0;
    g_hudDrawShiftY = 0;
    if (tabs) {
        g_hudTextSize = s_padLegendTabSize;
        DrawHudText(NULL, "<LB>", s_padLegendTabLeftX, s_padLegendTabY, s_padLegendTabSize, s_padLegendColour,
                    HUD_ALIGN_CENTRED, -1, 0);
        g_hudTextSize = s_padLegendTabSize;
        DrawHudText(NULL, "<RB>", s_padLegendTabRightX, s_padLegendTabY, s_padLegendTabSize, s_padLegendColour,
                    HUD_ALIGN_CENTRED, -1, 0);
    }
    g_hudTextSize = s_padLegendSize;
    DrawHudText(NULL, legend, right + 1, y + 1, s_padLegendSize, s_padLegendShadow, HUD_ALIGN_RIGHT, -1, 0);
    g_hudTextSize = s_padLegendSize;
    DrawHudText(NULL, legend, right, y, s_padLegendSize, s_padLegendColour, HUD_ALIGN_RIGHT, -1, 0);
    g_hudDrawShiftX = savedShiftX;
    g_hudDrawShiftY = savedShiftY;
    g_hudTextSize = savedSize;
    g_spInterfaceRoot->DetachChildAt(0);
    g_spInterfaceRoot->AttachChild(spHud, true);
    static_cast<NiNode*>((NiAVObject*)spHud)->AttachChild(s_pPadLegendNode, true);
}

#endif

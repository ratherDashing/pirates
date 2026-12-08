#include "ui/ControlsPage.h"

#ifdef PIRATES_MODERN

#include <NiTexture.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "game/GameGlobals.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#include "platform/Gamepad.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/InterfaceTexture.h"
#include "render/Widescreen.h"
#include "ui/PadGlyphs.h"
#include "ui/PadLegend.h"

// What a button does in a scene: input/Input.cpp's pad map for the scene's input type and what the scene does with
// the key it gives (the Xbox's CONTROLLER_* lists for the wording). A label may run to a second line and name other
// buttons by their tags.
struct ControlsCallout {
    signed char button;
    const char* label;
};
static const int s_controlsMaxCallouts = 14;
struct ControlsScene {
    const char* title;
    ControlsCallout callouts[s_controlsMaxCallouts];
};
static const ControlsScene s_controlsScenes[CONTROLS_SCENE_COUNT] = {
    {"Sailing",
     {{PADB_LS, "Steer ship"},
      {PADB_DPAD, "Up: full sails\nDown: reefed sails\nLeft: pause"},
      {PADB_A, "Bombard nearest city\n<RT> + <A>: change view"},
      {PADB_X, "Attack nearby ship"},
      {PADB_Y, "Cycle flagship"},
      {PADB_BACK, "Map\nHeld, <LB> / <RB>: quick save / load"},
      {PADB_LB, "Personal status"},
      {PADB_RB, "Fleet"},
      {PADB_LT, "Zoom in"},
      {PADB_RT, "Zoom out"},
      {PADB_B, "Quests"},
      {PADB_R3, "Spyglass"},
      {PADB_L3, "Show / hide the keypad"},
      {PADB_START, "Menu"}}},
    {"On Land",
     {{PADB_LS, "Walk and turn"},
      {PADB_DPAD, "Left: pause"},
      {PADB_A, "Stop walking"},
      {PADB_Y, "Return to ship"},
      {PADB_BACK, "Map\nHeld, <LB> / <RB>: quick save / load"},
      {PADB_LB, "Personal status"},
      {PADB_RB, "Fleet"},
      {PADB_LT, "Zoom in"},
      {PADB_RT, "Zoom out"},
      {PADB_B, "Quests"},
      {PADB_R3, "Spyglass"},
      {PADB_L3, "Show / hide the keypad"},
      {PADB_START, "Menu"},
      {-1, NULL}}},
    {"Ship Battles",
     {{PADB_LS, "Steer ship"},
      {PADB_A, "Fire cannons"},
      {PADB_B, "Previous shot type"},
      {PADB_X, "Next shot type"},
      {PADB_Y, "Full / battle sails"},
      {PADB_DPAD, "Up: full sails\nDown: battle sails\nLeft: pause"},
      {PADB_RB, "Change view"},
      {PADB_LT, "Zoom in"},
      {PADB_RT, "Zoom out"},
      {PADB_L3, "Show / hide the keypad"},
      {PADB_START, "Menu"},
      {-1, NULL}}},
    {"Dueling",
     {{PADB_A, "Thrust\nUp: chop, down: slash"},
      {PADB_B, "Parry\nUp: jump, down: duck"},
      {PADB_X, "Taunt"},
      {PADB_LS, "Up / down with a button:\nhigh / low move"},
      {PADB_DPAD, "Up / down with a button:\nhigh / low move"},
      {PADB_START, "Menu"},
      {-1, NULL}}},
    {"Dancing",
     {{PADB_Y, "Step forward"},
      {PADB_A, "Step back"},
      {PADB_X, "Step left"},
      {PADB_B, "Step right"},
      {PADB_LT, "Turn right"},
      {PADB_RT, "Turn left"},
      {PADB_DPAD, "Steps, as the buttons"},
      {PADB_START, "Menu"},
      {-1, NULL}}},
    {"Land Battles",
     {{PADB_LS, "Point the move"},
      {PADB_A, "Move the way <LS> points"},
      {PADB_X, "Fire"},
      {PADB_Y, "Hold: end the unit's turn"},
      {PADB_B, "Retreat (asks first)"},
      {PADB_LB, "Next unit"},
      {PADB_RB, "Next target"},
      {PADB_LT, "Held: the keypad's other\norders, with <LS> + <A>"},
      {PADB_RT, "Held: <LS> + <A> turns\nthe unit where it stands"},
      {PADB_DPAD, "Up: close view\nDown: grid\nLeft: pause"},
      {PADB_RS, "Scroll the view"},
      {PADB_R3, "Centre on the unit"},
      {PADB_L3, "Show / hide the keypad"},
      {PADB_START, "Menu"}}},
    {"Sneaking",
     {{PADB_LS, "Walk, back away and turn"},
      {PADB_LT, "Hold to run"},
      {PADB_RT, "Hold to run"},
      {PADB_DPAD, "Left: pause"},
      {PADB_START, "Menu"},
      {-1, NULL}}},
};

// The layout, in HUD units (the 640 x 480 interface, which the page fills; black beside it): the controller picture
// (2048 x 1024) centred, the callouts' labels in a column on either side, ending (left) or starting (right) at the
// columns' inner edges, their first lines' middles as near their anchors' heights as they fit between the limits.
static const float s_controlsPictureWidth = 380.0f;
static const float s_controlsPictureTop = 150.0f;
static const float s_controlsPictureArtWidth = 2048.0f;
static const float s_controlsPictureArtHeight = 1024.0f;
static const float s_controlsLeftColumnEdge = 182.0f;
static const float s_controlsRightColumnEdge = 458.0f;
static const float s_controlsColumnTop = 62.0f;
static const float s_controlsColumnBottom = 425.0f;
static const float s_controlsLabelGap = 5.0f;
// Anchors in the picture's middle (from this fraction of its width to the same from its right) are labelled above
// it; the bottom of the lowest row there.
static const float s_controlsAboveFrom = 0.4f;
static const float s_controlsAboveRowBottom = 146.0f;
// A line runs from its anchor to this far short of its label.
static const float s_controlsLineClearance = 4.0f;
static const int s_controlsLabelSize = 62;
static const int s_controlsTitleSize = 100;
static const int s_controlsTitleY = 14;
static const int s_controlsFooterSize = 70;
static const int s_controlsFooterY = 446;
static const unsigned int s_controlsTextColour = 0xffffffff;
// The callouts: a cream line over a dark one a little wider (readable on the parchment and on the sea), widths in
// HUD units; a diamond on the anchor.
static const NiColorA s_controlsLineDark(0.08f, 0.05f, 0.02f, 0.75f);
static const NiColorA s_controlsLineLight(0.965f, 0.933f, 0.839f, 1.0f);
static const float s_controlsLineDarkWidth = 2.4f;
static const float s_controlsLineLightWidth = 1.0f;
static const float s_controlsDotDark = 3.2f;
static const float s_controlsDotLight = 1.9f;
// The part of the chart texture that is its 4:3 picture (pauseMenuBG.dds: 1024 x 768 in a 1024 square).
static const char s_controlsBackdrop[] = "pauseMenuBG.dds";
static const int s_controlsBackdropHeight = 768;

// A family's anchors (<prefix>_controller_anchors.json: {"name": [x, y], ...} in the picture's pixels).
static const int s_controlsMaxAnchors = 32;
struct ControlsAnchorSet {
    bool loaded;
    int count;
    char names[s_controlsMaxAnchors][16];
    float x[s_controlsMaxAnchors];
    float y[s_controlsMaxAnchors];
};
static ControlsAnchorSet s_controlsAnchors[PAD_ART_FAMILY_COUNT];
static bool s_bControlsPageUp;

static void LoadControlsAnchors(ControlsAnchorSet& set, const char* prefix)
{
    set.loaded = true;
    set.count = 0;
    char path[96];
    snprintf(path, sizeof(path), "pirates64_assets\\pad\\%s_controller_anchors.json", prefix);
    FILE* file = fopen(path, "rb");
    if (file == NULL) {
        return;
    }
    char text[4096];
    size_t length = fread(text, 1, sizeof(text) - 1, file);
    fclose(file);
    text[length] = '\0';
    const char* p = text;
    while (set.count < s_controlsMaxAnchors && (p = strchr(p, '"')) != NULL) {
        const char* nameEnd = strchr(p + 1, '"');
        const char* open = nameEnd != NULL ? strchr(nameEnd, '[') : NULL;
        if (open == NULL) {
            break;
        }
        size_t nameLength = nameEnd - p - 1;
        if (nameLength < sizeof(set.names[0])) {
            memcpy(set.names[set.count], p + 1, nameLength);
            set.names[set.count][nameLength] = '\0';
            char* end;
            set.x[set.count] = (float)strtod(open + 1, &end);
            const char* comma = strchr(end, ',');
            if (comma == NULL) {
                break;
            }
            set.y[set.count] = (float)strtod(comma + 1, &end);
            set.count++;
            p = end;
        } else {
            p = nameEnd + 1;
        }
    }
}

// The button's anchor in the active family's picture; false when it has none.
static bool GetControlsAnchor(int button, float* x, float* y)
{
    int family = GetPadArtFamily();
    ControlsAnchorSet& set = s_controlsAnchors[family];
    if (!set.loaded) {
        LoadControlsAnchors(set, GetPadArtPrefix());
    }
    const char* name = GetPadButtonArtName(button);
    for (int i = 0; i < set.count; i++) {
        if (strcmp(set.names[i], name) == 0) {
            *x = set.x[i];
            *y = set.y[i];
            return true;
        }
    }
    return false;
}

int GetControlsScene(const char* inputType)
{
    if (inputType == NULL) {
        return -1;
    }
    if (_stricmp(inputType, "Sail") == 0) {
        return (g_gameFlags & GF_InLandingParty) ? CTS_OnLand : CTS_Sailing;
    }
    static const struct {
        const char* inputType;
        int scene;
    } s_types[] = {
        {"Battle", CTS_ShipBattle}, {"Duel", CTS_Duel}, {"Dance", CTS_Dance}, {"Fight", CTS_LandBattle},
        {"Sneak", CTS_Sneak},
    };
    for (const auto& type : s_types) {
        if (_stricmp(inputType, type.inputType) == 0) {
            return type.scene;
        }
    }
    return -1;
}

// Where a callout's label goes: a column beside the picture, or above it for the buttons in its middle third (the
// pads' Back and Start, whose lines to a column would cross the face buttons or the sticks).
enum eControlsZone {
    CTZ_Left = 0,
    CTZ_Right = 1,
    CTZ_Above = 2,
    CONTROLS_ZONE_COUNT = 3,
};

struct ControlsLabel {
    int callout;
    int zone;         // eControlsZone
    bool rightOfLine; // the text starts at the line (else it ends there)
    float anchorX;    // HUD units
    float anchorY;
    float height;     // the label's lines
    float firstLine;  // its first line's height
    float top;
};

// Places one column's labels (sorted by their anchors' heights): each first line's middle at its anchor's height,
// pushed down below the one above, then up above the one below where the column's bottom is passed.
static void PlaceControlsColumn(ControlsLabel* labels, int count)
{
    for (int i = 1; i < count; i++) {
        for (int j = i; j > 0 && labels[j].anchorY < labels[j - 1].anchorY; j--) {
            ControlsLabel swap = labels[j];
            labels[j] = labels[j - 1];
            labels[j - 1] = swap;
        }
    }
    float below = s_controlsColumnTop;
    for (int i = 0; i < count; i++) {
        float top = labels[i].anchorY - labels[i].firstLine * 0.5f;
        labels[i].top = top > below ? top : below;
        below = labels[i].top + labels[i].height + s_controlsLabelGap;
    }
    float above = s_controlsColumnBottom;
    for (int i = count - 1; i >= 0; i--) {
        if (labels[i].top + labels[i].height > above) {
            labels[i].top = above - labels[i].height;
        }
        above = labels[i].top - s_controlsLabelGap;
    }
}

// The labels above the picture: beside the line rising from their anchor, left of it for an anchor left of the
// middle; a second one on the same side goes a row higher.
static void PlaceControlsAbove(ControlsLabel* labels, int count)
{
    float rowBottom[2] = {s_controlsAboveRowBottom, s_controlsAboveRowBottom};
    for (int i = 0; i < count; i++) {
        int side = labels[i].rightOfLine ? 1 : 0;
        labels[i].top = rowBottom[side] - labels[i].height;
        rowBottom[side] = labels[i].top - s_controlsLabelGap;
    }
}

static void DrawControlsDot(float x, float y, float radius, const NiColorA& colour)
{
    const float cornerX[4] = {x, x + radius, x - radius, x};
    const float cornerY[4] = {y + radius, y, y, y - radius};
    DrawHudQuadCorners(NULL, cornerX, cornerY, 0.0f, 0.0f, 1.0f, 1.0f, colour);
}

// Where the label's line ends, where its text starts (or ends, left of the line), and the height of both: its first
// line's middle.
static void GetControlsLineEnd(const ControlsLabel& label, float* lineX, float* textX, float* y)
{
    *y = label.top + label.firstLine * 0.5f;
    switch (label.zone) {
    case CTZ_Left:
        *textX = s_controlsLeftColumnEdge;
        *lineX = s_controlsLeftColumnEdge + s_controlsLineClearance;
        break;
    case CTZ_Right:
        *textX = s_controlsRightColumnEdge;
        *lineX = s_controlsRightColumnEdge - s_controlsLineClearance;
        break;
    default:
        *lineX = label.anchorX;
        *textX = label.rightOfLine ? label.anchorX + s_controlsLineClearance : label.anchorX - s_controlsLineClearance;
        break;
    }
}

static void DrawControlsPage(int scene)
{
    // black beside the 4:3 page, then the chart
    int screenX;
    int screenY;
    int screenWidth;
    int screenHeight;
    GetHudScreenRect(&screenX, &screenY, &screenWidth, &screenHeight);
    DrawHudRect(NULL, (float)screenX, (float)screenY, (float)screenWidth, (float)screenHeight, 0.0f, 0.0f, 1.0f, 1.0f,
                NiColorA(0.0f, 0.0f, 0.0f, 1.0f));
    int width = 0;
    int height = 0;
    NiTexture* backdrop = LoadInterfaceTexture(s_controlsBackdrop, 0, 0, &width, &height);
    const NiColorA white(1.0f, 1.0f, 1.0f, 1.0f);
    if (backdrop != NULL && height > 0) {
        DrawHudRect(backdrop, 0.0f, 0.0f, (float)g_hudWidth, (float)g_hudHeight, 0.0f, 0.0f, 1.0f,
                    (float)s_controlsBackdropHeight / height, white);
    }

    // the controller
    char name[32];
    snprintf(name, sizeof(name), "%s_controller", GetPadArtPrefix());
    NiTexture* picture = LoadPadArt(name);
    float pictureHeight = s_controlsPictureWidth * s_controlsPictureArtHeight / s_controlsPictureArtWidth;
    float pictureLeft = (g_hudWidth - s_controlsPictureWidth) * 0.5f;
    if (picture != NULL) {
        DrawHudRect(picture, pictureLeft, s_controlsPictureTop, s_controlsPictureWidth, pictureHeight, 0.0f, 0.0f,
                    1.0f, 1.0f, white);
    }

    // the callouts, placed zone by zone
    const ControlsScene& page = s_controlsScenes[scene];
    ControlsLabel zones[CONTROLS_ZONE_COUNT][s_controlsMaxCallouts];
    int counts[CONTROLS_ZONE_COUNT] = {0, 0, 0};
    for (int i = 0; i < s_controlsMaxCallouts && page.callouts[i].label != NULL; i++) {
        float anchorX;
        float anchorY;
        if (!GetControlsAnchor(page.callouts[i].button, &anchorX, &anchorY)) {
            continue;
        }
        ControlsLabel label;
        label.callout = i;
        float across = anchorX / s_controlsPictureArtWidth;
        label.rightOfLine = across >= 0.5f;
        if (across > s_controlsAboveFrom && across < 1.0f - s_controlsAboveFrom) {
            label.zone = CTZ_Above;
        } else {
            label.zone = label.rightOfLine ? CTZ_Right : CTZ_Left;
        }
        label.anchorX = pictureLeft + anchorX * s_controlsPictureWidth / s_controlsPictureArtWidth;
        label.anchorY = s_controlsPictureTop + anchorY * pictureHeight / s_controlsPictureArtHeight;
        g_hudTextSize = s_controlsLabelSize;
        label.height = GetHudTextHeight(NULL, page.callouts[i].label);
        g_hudTextSize = s_controlsLabelSize;
        label.firstLine = GetHudTextHeight(NULL, NULL);
        label.top = 0.0f;
        zones[label.zone][counts[label.zone]++] = label;
    }
    PlaceControlsColumn(zones[CTZ_Left], counts[CTZ_Left]);
    PlaceControlsColumn(zones[CTZ_Right], counts[CTZ_Right]);
    PlaceControlsAbove(zones[CTZ_Above], counts[CTZ_Above]);

    // the dark strokes under all the light ones, so that crossing lines read as two
    for (int pass = 0; pass < 2; pass++) {
        const NiColorA& colour = pass == 0 ? s_controlsLineDark : s_controlsLineLight;
        float lineWidth = pass == 0 ? s_controlsLineDarkWidth : s_controlsLineLightWidth;
        float dot = pass == 0 ? s_controlsDotDark : s_controlsDotLight;
        for (int zone = 0; zone < CONTROLS_ZONE_COUNT; zone++) {
            for (int i = 0; i < counts[zone]; i++) {
                const ControlsLabel& label = zones[zone][i];
                float lineX;
                float textX;
                float lineY;
                GetControlsLineEnd(label, &lineX, &textX, &lineY);
                DrawHudLine(label.anchorX, label.anchorY, lineX, lineY, lineWidth, colour);
                DrawControlsDot(label.anchorX, label.anchorY, dot, colour);
            }
        }
    }
    for (int zone = 0; zone < CONTROLS_ZONE_COUNT; zone++) {
        for (int i = 0; i < counts[zone]; i++) {
            const ControlsLabel& label = zones[zone][i];
            const ControlsCallout& callout = page.callouts[label.callout];
            float lineX;
            float textX;
            float lineY;
            GetControlsLineEnd(label, &lineX, &textX, &lineY);
            // the button's glyph on the first line, at the line's end
            char text[160];
            const char* tag = GetPadButtonTag(callout.button);
            const char* lineBreak = strchr(callout.label, '\n');
            int firstLength = lineBreak != NULL ? (int)(lineBreak - callout.label) : (int)strlen(callout.label);
            if (label.rightOfLine) {
                snprintf(text, sizeof(text), "%s %s", tag, callout.label);
            } else {
                snprintf(text, sizeof(text), "%.*s %s%s", firstLength, callout.label, tag,
                         lineBreak != NULL ? lineBreak : "");
            }
            g_hudTextSize = s_controlsLabelSize;
            DrawHudText(NULL, text, (int)textX, (int)label.top, s_controlsLabelSize, s_controlsTextColour,
                        label.rightOfLine ? HUD_ALIGN_LEFT : HUD_ALIGN_RIGHT, -1, 0);
        }
    }

    char title[64];
    snprintf(title, sizeof(title), "%s Controls", page.title);
    g_hudTextSize = s_controlsTitleSize;
    DrawHudText(g_fonts[MENU_FONT_TITLE], title, g_hudWidth / 2, s_controlsTitleY, s_controlsTitleSize,
                s_controlsTextColour, HUD_ALIGN_CENTRED, -1, 0);
    if (!ShowPadPrompts()) {
        g_hudTextSize = s_controlsFooterSize;
        DrawHudText(NULL, "Left / Right: other pages    Escape: Back", g_hudWidth / 2, s_controlsFooterY,
                    s_controlsFooterSize, s_controlsTextColour, HUD_ALIGN_CENTRED, -1, 0);
    }
}

// The scene played last, the page's first.
static int s_controlsLastScene = CTS_Sailing;

void NoteControlsScene(const char* inputType)
{
    int scene = GetControlsScene(inputType);
    if (scene >= 0) {
        s_controlsLastScene = scene;
    }
}

bool RunControlsPage()
{
    int scene = s_controlsLastScene;
    if (s_bControlsPageUp || g_spInterfaceRoot == NULL) {
        return false;
    }
    PadLegendScope legend("<LB> <RB> Other scenes   <B> Back");
    s_bControlsPageUp = true;
    // The page takes the text buffer and the click regions from whatever read the input; they are put back.
    static char s_controlsSavedText[sizeof(g_strBuffer)];
    static short s_controlsSavedRegions[5][CLICK_REGION_MAX];
    memcpy(s_controlsSavedText, g_strBuffer, sizeof(g_strBuffer));
    memcpy(s_controlsSavedRegions[0], g_clickRegionX0, sizeof(g_clickRegionX0));
    memcpy(s_controlsSavedRegions[1], g_clickRegionY0, sizeof(g_clickRegionY0));
    memcpy(s_controlsSavedRegions[2], g_clickRegionX1, sizeof(g_clickRegionX1));
    memcpy(s_controlsSavedRegions[3], g_clickRegionY1, sizeof(g_clickRegionY1));
    memcpy(s_controlsSavedRegions[4], g_clickRegionIds, sizeof(g_clickRegionIds));
    short regionCount = g_clickRegionCount;
    int textSize = g_hudTextSize;
    g_clickRegionCount = 0;
    FlushInput();
    // Opened from the options, whose rows and the pause menu's tabs are widgets drawn over the HUD.
    bool widgetsHidden = g_pPauseMenu != NULL && g_pPauseMenu->m_widgets != NULL
        && g_pPauseMenu->m_widgets->m_root->GetAppCulled();
    if (g_pPauseMenu != NULL && g_pPauseMenu->m_widgets != NULL) {
        SetPauseMenuWidgetsHidden(g_pPauseMenu, true);
    }
    for (;;) {
        DrawControlsPage(scene);
        int key = GetInput("Menu");
        if (key == '\x1b' || key == '\r' || g_clickButton != 0 || g_bQuitting) {
            break;
        }
        if (key == INPUT_KEY_GAMEPAD + GPAD_WHITE || key == INPUT_KEY_VIRTUAL + VK_LEFT) {
            scene = (scene + CONTROLS_SCENE_COUNT - 1) % CONTROLS_SCENE_COUNT;
            PlayMenuSound(MNS_Select);
        } else if (key == INPUT_KEY_GAMEPAD + GPAD_BLACK || key == INPUT_KEY_VIRTUAL + VK_RIGHT) {
            scene = (scene + 1) % CONTROLS_SCENE_COUNT;
            PlayMenuSound(MNS_Select);
        }
        RenderFrame(false, 0.0f, NULL);
        // The modern build paces frames at the present (render/FramePacing.h).
#ifndef PIRATES_MODERN
        Sleep(10);
#endif
    }
    FlushInput();
    if (g_pPauseMenu != NULL && g_pPauseMenu->m_widgets != NULL) {
        SetPauseMenuWidgetsHidden(g_pPauseMenu, widgetsHidden);
    }
    memcpy(g_strBuffer, s_controlsSavedText, sizeof(g_strBuffer));
    memcpy(g_clickRegionX0, s_controlsSavedRegions[0], sizeof(g_clickRegionX0));
    memcpy(g_clickRegionY0, s_controlsSavedRegions[1], sizeof(g_clickRegionY0));
    memcpy(g_clickRegionX1, s_controlsSavedRegions[2], sizeof(g_clickRegionX1));
    memcpy(g_clickRegionY1, s_controlsSavedRegions[3], sizeof(g_clickRegionY1));
    memcpy(g_clickRegionIds, s_controlsSavedRegions[4], sizeof(g_clickRegionIds));
    g_clickRegionCount = regionCount;
    g_hudTextSize = textSize;
    s_bControlsPageUp = false;
    return true;
}

#endif

#include "land/LandBattleSetup.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "audio/GameAudio.h"
#include "audio/AudioScripts.h"
#include "core/Angles.h"
#include "core/TextFormat.h"
#include "game/GameGlobals.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "land/LandBattleDraw.h"
#ifdef PIRATES_MODERN
#include "land/LandBattleLoop.h"
#include "platform/Gamepad.h"
#endif
#include "render/HudDraw.h"
#include "render/HudPanel.h"
#include "render/InterfaceTexture.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "render/Widescreen.h"
#include "ui/PadGlyphs.h"
#ifdef PIRATES_LINUX
#include "platform/SdlHost.h"
#endif
#ifdef PIRATES_MODERN
#include "ui/PadLegend.h"
#endif

static const unsigned int s_placementHighlightColour = 0xc0204080;
// The troop placement menu's click regions.
enum {
    PLACEMENT_CHANGE_START = 1,
    PLACEMENT_START_BATTLE = 2,
};
static const int s_placementStartCount = 3;
// Line of sight: a unit always sees within half a cell, within one and a half when holding, and never beyond ten
// cells (one less for a unit that is itself seen).
static const int s_landSightAlways = LAND_CELL_SIZE / 2;
static const int s_landSightHolding = LAND_CELL_SIZE * 3 / 2;
static const int s_landSightRange = 10 * LAND_CELL_SIZE;
// The world position of grid cell 0's corner, from the grid's origin cell, plus the half cell that rounds.
static const int s_landGridOffset = LAND_GRID_SIZE / 2 * LAND_CELL_SIZE + LAND_CELL_SIZE / 2;

#ifdef PIRATES_MODERN
static bool IsLandKeyHeld(int virtualKey, int trigger)
{
#ifdef PIRATES_LINUX
    if (SdlKeyState(virtualKey) != 0) {
#else
    if (GetAsyncKeyState(virtualKey) != 0) {
#endif
        return true;
    }
    return g_gamepads.pads[g_activeGamepadPort].channels[trigger].value != 0.0f;
}

bool IsLandCtrlHeld()
{
    return IsLandKeyHeld(VK_CONTROL, GPAD_RIGHT_TRIGGER);
}

bool IsLandShiftHeld()
{
    return IsLandKeyHeld(VK_SHIFT, GPAD_LEFT_TRIGGER);
}
#endif

void DrawLandModifierKeys()
{
    if (!g_bKeypadExpanded) {
        return;
    }
#ifdef PIRATES_MODERN
    // With the pad, the keypad is its own (DrawKeypad), whose line names the triggers that stand for Ctrl and Shift.
    if (ShowPadPrompts()) {
        return;
    }
#endif
#ifdef PIRATES_MODERN
    // HUD anchoring: the Ctrl / Shift keys sit on the keypad, so they move with it to the bottom right corner;
    // vanilla's are in the 640 x 480 layout.
    HudAnchorScope anchor(HUD_ANCHOR_RIGHT | HUD_ANCHOR_BOTTOM);
#endif
#ifdef PIRATES_LINUX
    bool ctrl = SdlKeyState(VK_CONTROL) != 0;
    bool shift = SdlKeyState(VK_SHIFT) != 0;
#else
    bool ctrl = GetAsyncKeyState(VK_CONTROL) != 0;
    bool shift = GetAsyncKeyState(VK_SHIFT) != 0;
#endif
    int width;
    int height;
    if (ctrl) {
        width = height = 128;
        NiTexture* texture = LoadInterfaceTexture("button_highlight.dds", 0, 0, &width, &height);
        DrawHudQuad(texture, 0, 0, width, height, g_hudWidth * 4 / 5 - 23, g_hudHeight * 2 / 3 + 4, 100, 32,
                 0xffffffff, 0);
        width = height = 64;
        texture = LoadInterfaceTexture("button_up.dds", 0, 0, &width, &height);
        DrawHudQuad(texture, 0, 0, width, height, g_hudWidth * 4 / 5 + 52, g_hudHeight * 2 / 3 + 12, 52, 16,
                 0xffffffff, 0);
    } else if (shift) {
        width = height = 128;
        NiTexture* texture = LoadInterfaceTexture("button_highlight.dds", 0, 0, &width, &height);
        DrawHudQuad(texture, 0, 0, width, height, g_hudWidth * 4 / 5 + 26, g_hudHeight * 2 / 3 + 4, 104, 32,
                 0xffffffff, 0);
        width = height = 64;
        texture = LoadInterfaceTexture("button_up.dds", 0, 0, &width, &height);
        DrawHudQuad(texture, 0, 0, width, height, g_hudWidth * 4 / 5 + 2, g_hudHeight * 2 / 3 + 12, 50, 16,
                 0xffffffff, 0);
    } else {
        width = height = 64;
        NiTexture* texture = LoadInterfaceTexture("button_up.dds", 0, 0, &width, &height);
        DrawHudQuad(texture, 0, 0, width, height, g_hudWidth * 4 / 5 + 2, g_hudHeight * 2 / 3 + 12, 50, 16,
                 0xffffffff, 0);
        width = height = 64;
        texture = LoadInterfaceTexture("button_up.dds", 0, 0, &width, &height);
        DrawHudQuad(texture, 0, 0, width, height, g_hudWidth * 4 / 5 + 52, g_hudHeight * 2 / 3 + 12, 52, 16,
                 0xffffffff, 0);
    }
    g_textFormatter.SetText("Ctrl");
    DrawHudText(NULL, g_strBuffer, g_hudWidth * 4 / 5 + 10, g_hudHeight * 2 / 3 + 14, 60, 0xffffffff,
                HUD_ALIGN_LEFT, -1, 0);
    g_textFormatter.SetText("Shift");
    DrawHudText(NULL, g_strBuffer, g_hudWidth * 4 / 5 + 60, g_hudHeight * 2 / 3 + 14, 60, 0xffffffff,
                HUD_ALIGN_LEFT, -1, 0);
}

void StartLandTurn(int side)
{
    g_landActiveSide = side;
    for (int i = 0; i < LAND_UNITS_PER_SIDE; i++) {
        LandUnit& unit = g_landUnits[side][i];
        unit.flags &= ~LUF_Done;
        unit.movesLeft = g_landUnitTypes[unit.type].moves;
        unit.stepCounter = 0;
        unit.destX = 0;
        unit.aiGoalX = 0;
        LandUnit& other = g_landUnits[1 - side][i];
        other.flags |= LUF_Done;
        other.movesLeft = 0;
        other.stepCounter = LAND_STEPS_DONE;
        other.destX = 0;
        other.aiGoalX = 0;
    }
    g_landSelectedUnit = LAND_NO_UNIT;
    g_landNextUnit = 0;
}

bool IsAnyLandUnitActing()
{
    for (int side = 0; side < LAND_SIDE_COUNT; side++) {
        for (int i = 0; i < LAND_UNITS_PER_SIDE; i++) {
            const LandUnit& unit = g_landUnits[side][i];
            if (unit.type != LUT_None && (unit.flags & (LUF_Firing | LUF_Charging | LUF_Engaged | LUF_Moving))
                && unit.panic < LAND_ROUTED) {
                return true;
            }
        }
    }
    return false;
}

int GetDirectionOfOffset(int dx, int dy)
{
#ifdef PIRATES_BUGFIX
    // There are eight directions; the original's ninth pass reads past the end of both tables.
    for (int dir = 0; dir < DIR_COUNT; dir++) {
#else
    for (int dir = 0; dir < 9; dir++) {
#endif
        if (g_dirToXOffset[dir] == dx && g_dirToYOffset[dir] == dy) {
            return dir;
        }
    }
    return LAND_NO_DIRECTION;
}

// The grid's origin cell is column / row 8; the half cell rounds to the nearest cell.
int LandGridX(int x)
{
    return (x - g_landGridOriginX * LAND_CELL_SIZE + s_landGridOffset) / LAND_CELL_SIZE % LAND_GRID_SIZE;
}

int LandGridY(int y)
{
    return (y - g_landGridOriginY * LAND_CELL_SIZE + s_landGridOffset) / LAND_CELL_SIZE % LAND_GRID_SIZE;
}

int GetLandTerrain(int x, int y)
{
    return g_landTerrain[LandGridX(x)][LandGridY(y)];
}

int GetLandTerrainAtCell(int gridX, int gridY)
{
    return g_landTerrain[gridX % LAND_GRID_SIZE][gridY % LAND_GRID_SIZE];
}

bool HasLineOfSight(int fromX, int fromY, int toX, int toY, int side, int index)
{
    int cellX = fromX + LAND_CELL_SIZE / 2 - (fromX + LAND_CELL_SIZE / 2) % LAND_CELL_SIZE;
    int cellY = fromY + LAND_CELL_SIZE / 2 - (fromY + LAND_CELL_SIZE / 2) % LAND_CELL_SIZE;
    int dx = toX - cellX;
    int dy = toY - cellY;
    int distance = GetRoughDistanceFromComponents(dx, dy);
    if (distance >= s_landSightAlways) {
        unsigned int flags = g_landUnits[side][index].flags;
        if (!(flags & LUF_Holding) || distance >= s_landSightHolding) {
            if (flags & LUF_Visible) {
                distance -= LAND_CELL_SIZE;
            }
            if (distance > s_landSightRange) {
                return false;
            }
            // Look along the line a quarter cell at a time, from three quarters of a cell out.
            int heading = GetHeadingFromVector(dx, dy);
            int quarters = distance * 4 / LAND_CELL_SIZE;
            for (int quarter = 3; quarter < quarters; quarter++) {
                int along = quarter * LAND_CELL_SIZE / 4;
                int y = SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, along) + cellY;
                int x = SafeGetAxisAlignedDistance(heading, along) + cellX;
                if (GetLandTerrain(x, y) == LT_Forest) {
                    return false;
                }
            }
        }
    }
    return true;
}

void GetFormationPosition(int type, bool playerSide, int heading, int centreX, int centreY, int figure, int* x,
                          int* y)
{
    int steps = 24;
    if (type == LUT_Cavalry) {
        steps = 18;
    } else if (type == LUT_Artillery) {
        steps = 12;
    }
    steps -= steps / 3;
    const LandFormationSlot& slot = g_landFormation[playerSide][figure];
    int ahead = slot.ahead * LAND_CELL_SIZE / steps;
    *x = SafeGetAxisAlignedDistance(heading, ahead) + centreX;
    int right = heading + ANGLE_QUARTER_TURN;
    int rowY = SafeGetAxisAlignedDistance(right, ahead) + centreY;
    *y = rowY;
    int across = slot.across * LAND_CELL_SIZE / steps;
    *x += SafeGetAxisAlignedDistance(right, across);
    *y = SafeGetAxisAlignedDistance(right + ANGLE_QUARTER_TURN, across) + rowY;
}

void AddLandUnit(int side, int type, int figures, int gridX, int gridY, int facing)
{
    if (type == LUT_Cavalry) {
        figures -= figures / 3;
    }
    int i;
    for (i = 0; i < LAND_UNITS_PER_SIDE; i++) {
        if (g_landUnits[side][i].figures == 0) {
            break;
        }
    }
    if (i == LAND_UNITS_PER_SIDE) {
        return;
    }
    LandUnit& unit = g_landUnits[side][i];
    memset(&unit, 0, sizeof(unit));
    unit.type = type;
    unit.gridX = gridX;
    unit.gridY = gridY;
    unit.x = unit.gridX * LAND_CELL_SIZE + g_landOriginX;
    unit.y = unit.gridY * LAND_CELL_SIZE + g_landOriginY;
    unit.facing = facing;
    unit.heading = DirectionToHeading(unit.facing);
    unit.liveFigures = figures;
    unit.figures = figures;
    unit.movesLeft = g_landUnitTypes[unit.type].moves;
    unit.target = LAND_NO_UNIT;
    unit.targetDistance = LAND_FAR;
    for (int f = 0; f < figures; f++) {
        int x;
        int y;
        GetFormationPosition(type, side == LAND_SIDE_PARTY, unit.heading, unit.x, unit.y, f, &x, &y);
        unit.figureX[f] = x;
        unit.figureY[f] = y;
        unit.figureHeading[f] = unit.heading;
        unit.figureAnim[f] = LFA_Stand;
    }
    if (side == LAND_SIDE_PARTY) {
        unit.destX = unit.figureX[0];
        unit.destY = unit.figureY[0];
    }
}

int FindLandUnitAt(int gridX, int gridY, int side)
{
    for (int s = 0; s < LAND_SIDE_COUNT; s++) {
        if (side == LAND_ANY_SIDE || side == s) {
            for (int i = 0; i < LAND_UNITS_PER_SIDE; i++) {
                const LandUnit& unit = g_landUnits[s][i];
                if (unit.figures != 0 && unit.panic < LAND_ROUTED && unit.gridX == gridX && unit.gridY == gridY) {
                    if (side != LAND_ANY_SIDE) {
                        return i;
                    }
                    return s * LAND_UNIT_ID_PER_SIDE + i;
                }
            }
        }
    }
    return LAND_NO_UNIT;
}

void PlaceLandTroops(int menPerFigure)
{
    int lastCursorX = -1;
    int lastCursorY = -1;
    int highlighted = -1;
    int startX[s_placementStartCount];
    int startY[s_placementStartCount];
    int key;

chooseStarts:
    // Three start locations near the left edge, apart from each other; the longer the search takes, the closer
    // together they may be.
    int starts = 0;
    int attempts = 0;
    do {
        int x;
        int y;
        do {
            x = rand() % 4 + 2;
            y = rand() % 12 + 2;
        } while (g_landTerrain[x][y] == LT_Blocked);
        attempts++;
        bool usable = g_landTerrain[x][y - 1] != LT_Blocked;
        for (int i = 0; i < starts; i++) {
            if (GetRoughDistanceFromComponents(x - startX[i], y - startY[i]) < 4 - attempts / 100) {
                usable = false;
            }
        }
        if (usable) {
            startX[starts] = x;
            startY[starts] = y;
            starts++;
        }
    } while (starts < s_placementStartCount);

    int crew = g_player.crew;
    int start = 0;
    g_landCameraX = 0;
    g_landCameraDistance = 16000;
    do {
        // The units go in rows around the start location, alternately above and below it, each in the first free
        // cell from there towards the left edge, until fewer than four figures' worth of men are left.
        memset(g_landUnits, 0, sizeof(g_landUnits));
        int remaining = crew;
        int baseX = startX[start];
        int baseY = startY[start];
        int n = 0;
        do {
            int x = baseX - (((n % 7 + 1) & 2) ? 1 : 0);
            int y = baseY + (n + 2) / 4 / ((n & 1) ? -1 : 1);
            for (; x > 0; x--) {
#ifdef PIRATES_BUGFIX
                // The original reads the terrain before it checks that the row is on the grid.
                if (x >= 0 && x < LAND_GRID_SIZE && y >= 0 && y < LAND_GRID_SIZE && g_landTerrain[x][y] != LT_Blocked
                    && FindLandUnitAt(x, y, LAND_SIDE_PARTY) == LAND_NO_UNIT) {
                    break;
                }
#else
                if (g_landTerrain[x][y] != LT_Blocked && FindLandUnitAt(x, y, LAND_SIDE_PARTY) == LAND_NO_UNIT && x >= 0
                    && x < LAND_GRID_SIZE && y >= 0 && y < LAND_GRID_SIZE) {
                    break;
                }
#endif
            }
            if (x > 0) {
                int figures = crew / 100 + 5;
                if (figures < 6) {
                    figures = 6;
                } else if (figures > LAND_FIGURES_PER_UNIT) {
                    figures = LAND_FIGURES_PER_UNIT;
                }
                if (figures > remaining / menPerFigure) {
                    figures = remaining / menPerFigure;
                }
                // Rows of gunmen and swordsmen by turns, facing the town.
                AddLandUnit(LAND_SIDE_PARTY, (n & 2) == 0 ? LUT_Gunmen : LUT_Swordsmen, figures, x, y, DIR_E);
                if (n == 0) {
                    g_cameraAimY = g_landUnits[0][0].destY;
                    g_cameraAimX = g_landUnits[0][0].destX + 2000;
                    g_gameFlags |= GF_CloseView;
                }
                remaining -= figures * menPerFigure;
            }
            if (++n > 1000) {
                goto chooseStarts;
            }
        } while (remaining / menPerFigure >= 4);
        if (g_landCameraX == 0) {
            g_landCameraX = g_cameraAimX;
            g_landCameraY = g_cameraAimY;
        }
        g_landUnits[0][0].type = LUT_Captain;
        g_landPlacingTroops = 1;

#ifdef PIRATES_MODERN
        PadLegendScope legend("<A> Select");
#endif
        do {
#ifdef PIRATES_MODERN
            StepLandFrameTicks();
            // The pad has no pointer: while it is the device in use the first line is highlighted, so A takes a line
            // that is shown (with none, Enter did nothing).
            if (highlighted == -1 && IsLastInputGamepad()) {
                highlighted = PLACEMENT_CHANGE_START;
            }
#endif
            DrawDialogFrame(g_hudWidth / 2, g_hudHeight / 4 - 16, g_hudWidth / 4, g_hudHeight / 24);
            g_clickRegionCount = 0;
            if (highlighted != -1) {
                DrawHudQuad(NULL, 0, 0, 0, 0, g_hudWidth / 4 + 8, (highlighted + 1) * 22 + g_hudHeight / 24,
                         g_hudWidth / 2 - 32, 24, s_placementHighlightColour, 0xa0);
            }
            g_textFormatter.SetText("Troop Placement");
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, g_hudHeight / 24 + 16, 100, 0xffffffff,
                        HUD_ALIGN_CENTRED, -1, 0);
            g_textFormatter.SetText("Change start location");
            DrawHudModel(&g_menuBulletModel, g_hudWidth / 4 + 24, g_hudHeight / 24 + 56, 12.0f, 0.0f);
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 4 + 36, g_hudHeight / 24 + 46, 80, 0xffffffff,
                        HUD_ALIGN_LEFT, -1, 0);
            int left = g_hudWidth / 4 + 8;
            int top = g_hudHeight / 24 + 44;
            AddClickRegion(PLACEMENT_CHANGE_START, left, top, g_hudWidth / 2 - 32 + left, top + 24);
            g_textFormatter.SetText("Start the battle!");
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 4 + 36, g_hudHeight / 24 + 68, 80, 0xffffffff,
                        HUD_ALIGN_LEFT, -1, 0);
            DrawHudModel(&g_menuBulletModel, g_hudWidth / 4 + 24, g_hudHeight / 24 + 78, 12.0f, 0.0f);
            left = g_hudWidth / 4 + 8;
            top = g_hudHeight / 24 + 66;
            AddClickRegion(PLACEMENT_START_BATTLE, left, top, g_hudWidth / 2 - 32 + left, top + 24);
            if (lastCursorX != g_cursorX || lastCursorY != g_cursorY) {
                lastCursorX = g_cursorX;
                lastCursorY = g_cursorY;
                int hit = HitTestClickRegions(g_cursorX, g_cursorY);
                if (hit != highlighted) {
                    if (hit != -1) {
                        QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
                    }
                    highlighted = hit;
                }
            }
            DrawLandBattle();
            key = GetInput("menu");
            if (key != 0) {
                if (key == '\r') {
                    key = INPUT_KEY_REGION + highlighted;
                }
                break;
            }
        } while (!g_bQuitting);

        switch (key) {
        case INPUT_KEY_VIRTUAL + VK_DOWN:
            if (highlighted == -1 || highlighted == PLACEMENT_START_BATTLE) {
                highlighted = PLACEMENT_CHANGE_START;
            } else {
                highlighted = PLACEMENT_START_BATTLE;
            }
            QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            break;
        case INPUT_KEY_VIRTUAL + VK_UP:
            if (highlighted == -1 || highlighted == PLACEMENT_CHANGE_START) {
                highlighted = PLACEMENT_START_BATTLE;
            } else {
                highlighted = PLACEMENT_CHANGE_START;
            }
            QueuePlayOrResume2D(&g_menuHighlightSound, S2D_Generic_IFMouseOver, -1, -1, -1, -1.0f, -1);
            break;
        case '\t':
        case INPUT_KEY_REGION + PLACEMENT_CHANGE_START:
            start = (start + 1) % s_placementStartCount;
            break;
        case VK_ESCAPE:
        case INPUT_KEY_REGION:
        case INPUT_KEY_REGION + PLACEMENT_START_BATTLE:
            QueuePlayOrResume2D(&g_menuSelectSound, S2D_Generic_IFButtonClick, -1, -1, -1, -1.0f, -1);
            goto done;
        }
    } while (!g_bQuitting);
done:
    g_landPlacingTroops = 0;
    g_gameFlags &= ~GF_CloseView;
}

int GetNearestLandUnitDistance(int side, int x, int y)
{
    float nearest = FLT_MAX;
    for (int s = 0; s < LAND_SIDE_COUNT; s++) {
        if (side == LAND_ANY_SIDE || side == s) {
            for (int i = 0; i < LAND_UNITS_PER_SIDE; i++) {
                const LandUnit& unit = g_landUnits[s][i];
                if (unit.figures != 0) {
                    float dx = (float)(x - unit.figureX[0]);
                    float dy = (float)(y - unit.figureY[0]);
                    float distance = dy * dy + dx * dx;
                    if (distance < nearest) {
                        nearest = distance;
                    }
                }
            }
        }
    }
    double whole;
    double fraction = modf(sqrt((double)nearest), &whole);
    if (fraction < 0.0) {
        return (int)(whole - (fraction < -0.5 ? 1 : 0));
    }
    return (int)(whole + (fraction > 0.5 ? 1 : 0));
}

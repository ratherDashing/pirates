#include "land/LandBattleLoop.h"

#include <limits.h>
#include <math.h>
#include <new>
#include <stdlib.h>
#include <string.h>

#include <NiAnimation.h>
#include <NiMain.h>

#include "audio/AudioManager.h"
#include "audio/AudioScripts.h"
#include "audio/AudioSystem.h"
#include "audio/GameAudio.h"
#include "audio/LandBattleSounds.h"
#include "core/FrameTime.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/Challenge.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "land/LandBattle.h"
#include "land/LandBattleCombat.h"
#include "land/LandBattleDraw.h"
#include "land/LandBattleGrid.h"
#include "land/LandBattleScene.h"
#include "land/LandBattleSetup.h"
#include "menu/PauseMenu.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/SceneModel.h"
#include "render/Water.h"
#include "render/Widescreen.h"
#include "sailing/SailingLoop.h"
#include "ui/FxWidgets.h"
#ifdef PIRATES_LINUX
#include "platform/SdlHost.h"
#endif
#ifdef PIRATES_MODERN
#include "platform/Gamepad.h"
#include "ui/MessageBox.h"
#endif

static const int s_landMessageFrames = 100;
#ifndef PIRATES_MODERN
static const int s_landFrameMs = 30;                  // the loop waits until a frame has taken this long
static const int s_landFrameSleepMs = 2;
#endif
static const int s_landOutcomeFrames = 1000;          // g_landBattleOutcome's size once the battle is over
static const int s_landScreenId = SCREEN_DRAW_ALL;
// The on-screen keypad's click regions as keys.
static const int s_landKeypadFirst = INPUT_KEY_REGION + KEYPAD_REGION_KEY;
static const int s_landKeypadLast = INPUT_KEY_REGION + KEYPAD_REGION_AREA;
// The path search's costs: a step, more into forest (more for cavalry, less for gunmen with a target), less uphill.
static const int s_landStepCost = 100;
static const int s_landForestCost = 100;
static const int s_landCavalryForestCost = 170;
static const int s_landGunmenForestSaving = 45;
static const int s_landHeightPerCost = 50;
// Shift held adds this to a key (but not to the keys that are letters typed with Shift).
static const int s_landKeyShift = 0x8000000;
static const int s_landScrollMs = 500;                // the mouse at a screen edge scrolls a cell in this time
static const int s_landScrollEdge = 2;                // in the interface's units from the edge

// A short message over the battlefield, word-wrapped for the message box.
static __forceinline void ShowLandMessage(const char* text)
{
    g_textFormatter.SetText(text);
    WordWrap(LAND_MESSAGE_LINE_LENGTH, 0);
    strcpy(g_landMessage, g_strBuffer);
    g_landMessageTimer = s_landMessageFrames;
}

#ifdef PIRATES_MODERN
static const float s_landPadScrollCells = 4.0f;       // the pad's right stick at full scrolls this many cells a second

// The pad's B: asks whether to retreat, over a still of the battle, as the game's other questions are asked (the
// pad's A and B and the d-pad answer it, or the mouse). No is selected first.
static bool ConfirmLandRetreat()
{
    g_pLandGround->HideLayers();
    int textSize = g_hudTextSize;
    short regionCount = g_clickRegionCount;
    g_clickRegionCount = 0;
    g_textFormatter.SetText("Sound the retreat and give up the battle?\n No, fight on.\n Yes, retreat.\n");
    g_hudTextSize = 100;
    int choice = ShowMessageBox(g_hudWidth / 4 + 16, g_hudHeight / 4 | 1, "snap", 0, MESSAGE_BOX_NO_TIMEOUT, NULL, NULL,
                                0, false, false);
    g_hudTextSize = textSize;
    g_clickRegionCount = regionCount;
    g_pLandGround->ShowLayers(true);
    return choice == 1;
}

double g_landTicks;
int g_landFrameTicks;
static double s_landTickFraction;  // what StepLandFrameTicks carries to the next frame

void StepLandFrameTicks()
{
    double whole;
    s_landTickFraction = modf(s_landTickFraction + FrameTicks(LAND_TICK_MS), &whole);
    g_landFrameTicks = (int)whole;
}
#endif

DuelOutcome RunLandBattle(int city)
{
#ifdef PIRATES_MODERN
    // Iron-man (game/Challenge.h): a window close during the battle is the original's. The replay of a loaded fight
    // takes a decided battle's result, and loses one a close cut short with all of the party's men.
    IronManScene ironManScene;
    {
        int result;
        int crew;
        int replay = ironManScene.Replay(&result, &crew);
        if (replay != IRP_Play) {
            if (replay == IRP_Lost) {
                result = 0;
                crew = 0;
                ironManScene.Result(result, crew, false);
            }
            DuelOutcome replayed;
            replayed.wonLost = (eDuelOutcome)result;
            replayed.playerCrew = crew;
            return replayed;
        }
        ironManScene.Started();
    }
#endif
    StartLandTurn(LAND_SIDE_PARTY);
    g_landBattleOutcome = 0;
    g_landFrame = 0;
#ifdef PIRATES_MODERN
    g_landTicks = 0.0;
#endif
    g_landCity = city;
    SetUpLandBattle(city);
    g_landBattleOutcome = 0;
#ifdef PIRATES_MODERN
    double lastFrameEndMs = GetElapsedTimeMs();
#endif
    do {
#ifdef PIRATES_MODERN
        StepLandFrameTicks();
#else
        int frameStart = GetElapsedTimeMs();
#endif
        g_landCombatActive = 0;
        if (!(g_gameFlags & GF_Paused)) {
            UpdateLandBattleSide(LAND_SIDE_PARTY);
            UpdateLandBattleSide(LAND_SIDE_DEFENDERS);
            g_landNewTurn = 0;
        }
        if ((g_landSelectedUnit == LAND_NO_UNIT ||
             (g_landActiveSide == LAND_SIDE_DEFENDERS && g_landUnits[1][g_landSelectedUnit].movesLeft == 0) ||
             g_landUnits[g_landActiveSide][g_landSelectedUnit].stepCounter == LAND_STEPS_DONE ||
             g_landUnits[g_landActiveSide][g_landSelectedUnit].panic >= LAND_ROUTED) &&
            g_landCombatActive == 0) {
            g_landNewTurn = 1;
            SelectNextLandUnit(false);
        }
        DrawLandBattle();
        if (g_landBattleOutcome > s_landOutcomeFrames) {
            g_textFormatter.SetText("The broken defenders scatter and run!\n");
            break;
        }
        if (g_landBattleOutcome < -s_landOutcomeFrames) {
            g_textFormatter.SetText("You LOSE!\n");
            break;
        }

        int key = GetInput("Fight");
        if (key >= s_landKeypadFirst && key <= s_landKeypadLast) {
            // The on-screen keypad's keys (7 8 9 / 4 5 6 / 1 2 3) are the number pad's.
            switch (key) {
                case s_landKeypadFirst + 0:
                    key = INPUT_KEY_VIRTUAL + VK_HOME;
                    break;
                case s_landKeypadFirst + 1:
                    key = INPUT_KEY_VIRTUAL + VK_UP;
                    break;
                case s_landKeypadFirst + 2:
                    key = INPUT_KEY_VIRTUAL + VK_PRIOR;
                    break;
                case s_landKeypadFirst + 3:
                    key = INPUT_KEY_VIRTUAL + VK_LEFT;
                    break;
                case s_landKeypadFirst + 4:
                    key = INPUT_KEY_VIRTUAL + VK_CLEAR;
                    break;
                case s_landKeypadFirst + 5:
                    key = INPUT_KEY_VIRTUAL + VK_RIGHT;
                    break;
                case s_landKeypadFirst + 6:
                    key = INPUT_KEY_VIRTUAL + VK_END;
                    break;
                case s_landKeypadFirst + 7:
                    key = INPUT_KEY_VIRTUAL + VK_DOWN;
                    break;
                case s_landKeypadFirst + 8:
                    key = INPUT_KEY_VIRTUAL + VK_NEXT;
                    break;
            }
            g_clickButton = CB_None;
        }
#ifdef PIRATES_MODERN
        // Shift, or the pad's LT held (land/LandBattleSetup.h). Of the pad's keys only the directions (A with the
        // stick) are shifted: its other buttons are their own keys with or without LT.
        if (IsLandShiftHeld() && !(WasRawInputFromGamepad() && key < INPUT_KEY_VIRTUAL) && key != 'P' && key != 'W'
            && key != 'Q' && key != '!' && key != 'T') {
#else
        if (GetAsyncKeyState(VK_SHIFT) != 0 && key != 'P' && key != 'W' && key != 'Q' && key != '!' && key != 'T') {
#endif
            key += s_landKeyShift;
        }

        int direction;
        if (!(g_gameFlags & GF_Paused) && g_landActiveSide == LAND_SIDE_PARTY && g_clickButton != CB_None) {
            int worldX;
            int worldY;
            int height;
            if (ScreenToWorld(g_clickX, g_clickY, &worldX, &worldY, &height)) {
                int previous = g_landSelectedUnit;
                int own = FindNearestLandUnit(LAND_SIDE_PARTY, worldX, worldY);
                int enemy = FindNearestLandUnit(LAND_SIDE_DEFENDERS, worldX, worldY);
                int gridX = LandGridX(worldX);
                int gridY = LandGridY(worldY);
                if (g_clickButton == CB_Left) {
                    // Left click: selects the party's unit in the cell.
                    if (g_landUnits[0][own].gridX == gridX && g_landUnits[0][own].gridY == gridY) {
                        if (g_landUnits[0][own].panic >= LAND_ROUTED) {
                            ShowLandMessage("That unit has been routed!\n");
                            g_landSelectedUnit = LAND_NO_UNIT;
                            ClearLandMoveSquares();
                        } else if (g_landUnits[0][own].flags & LUF_Done) {
                            ShowLandMessage("That unit has already moved this turn.\n");
                            ClearLandMoveSquares();
                        } else {
                            QueuePlaySound2D(S2D_LandBattle_UnitSelected, -1, -1, -1, NULL, -1.0f, -1);
                            g_landMessageTimer = LAND_NO_MESSAGE;
                            g_landSelectedUnit = own;
                            ClearLandMoveSquares();
                        }
                    } else {
                        if (g_landUnits[1][enemy].gridX == LandGridX(worldX) &&
                            g_landUnits[1][enemy].gridY == LandGridY(worldY) &&
                            g_landUnits[1][enemy].panic < LAND_ROUTED) {
                            ShowLandMessage("That is an enemy unit.\n");
                            g_landSelectedUnit = previous;
                        }
                        ClearLandMoveSquares();
                    }
                } else if (g_clickButton == CB_Right) {
                    // Right click: the hint about the party's unit in the cell (not with Ctrl), a step or charge into
                    // a cell next to the selected unit, else the target in the cell, or the hint about the enemy.
                    if (g_landUnits[0][own].gridX == gridX && g_landUnits[0][own].gridY == gridY &&
#ifdef PIRATES_LINUX
                        SdlKeyState(VK_CONTROL) == 0) {
#else
                        GetAsyncKeyState(VK_CONTROL) == 0) {
#endif
                        ShowLandUnitHint(g_landUnits[0][own].type, true);
                    } else {
                        if (g_landSelectedUnit != LAND_NO_UNIT) {
                            const LandUnit& selected = g_landUnits[g_landActiveSide][g_landSelectedUnit];
                            if (abs(selected.gridX - gridX) <= 1 && abs(selected.gridY - gridY) <= 1) {
                                direction = GetDirectionOfOffset(gridX - selected.gridX, gridY - selected.gridY);
                                goto order;
                            }
                        }
                        if (g_landUnits[1][enemy].gridX == gridX && g_landUnits[1][enemy].gridY == gridY) {
                            bool targeted = false;
                            if (g_landFireTargetCount != 0) {
                                for (int i = 0; i < g_landFireTargetCount; i++) {
                                    if (g_landFireTargets[i] == enemy) {
                                        key = 'f';
                                        targeted = true;
                                    }
                                }
                            }
                            if (!targeted) {
                                ShowLandUnitHint(g_landUnits[1][enemy].type, false);
                            }
                        }
                    }
                }
            }
        }

        switch (key) {
            case INPUT_KEY_VIRTUAL + VK_LEFT:
                direction = DIR_N;
                goto order;
            case INPUT_KEY_VIRTUAL + VK_HOME:
                direction = DIR_NE;
                goto order;
            case INPUT_KEY_VIRTUAL + VK_UP:
                direction = DIR_E;
                goto order;
            case INPUT_KEY_VIRTUAL + VK_PRIOR:
                direction = DIR_SE;
                goto order;
            case INPUT_KEY_VIRTUAL + VK_RIGHT:
                direction = DIR_S;
                goto order;
            case INPUT_KEY_VIRTUAL + VK_NEXT:
                direction = DIR_SW;
                goto order;
            case INPUT_KEY_VIRTUAL + VK_DOWN:
                direction = DIR_W;
                goto order;
            case INPUT_KEY_VIRTUAL + VK_END:
                direction = DIR_NW;
                goto order;
            case 'a':
                // Advance: a step the way the unit faces.
#ifdef PIRATES_BUGFIX
                // The original reads the unit before the test below, g_landUnits[0][-1] when none is selected.
                if (g_landSelectedUnit == LAND_NO_UNIT) {
                    break;
                }
#endif
                direction = g_landUnits[g_landActiveSide][g_landSelectedUnit].facing;
            order:
                if (!(g_gameFlags & GF_Paused) && g_landActiveSide == LAND_SIDE_PARTY
                    && g_landSelectedUnit != LAND_NO_UNIT &&
                    !IsAnyLandUnitActing()) {
                    OrderLandUnit(g_landPlayerSide, g_landSelectedUnit, direction);
                }
                break;
            case 'f':
            case INPUT_KEY_VIRTUAL + VK_CLEAR:
                if (!(g_gameFlags & GF_Paused) && g_landFireTargetCount != 0 && g_landActiveSide == LAND_SIDE_PARTY &&
                    g_landSelectedUnit != LAND_NO_UNIT && !IsAnyLandUnitActing()) {
                    OrderLandUnit(g_landPlayerSide, g_landSelectedUnit, LAND_ORDER_FIRE);
                }
                break;
            case '\t':
            case INPUT_KEY_VIRTUAL + VK_RIGHT + s_landKeyShift:
                // The next target to fire at.
                if (!(g_gameFlags & GF_Paused) && g_landActiveSide == LAND_SIDE_PARTY
                    && g_landSelectedUnit != LAND_NO_UNIT) {
                    int previousTarget = g_landFireTargetIndex;
                    g_landFireTargetIndex++;
                    if (g_landFireTargetIndex >= g_landFireTargetCount) {
                        g_landFireTargetIndex = 0;
                    }
                    if (previousTarget != g_landFireTargetIndex && g_landFireTargetCount > 1) {
                        QueuePlaySound2D(S2D_LandBattle_UnitSwitchTarget, -1, -1, -1, NULL, -1.0f, -1);
                    }
                }
                break;
            case VK_ESCAPE:
                g_pLandGround->HideLayers();
                g_pPauseMenu->Run(PMP_Options, false, false, true);
                g_pLandGround->ShowLayers(true);
                break;
            case ' ':
            case INPUT_KEY_VIRTUAL + VK_UP + s_landKeyShift:
                // Hold: the unit's turn ends where it stands; it rallies a little and watches all around.
                if (!(g_gameFlags & GF_Paused) && g_landActiveSide == LAND_SIDE_PARTY
                    && g_landSelectedUnit != LAND_NO_UNIT &&
                    !IsAnyLandUnitActing()) {
                    LandUnit& unit = g_landUnits[0][g_landSelectedUnit];
                    unit.movesLeft = 0;
                    unit.stepCounter = LAND_STEPS_DONE;
                    unit.flags |= LUF_Holding;
                    unit.panic -= unit.panic / 4;
                    unit.flags |= LUF_Done;
                    SelectNextLandUnit(true);
                }
                break;
            case 'P':
            case INPUT_KEY_VIRTUAL + VK_PAUSE:
                g_gameFlags ^= GF_Paused;
                if (g_gameFlags & GF_Paused) {
                    g_audioManager.Pause(true, true);
                } else {
                    g_audioManager.Resume(true);
                }
                break;
#ifdef PIRATES_MODERN
            case INPUT_KEY_GAMEPAD + GPAD_B:
                // The pad's retreat. B is a button pressed without thinking (it backs out of every menu), and the
                // retreat loses the battle: it asks first, with No selected.
                if (g_landBattleOutcome == 0 && ConfirmLandRetreat()) {
                    g_landBattleOutcome = -1;
                }
                break;
#endif
            case 'Q':
            case INPUT_KEY_VIRTUAL + VK_NEXT + s_landKeyShift:
                if (g_landBattleOutcome == 0) {
                    g_landBattleOutcome = -1;
                }
                break;
            case 'c':
            case INPUT_KEY_VIRTUAL + VK_CLEAR + s_landKeyShift:
                // Centres the camera on the selected unit.
                if (!(g_gameFlags & GF_Paused) && g_landActiveSide == LAND_SIDE_PARTY
                    && g_landSelectedUnit != LAND_NO_UNIT) {
                    g_cameraAimX = g_landUnits[0][g_landSelectedUnit].figureX[0];
                    g_cameraAimY = g_landUnits[0][g_landSelectedUnit].figureY[0];
                }
                break;
            case 'g':
            case INPUT_KEY_VIRTUAL + VK_LEFT + s_landKeyShift:
                g_landShowGrid = !g_landShowGrid;
                break;
            case 'h':
                g_bKeypadExpanded = !g_bKeypadExpanded;
                break;
            case INPUT_KEY_REGION + KEYPAD_REGION_MINIMIZE:
                g_bKeypadExpanded = 0;
                break;
            case INPUT_KEY_REGION + KEYPAD_REGION_MINIMIZED:
                g_bKeypadExpanded = 1;
                break;
            case 'n':
            case INPUT_KEY_VIRTUAL + VK_HOME + s_landKeyShift:
                // The next unit that can still act.
                if (!(g_gameFlags & GF_Paused) && g_landActiveSide == LAND_SIDE_PARTY && !IsAnyLandUnitActing()) {
                    for (int i = 0; i < LAND_UNITS_PER_SIDE; i++) {
                        g_landNextUnit = (g_landNextUnit + 1) % LAND_UNITS_PER_SIDE;
                        const LandUnit& unit = g_landUnits[0][g_landNextUnit];
                        if (!(unit.flags & LUF_Done) && unit.figures != 0 && unit.panic < LAND_ROUTED) {
                            QueuePlaySound2D(S2D_LandBattle_UnitSwitchTarget, -1, -1, -1, NULL, -1.0f, -1);
                            SelectNextLandUnit(true);
                            break;
                        }
                    }
                }
                break;
            case 'v':
            case INPUT_KEY_VIRTUAL + VK_PRIOR + s_landKeyShift:
                if (g_cameraAimX != -1) {
                    g_landCameraX = g_cameraAimX;
                    g_landCameraY = g_cameraAimY;
                }
                g_gameFlags ^= GF_CloseView;
                break;
        }

        if (!(g_gameFlags & GF_Paused)) {
            // The mouse at a screen edge scrolls the battlefield.
            g_landCameraMayRecentre = true;
#ifdef PIRATES_MODERN
            // Widescreen: the real screen's edges. The cursor is in HUD units and goes past 0..640 beside the
            // centred 4:3 box, so vanilla's 640 x 480 edges would scroll wherever the mouse is in a side strip.
            int screenLeft;
            int screenTop;
            int screenWidth;
            int screenHeight;
            GetHudScreenRect(&screenLeft, &screenTop, &screenWidth, &screenHeight);
            if (g_cursorX <= screenLeft + s_landScrollEdge) {
                g_landCameraY += g_landTimeStep * LAND_CELL_SIZE / s_landScrollMs;
                g_cameraAimX = -1;
                g_landCameraMayRecentre = false;
            }
            if (g_cursorX >= screenLeft + screenWidth - (s_landScrollEdge + 1)) {
                g_landCameraY += g_landTimeStep * -LAND_CELL_SIZE / s_landScrollMs;
                g_cameraAimX = -1;
                g_landCameraMayRecentre = false;
            }
            if (g_cursorY <= screenTop + s_landScrollEdge) {
                g_landCameraX += g_landTimeStep * LAND_CELL_SIZE / s_landScrollMs;
                g_cameraAimX = -1;
                g_landCameraMayRecentre = false;
            }
            if (g_cursorY >= screenTop + screenHeight - (s_landScrollEdge + 1)) {
#else
            if (g_cursorX <= s_landScrollEdge) {
                g_landCameraY += g_landTimeStep * LAND_CELL_SIZE / s_landScrollMs;
                g_cameraAimX = -1;
                g_landCameraMayRecentre = false;
            }
            if (g_cursorX >= g_hudWidth - (s_landScrollEdge + 1)) {
                g_landCameraY += g_landTimeStep * -LAND_CELL_SIZE / s_landScrollMs;
                g_cameraAimX = -1;
                g_landCameraMayRecentre = false;
            }
            if (g_cursorY <= s_landScrollEdge) {
                g_landCameraX += g_landTimeStep * LAND_CELL_SIZE / s_landScrollMs;
                g_cameraAimX = -1;
                g_landCameraMayRecentre = false;
            }
            if (g_cursorY >= g_hudHeight - (s_landScrollEdge + 1)) {
#endif
                g_landCameraX += g_landTimeStep * -LAND_CELL_SIZE / s_landScrollMs;
                g_cameraAimX = -1;
                g_landCameraMayRecentre = false;
            }
#ifdef PIRATES_MODERN
            // The pad's right stick scrolls the same way (right as the mouse at the right edge, up as at the top), by
            // how far it is pushed, s_landPadScrollCells cells a second at full; what is less than a unit is carried.
            float scrollRight = GetGamepadAnalogThumb(g_activeGamepadPort, GPAD_RIGHT_X);
            float scrollUp = GetGamepadAnalogThumb(g_activeGamepadPort, GPAD_RIGHT_Y);
            static float s_landPadScrollCarryX;
            static float s_landPadScrollCarryY;
            if (scrollRight != 0.0f || scrollUp != 0.0f) {
                float step = g_landTimeStep * (float)LAND_CELL_SIZE * s_landPadScrollCells / 1000.0f;
                s_landPadScrollCarryX += scrollUp * step;
                s_landPadScrollCarryY -= scrollRight * step;
                int moveX = (int)s_landPadScrollCarryX;
                int moveY = (int)s_landPadScrollCarryY;
                s_landPadScrollCarryX -= moveX;
                s_landPadScrollCarryY -= moveY;
                g_landCameraX += moveX;
                g_landCameraY += moveY;
                g_cameraAimX = -1;
                g_landCameraMayRecentre = false;
            } else {
                s_landPadScrollCarryX = 0.0f;
                s_landPadScrollCarryY = 0.0f;
            }
#endif
        }
        if (g_landCameraX < (g_landGridOriginX - LAND_GRID_SIZE / 2) * LAND_CELL_SIZE) {
            g_landCameraX = (g_landGridOriginX - LAND_GRID_SIZE / 2) * LAND_CELL_SIZE;
        } else if (g_landCameraX > (g_landGridOriginX + LAND_GRID_SIZE / 2) * LAND_CELL_SIZE) {
            g_landCameraX = (g_landGridOriginX + LAND_GRID_SIZE / 2) * LAND_CELL_SIZE;
        }
        if (g_landCameraY < (g_landGridOriginY - LAND_GRID_SIZE / 2) * LAND_CELL_SIZE) {
            g_landCameraY = (g_landGridOriginY - LAND_GRID_SIZE / 2) * LAND_CELL_SIZE;
        } else if (g_landCameraY > (g_landGridOriginY + LAND_GRID_SIZE / 2) * LAND_CELL_SIZE) {
            g_landCameraY = (g_landGridOriginY + LAND_GRID_SIZE / 2) * LAND_CELL_SIZE;
        }
        if (g_gameFlags & GF_DebugMode) {
            int worldX;
            int worldY;
            int height;
            if (ScreenToWorld(g_cursorX, g_cursorY, &worldX, &worldY, &height)) {
                g_textFormatter.SetText("Square (@NUM, @NUM)", LandGridX(worldX), LandGridY(worldY));
                DrawHudText(NULL, g_strBuffer, g_hudWidth / 4, g_hudHeight * 15 / 16, 100, -1,
                            HUD_ALIGN_CENTRED, -1, 0);
            }
        }
#ifdef PIRATES_MODERN
        // The frame's ticks (none while paused); no wait for the frame to take a tick, the frame rate is the video
        // settings' (render/FramePacing.h).
        g_landTicks += FrameTicks(LAND_TICK_MS);
        g_landFrame = (int)g_landTicks;
#else
        if (!(g_gameFlags & GF_Paused)) {
            g_landFrame++;
        }
        while ((int)GetElapsedTimeMs() - frameStart < s_landFrameMs) {
            Sleep(s_landFrameSleepMs);
        }
#endif
#ifdef PIRATES_MODERN
        // The whole ms since the last frame's end (the edge scroll's 2 units a ms): the whole ms of a monotonic clock
        // add up to its time, so none is lost to frames under a millisecond.
        double frameEndMs = GetElapsedTimeMs();
        g_landTimeStep = (int)frameEndMs - (int)lastFrameEndMs;
        lastFrameEndMs = frameEndMs;
#else
        g_landTimeStep = GetElapsedTimeMs() - frameStart;
#endif
    } while (!g_bQuitting);

    for (int type = 0; type < LUT_COUNT; type++) {
        if (type != LUT_Unused && g_landUnitModels[type][0] != NULL) {
            delete g_landUnitModels[type][0];
        }
        if (type == LUT_Swordsmen || type == LUT_Gunmen || type == LUT_Captain) {
            delete g_landUnitModels[type][1];
            delete g_landUnitModels[type][2];
            if (type == LUT_Captain) {
                delete g_landUnitModels[type][3];
                delete g_landUnitModels[type][4];
            }
        }
    }
    for (int v = 0; v < LAND_TREE_VARIANTS; v++) {
        for (int i = 0; i < LAND_TREE_FADE_STEPS; i++) {
            if (g_landTreeModels[v][i] != NULL) {
                delete g_landTreeModels[v][i];
                g_landTreeModels[v][i] = NULL;
            }
        }
    }
    delete g_landRockModels[0];
    delete g_landRockModels[1];
    delete g_landTownModel;
    delete g_landPirateFlagModel;
    delete g_landSpanishFlagModel;
    delete g_landTownFlagModel;
    delete g_landProjectedModel;
    for (int i = 0; i < LAND_UNITS_PER_SIDE; i++) {
        for (int f = 0; f < LAND_FIGURES_PER_UNIT; f++) {
            g_landFigureModels[0][i][f] = NULL;
            g_landFigureModels[1][i][f] = NULL;
        }
    }
    EndLandBattle();
#ifdef PIRATES_BUGFIX
    // DrawLandBattle lowers the sea from detail 3 to 2 for the battle and nothing put it back: the town menu restores
    // the sea's current detail, so the towns and clouds stayed out of the reflection until the options were touched.
    g_pWater->SetDetail(g_waterDetail);
#endif

    int men = 0;
    for (int i = 0; i < LAND_UNITS_PER_SIDE; i++) {
        if (g_landUnits[0][i].type != LUT_None) {
            men += g_landUnits[0][i].figures * g_landMenPerFigure;
        }
    }
    DuelOutcome outcome;
    outcome.wonLost = (eDuelOutcome)(g_landBattleOutcome > 0);
    outcome.playerCrew = men;
#ifdef PIRATES_MODERN
    ironManScene.Result(outcome.wonLost, men, false);
#endif
    return outcome;
}

// The path search's callbacks: a step may not enter rocks or a defender's cell; forest costs more (more for cavalry,
// less for gunmen with a target), high ground less.
static int CanLandPathStep(PathNode* from, PathNode* to, int event, void* userData, PathFinder* finder)
{
    if (g_landTerrain[to->x][to->y] == LT_Blocked) {
        return 0;
    }
    return FindLandUnitAt(to->x, to->y, LAND_SIDE_DEFENDERS) == LAND_NO_UNIT;
}

static int LandPathStepCost(PathNode* from, PathNode* to, int event, void* userData, PathFinder* finder)
{
    const LandUnit& unit = g_landUnits[g_landActiveSide][g_landSelectedUnit];
    int forestCost = unit.type == LUT_Cavalry ? s_landCavalryForestCost : s_landForestCost;
    if (unit.target != LAND_NO_UNIT && unit.type == LUT_Gunmen) {
        forestCost -= s_landGunmenForestSaving;
    }
    int cost = s_landStepCost - (unsigned short)g_landCellHeight[to->x][to->y] / s_landHeightPerCost;
#ifdef PIRATES_MODERN
    // Gameplay fix: the original tests the world's feature map at the grid cell (the world's top-left corner) for the
    // battle's forest value (no map feature is 1); the fix tests the battle's forest.
    if (IsFixEnabled(FIX_DefenderPathCost) ? g_landTerrain[to->x][to->y] == LT_Forest
                                           : g_featureMap[to->x * MAP_HEIGHT + to->y] == LT_Forest) {
#else
    if (g_featureMap[to->x * MAP_HEIGHT + to->y] == LT_Forest) {
#endif
        cost += forestCost;
    }
    return cost;
}

static int EstimateLandPath(int x0, int y0, int x1, int y1)
{
    return GetRoughDistanceFromComponents(x0 - x1, y0 - y1);
}

int GetLandPathDirection(int fromX, int fromY, int toX, int toY)
{
    PathFinder finder;
    if (toX == fromX && toY == fromY) {
        return LAND_NO_DIRECTION;
    }
    finder.Init(LAND_GRID_SIZE, LAND_GRID_SIZE, false, false, NULL, EstimateLandPath, LandPathStepCost,
                CanLandPathStep, NULL, NULL, NULL);
    if (!finder.FindPath(fromX, fromY, toX, toY, false, 0, false)) {
        return LAND_NO_DIRECTION;
    }
    // The found goal's parents lead back to the start: the first step is the node whose parent is the start.
    PathNode* step = finder.m_found;
    if (step->parent == NULL) {
        return LAND_NO_DIRECTION;
    }
    while (step->parent->parent != NULL) {
        step = step->parent;
    }
    return GetDirectionOfOffset(step->x - step->parent->x, step->y - step->parent->y);
}

void ShowLandUnitHint(int type, bool always)
{
    if (!always) {
        if (g_landHintsShown & (1 << type)) {
            return;
        }
        if (g_difficulty != 0) {
            return;
        }
        if (g_landPlacingTroops) {
            return;
        }
    }
    g_landHintsShown |= 1 << type;
    switch (type) {
        case LUT_Swordsmen:
            g_textFormatter.SetText("PIRATES: armed with cutlass and pistol. Fearsome at close quarters, vulnerable to "
                              "cavalry and muskets in the open.\n");
            break;
        case LUT_Gunmen:
            g_textFormatter.SetText("BUCCANEERS: armed with hunting muskets. Deadly at long range, vulnerable to close "
                              "quarter attack.\n");
            break;
        case LUT_Soldiers:
            g_textFormatter.SetText("@NATIONALITY INFANTRY: armed with crude military muskets. Effective in large "
                                    "numbers.\n",
                              g_cityStats[g_landCity].nation);
            break;
        case LUT_Cavalry:
            g_textFormatter.SetText("@NATIONALITY CAVALRY: Devastating against exposed infantry. Ineffective in "
                                    "woods.\n",
                              g_cityStats[g_landCity].nation);
            break;
        case LUT_Artillery:
            g_textFormatter.SetText("ARTILLERY: Long range firepower. Vulnerable to close attack.\n");
            break;
        case LUT_NativeArchers:
            g_textFormatter.SetText("Indian ARCHERS: Fast moving but with limited firepower.\n");
            break;
        case LUT_NativeScouts:
            g_textFormatter.SetText("Indian SCOUTS: Fast moving, effective at close range.\n");
            break;
        case LUT_Officers:
            g_textFormatter.SetText("@NATIONALITY GUARDS: Somewhat more effective than regular infantry.\n",
                              g_cityStats[g_landCity].nation);
            break;
        case LUT_Captain:
            g_textFormatter.SetText("Ship's OFFICERS: armed with cutlass and pistol. Skilled at close quarters combat, "
                              "vulnerable to cavalry and muskets in the open.\n");
            break;
        case LAND_HINT_GOAL_INDEX:
            g_textFormatter.SetText("Your goal is to defeat the enemy and reach the city gates.\n");
            break;
    }
    WordWrap(LAND_MESSAGE_LINE_LENGTH, 0);
    strcpy(g_landMessage, g_strBuffer);
    g_landMessageTimer = LAND_HINT_FRAMES;
}

void OpenLandBattleScene()
{
    StartLandBattleSounds();
    if (!GetAudioSystem().IsInitialised()) {
        OutputSoundRemarksF(RL_Info, "The audio manager has not been properly initialized yet", 0);
    } else {
        g_audioManager.PlayMusic(true, S2D_LandBattle_MusicIntro, -1, -1, -1, false, 0.0f, false, NULL, -1);
    }
    g_pLandGround = new LandGroundDecals;
    LoadKeypadModels(KPL_LandBattle);
    PushScreenState(g_screenId | s_landScreenId);
}

void CloseLandBattleScene()
{
    StopLandBattleSounds();
    if (g_pLandGround != NULL) {
        delete g_pLandGround;
        g_pLandGround = NULL;
    }
    PopScreenState();
}

// The gate check's callbacks: a step may go anywhere but into rocks.
static int IsLandStepOpen(PathNode* from, PathNode* to, int event, void* userData, PathFinder* finder)
{
    char cell = g_landTerrain[to->x][to->y];
    if (cell == LT_Blocked || cell == LT_BlockedBare) {
        return 0;
    }
    return 1;
}

// The rock cell that is nearest the cell (x, y) and the gate together; false when there is none.
static bool FindLandRockToClear(int x, int y, int* rockX, int* rockY)
{
    int best = INT_MAX;
    for (int cx = 0; cx < LAND_GRID_SIZE; cx++) {
        for (int cy = 0; cy < LAND_GRID_SIZE; cy++) {
            if (g_landTerrain[cx][cy] == LT_Blocked) {
                int distance = GetRoughDistanceFromComponents(cx - LAND_GATE_GRID_X, cy - LAND_GATE_GRID_Y) +
                               GetRoughDistanceFromComponents(cx - x, cy - y);
                if (distance < best) {
                    *rockX = cx;
                    *rockY = cy;
                    best = distance;
                }
            }
        }
    }
    return best < INT_MAX;
}

bool CheckLandPathsToGate(bool clear)
{
    PathFinder finder;
    finder.Init(LAND_GRID_SIZE, LAND_GRID_SIZE, false, false, NULL, EstimateLandPath, NULL, IsLandStepOpen, NULL,
                NULL, NULL);
    bool cutOff = false;
    for (int x = 0; x < LAND_GRID_SIZE; x++) {
        for (int y = 0; y < LAND_GRID_SIZE; y++) {
            if (g_landTerrain[x][y] == LT_Blocked || g_landTerrain[x][y] == LT_BlockedBare) {
                continue;
            }
            while (!finder.FindPath(x, y, LAND_GATE_GRID_X, LAND_GATE_GRID_Y, false, 0, false) || (cutOff && !clear)) {
                cutOff = true;
                if (!clear) {
                    break;
                }
                int rockX;
                int rockY;
                if (!FindLandRockToClear(x, y, &rockX, &rockY)) {
                    return true;
                }
                g_landTerrain[rockX][rockY] = rand() % 2 != 0 ? LT_Forest : LT_Open;
            }
        }
    }
    return cutOff;
}

#include "land/LandBattleDraw.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <NiMain.h>

#include "audio/LandBattleSounds.h"
#include "core/Angles.h"
#include "core/FrameTime.h"
#include "core/TextFormat.h"
#include "game/GameGlobals.h"
#include "game/ShipSpawn.h"
#include "land/LandBattleGrid.h"
#include "land/LandBattleLoop.h"
#include "land/LandBattleScene.h"
#include "land/LandBattleSetup.h"
#include "quest/TreasureMaps.h"
#include "render/CameraOrbit.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/HudPanel.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "render/Water.h"
#include "render/Widescreen.h"
#include "sailing/GameModels.h"
#include "sailing/SailingLoop.h"
#include "terrain/LandscapeConfig.h"
#include "ui/FFont.h"
#ifdef PIRATES_LINUX
#include "platform/SdlHost.h"
#endif

static const unsigned int s_landShade = 0x80000000;  // the half-transparent black behind the banners
static const int s_landBannerHeight = 24;
static const int s_landTargetSize = 45;              // the chosen target's marker blinks at s_landTargetSize + 15
static const int s_landMessageSize = 75;
static const unsigned int s_landWhite = 0xffffffff;
static const unsigned int s_landBlack = 0xff000000;
static const int s_landCameraMaxSpeed = 400;
static const int s_landCameraAcceleration = 10;
// The camera's distance from the party: further back in the close view (GF_CloseView), nearer during a charge.
static const int s_landCameraFar = 32000;
static const int s_landCameraNear = 20000;
static const int s_landCameraCharge = 10000;
static const int s_landCameraZoomAcceleration = 30;
static const int s_landCameraMaxZoomRate = 300;
// The selected unit's flag flies higher and larger.
static const int s_landFlagSelectedSize = 70;
static const int s_landFlagSelectedDrop = 400;
static const int s_landFlagConditions = 4;          // the flag textures, from tattered to whole
// DrawKeypad's dimmed keys (bit i: key i) and highlights: the fire key is the middle one (5), the next target the
// one right of it (6).
static const unsigned int s_landKeyFire = 1 << 4;
static const unsigned int s_landKeyNextTarget = 1 << 5;
static const unsigned int s_landAllHighlights = 0xffff0000;
#ifdef PIRATES_MODERN
// The camera's motion on the frame's time: g_landCameraSpeed and g_landCameraZoomRate with their fractions, and the
// fractions of a world unit it has moved.
static double s_landCameraSpeedExact;
static double s_landCameraCarryX;
static double s_landCameraCarryY;
static double s_landCameraZoomRateExact;
static double s_landCameraZoomCarry;
#endif

void DrawLandBattle()
{
    bool captainDrawn = false;
    if (g_waterDetail == 3) {
        g_pWater->SetDetail(2);
    }
    UpdateLandBattleSounds(g_landCameraX, g_landCameraY);
    g_pLandscapeManager->UpdateStreaming(g_landGridOriginX * LAND_CELL_SIZE, g_landGridOriginY * LAND_CELL_SIZE);
    LandGroundDecals* ground = g_pLandGround;
    NiTriStrips* grid = ground->m_layers[LGL_Grid];
    if (grid != NULL) {
        grid->SetAppCulled(!g_landShowGrid);
    }
    ground->m_layerHidden[LGL_Grid] = !g_landShowGrid;

    if (g_landBattleOutcome == 0) {
        if (g_landActiveSide == LAND_SIDE_PARTY) {
            g_textFormatter.SetText("Pirate Turn");
        } else {
            g_textFormatter.SetText("@NATIONALITY Turn",
                                    g_landNativeVillage ? NAT_Indian : g_cityStats[g_landCity].nation);
        }
        if (!g_landPlacingTroops) {
            int third = g_hudWidth / 3;
            if (third > s_landBannerHeight) {
                DrawDialogFrame(third, s_landBannerHeight, third, 10);
            } else {
                DrawHudQuad(NULL, 0, 0, 0, 0, third, 10, third, s_landBannerHeight, s_landShade, 0);
            }
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, 12, g_hudTextSize, s_landWhite,
                        HUD_ALIGN_CENTRED, -1, 0);
        }
    } else {
        g_textFormatter.SetText("@NUM", g_landBattleOutcome);
        if (g_landBattleOutcome <= 0) {
            g_textFormatter.SetText("The remnants of your crew withdraw from the battle.");
            g_cameraAimX = g_landUnits[0][0].figureX[0];
            g_cameraAimY = g_landUnits[0][0].figureY[0];
        } else if (g_landReachedGate) {
            g_textFormatter.SetText("You have reached the fort's gates!");
            g_cameraAimX = g_landGateX;
            g_cameraAimY = g_landGateY;
        } else {
            g_textFormatter.SetText("The broken defenders scatter and run!");
        }
        g_gameFlags |= GF_CloseView;
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, g_hudHeight / 2 - 8, g_hudTextSize, s_landWhite,
                    HUD_ALIGN_CENTRED, -1, 0);
    }

    // The figures. A defender the player cannot see fades out a figure at a time, and back in once seen.
    for (int side = 0; side < LAND_SIDE_COUNT; side++) {
        for (int i = 0; i < LAND_UNITS_PER_SIDE; i++) {
            LandUnit& unit = g_landUnits[side][i];
            if (unit.figures == 0) {
                continue;
            }
            if (side != LAND_SIDE_PARTY) {
#ifdef PIRATES_MODERN
                if (!(unit.flags & LUF_Visible)) {
                    if (unit.shownFigures != 0 && ChanceOverFrame(0.5, FrameTicks(LAND_TICK_MS))) {
                        unit.shownFigures--;
                    }
                } else if (unit.shownFigures < LAND_FIGURES_PER_UNIT && ChanceOverFrame(0.5, FrameTicks(LAND_TICK_MS))) {
                    unit.shownFigures++;
                }
#else
                if (!(unit.flags & LUF_Visible)) {
                    if (unit.shownFigures != 0 && rand1(2) != 0) {
                        unit.shownFigures--;
                    }
                } else if (unit.shownFigures < LAND_FIGURES_PER_UNIT && rand1(2) != 0) {
                    unit.shownFigures++;
                }
#endif
            }
            if (g_gameFlags & GF_DebugMode) {
                g_textFormatter.SetText("@NUM", i);
                unsigned int flags = unit.flags;
                if (flags & LUF_Charging) {
                    strcat(g_strBuffer, "C");
                }
                if (flags & LUF_Firing) {
                    strcat(g_strBuffer, "F");
                }
                DrawWorldText(g_strBuffer, s_landWhite, unit.figureX[0], unit.figureY[0], unit.height + 400, 0,
                              ANGLE_THREE_QUARTER_TURN, ANGLE_QUARTER_TURN, 1000, 12, NULL);
            }
            for (int f = 0; f < LAND_FIGURES_PER_UNIT; f++) {
                if (unit.figureX[f] == 0) {
                    continue;
                }
                if (side != LAND_SIDE_PARTY && f >= unit.shownFigures && unit.figureAnim[f] != LFA_Die
                    && unit.figureAnim[f] != LFA_Fight && !(g_gameFlags & GF_DebugMode)) {
                    continue;
                }
                int z = (int)g_pLandscapeManager->GetGroundHeight(true, (float)unit.figureX[f],
                                                                     (float)unit.figureY[f], false);
                if (f == 0) {
                    unit.height = z;
                }
                short figureAnim = unit.figureAnim[f];
                int anim = figureAnim;
                if (anim == LFA_Walk
                    && (g_landUnitTypes[unit.type].moves >= 5 || unit.panic >= LAND_ROUTED
                        || (unit.flags & LUF_Engaged))
                    && unit.type != LUT_Artillery) {
                    anim = LFA_Run;
                }
                if (GetLandTerrain(unit.figureX[0], unit.figureY[0]) == LT_Forest && unit.type != LUT_Artillery
                    && unit.type != LUT_Cavalry) {
                    if (anim == LFA_Walk) {
                        anim = LFA_WalkInForest;
                    } else if (anim == LFA_Stand) {
                        anim = LFA_StandInForest;
                    }
                }
                if (unit.type == LUT_Cavalry && figureAnim == LFA_Walk) {
                    anim = LFA_Run;
                }

                // The unit's flag over its leader: its nation's, tattered as its panic grows; the selected unit's
                // higher and larger.
                if (f == 0 && unit.figureAnim[0] != LFA_Die && unit.panic < LAND_ROUTED) {
#ifdef PIRATES_MODERN
                    int flagTime = (unit.flags & LUF_Done) ? 0 : (int)((g_landTicks + i * 3) * LAND_TICK_MS);
#else
                    int flagTime = (unit.flags & LUF_Done) ? 0 : (g_landFrame + i * 3) * 30;
#endif
                    int flagSize = side == LAND_SIDE_PARTY && i == g_landSelectedUnit ? s_landFlagSelectedSize
                                                                                      : 50 - unit.panic / 4;
                    int flagDrop = side == LAND_SIDE_PARTY && i == g_landSelectedUnit ? s_landFlagSelectedDrop
                                                                                      : 250 - unit.panic * 4;
                    SceneModel* flag = g_landTownFlagModel->Draw(unit.figureX[0], unit.figureY[0], z - flagDrop,
                                                                 MakeEulerRotation(1.5707964f, 0.0f, 0.0f), flagSize,
                                                                 -1, flagTime);
                    int nation = side != LAND_SIDE_PARTY ? g_cityStats[g_landCity].nation : NAT_Pirate;
                    int condition = s_landFlagConditions - 1 - unit.panic / LAND_PANIC_STEP;
                    if (condition < 0) {
                        condition = 0;
                    } else if (condition > s_landFlagConditions - 1) {
                        condition = s_landFlagConditions - 1;
                    }
                    flag->SetFlagTexture(g_nationCodes[nation], condition);
                }

                int type = unit.type;
                int variant = 0;
                if (type == LUT_Swordsmen || type == LUT_Gunmen) {
                    variant = (f + i) % 3;
                }
                if (side == LAND_SIDE_PARTY && g_landUnits[0][i].type == LUT_Captain && !captainDrawn) {
                    variant = 0;
                    captainDrawn = true;
                } else if (type == LUT_Captain) {
                    variant = (f + i) % 4 + 1;
                }
                // A fallen figure fades out on its own copy of the model, which goes once it is gone.
                int fade = unit.figureFadeOut[f];
                int opacity = 100 - fade * 5 / 2;
                if (opacity < 0) {
                    opacity = 0;
                }
                if (fade != 0 && opacity > 0) {
#ifdef PIRATES_MODERN
                    unit.figureFadeOut[f] = fade + g_landFrameTicks;
#else
                    unit.figureFadeOut[f] = fade + 1;
#endif
                    SceneModelPtr& copy = g_landFigureModels[side][i][f];
                    if (copy == NULL) {
                        copy = g_landUnitModels[unit.type][variant]->Clone(0);
                    }
                    copy->SetOpacity(opacity, 0);
                    copy->Draw(unit.figureX[f], unit.figureY[f], z,
                               MakeEulerRotation(HeadingToRadians(unit.figureHeading[f] - ANGLE_HALF_TURN), 0.0f, 0.0f),
                               g_landUnitTypes[unit.type].modelSize * 100 / 2, anim, unit.figureAnimTime[f]);
                } else if (fade != 0 && opacity <= 0) {
                    g_landFigureModels[side][i][f] = NULL;
                } else {
                    g_landUnitModels[type][variant]->Draw(
                        unit.figureX[f], unit.figureY[f], z,
                        MakeEulerRotation(HeadingToRadians(unit.figureHeading[f] - ANGLE_HALF_TURN), 0.0f, 0.0f),
                        g_landUnitTypes[type].modelSize * 100 / 2, anim, unit.figureAnimTime[f]);
                }
                if (unit.figureAnim[f] != LFA_Die && opacity > 0) {
                    g_cannonBallShadowModel.Draw(
                        unit.figureX[f], unit.figureY[f] + 30, z,
                        MakeEulerRotation(HeadingToRadians(unit.figureHeading[f] - ANGLE_HALF_TURN), 0.0f, 0.0f), 200,
                        -1, 0);
                }
                // The muzzle flash of a figure that fires (the archers' bows have none).
                if (unit.figureAnim[f] == LFA_Fight && g_landUnitTypes[unit.type].firepower != 0
                    && unit.type != LUT_NativeArchers) {
                    int heading = unit.figureHeading[f];
                    if (unit.type == LUT_Officers) {
                        g_cannonFireModels[0].Draw(
                            unit.figureX[f] + SafeGetAxisAlignedDistance(heading, 75),
                            unit.figureY[f] + SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, 75), z + 187,
                            MakeEulerRotation(HeadingToRadians(heading), 0.0f, 0.0f), 150, -1,
                            unit.figureAnimTime[f] * 2 - 1240);
                    } else if (unit.type != LUT_Artillery) {
                        g_cannonFireModels[0].Draw(
                            unit.figureX[f] + SafeGetAxisAlignedDistance(heading, 75),
                            unit.figureY[f] + SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, 75), z + 187,
                            MakeEulerRotation(HeadingToRadians(heading), 0.0f, 0.0f), 150, -1,
                            unit.figureAnimTime[f] * 2);
                    } else {
                        g_cannonFireModels[0].Draw(
                            unit.figureX[f] + SafeGetAxisAlignedDistance(heading, 150),
                            unit.figureY[f] + SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, 150), z + 125,
                            MakeEulerRotation(HeadingToRadians(heading), 0.0f, 0.0f), 300, -1,
                            unit.figureAnimTime[f]);
                    }
                }
            }
        }
    }

    // The trees (more transparent the nearer the party is), the rocks, and the town.
    for (int i = 0; i < LAND_SCENERY_COUNT; i++) {
        if (g_landSceneryX[i] == 0) {
            continue;
        }
        if (g_landSceneryZ[i] == 0) {
            int z = (int)g_pLandscapeManager->GetGroundHeight(true, (float)g_landSceneryX[i],
                                                                 (float)g_landSceneryY[i], true);
            g_landSceneryZ[i] = z;
            if (z == 0) {
                g_landSceneryX[i] = 0;
                continue;
            }
        }
        if (g_landSceneryKind[i] == LT_Forest) {
            int fade = GetNearestLandUnitDistance(0, g_landSceneryX[i], g_landSceneryY[i]) / 60;
            if (fade <= 2) {
                fade = 0;
            }
            if (fade > LAND_TREE_FADE_STEPS - 1) {
                fade = LAND_TREE_FADE_STEPS - 1;
            } else if (fade < 0) {
                fade = 0;
            }
            g_landTreeModels[g_landSceneryVariant[i]][fade]->Draw(g_landSceneryX[i], g_landSceneryY[i],
                                                                  g_landSceneryZ[i],
                                                                  MakeEulerRotation(0.7853982f, 0.0f, 0.0f), 87, -1, 0);
        }
        if (g_landSceneryKind[i] == LT_Blocked) {
            g_landRockModels[0]->Draw(g_landSceneryX[i] + 250, g_landSceneryY[i], g_landSceneryZ[i],
                                      MakeEulerRotation(HeadingToRadians((i & 3) << 30), 0.0f, 0.0f), 50, -1, 0);
            g_landRockModels[1]->Draw(g_landSceneryX[i], g_landSceneryY[i], g_landSceneryZ[i],
                                      MakeEulerRotation(HeadingToRadians(-(i & 3) << 30), 0.0f, 0.0f), 50, -1, 0);
        }
        if (g_landSceneryX[i] == g_landTownX && g_landSceneryY[i] == g_landTownY) {
            g_landTownModel->Draw(g_landSceneryX[i], g_landSceneryY[i], g_landSceneryZ[i] + 10,
                                  MakeEulerRotation(HeadingToRadians(((i & 3) << 30) + ANGLE_EIGHTH_TURN), 0.0f, 0.0f),
                                  120, -1, 0);
        }
    }
    g_landTownModel->Draw((g_landTownX + 1) * LAND_CELL_SIZE + g_landOriginX,
                          g_landTownY * LAND_CELL_SIZE + 334 + g_landOriginY, 0,
                          MakeEulerRotation(2.0943952f, 0.0f, 0.0f), 350, -1, 0);

    // The selected unit: its label, the cells it can move to or charge, the enemies it can fire at, and the keypad.
    int selected = g_landSelectedUnit;
    if (selected != LAND_NO_UNIT && g_landBattleOutcome == 0) {
        const LandUnit& unit = g_landUnits[0][selected];
        NiPoint3 point((float)unit.figureX[0], (float)unit.figureY[0], (float)unit.height);
        float screenX;
        float screenY;
        bool onScreen = g_spCamera->WorldPtToScreenPt(point, screenX, screenY);
        screenY = 1.0f - screenY;
        int x = (int)(g_interfaceWidth * screenX);
        if (!onScreen) {
            if (g_landCameraMayRecentre) {
                g_cameraAimX = unit.figureX[0];
                g_cameraAimY = unit.figureY[0];
            }
            g_landCameraMayRecentre = true;
        } else {
            int y = (int)(g_interfaceHeight * screenY) + 8;
            g_textFormatter.SetText("@NUM @LAND_PARTY", unit.figures * g_landMenPerFigure, (int)unit.type);
            g_hudTextSize = 80;
            DrawHudText(NULL, g_strBuffer, x, y - 64, 80, s_landWhite, HUD_ALIGN_CENTRED, -1, 0);
            const char* state;
            switch (unit.panic / LAND_PANIC_STEP) {
                case 0:
                    state = "";
                    break;
                case 1:
                    state = "Angry, ";
                    break;
                case 2:
                    state = "Wavering, ";
                    break;
                case 3:
                    state = "Panicked, ";
                    break;
                default:
                    state = "Routed, ";
                    break;
            }
            g_textFormatter.SetText(state);
            short moves = g_landUnits[g_landActiveSide][g_landSelectedUnit].movesLeft;
            if (moves > 1) {
                g_textFormatter.AppendText("@NUM moves", (int)moves);
            } else {
                g_textFormatter.AppendText("1 move");
            }
            g_hudTextSize = 67;
            if (g_landActiveSide == LAND_SIDE_PARTY && g_landBattleOutcome == 0) {
                DrawHudText(NULL, g_strBuffer, x, y - 50, 67, s_landWhite, HUD_ALIGN_CENTRED, -1, 0);
            }

            // The keypad's button for each direction (g_dirToXOffset), laid out as the numeric keypad.
            const char keypadButton[DIR_COUNT] = {3, 0, 1, 2, 5, 8, 7, 6};
            unsigned int blocked = 0;
            unsigned int noCharge = 0;
            for (int direction = 0; direction < DIR_COUNT; direction++) {
                int cellY = unit.gridY + g_dirToYOffset[direction];
                unsigned int bit = 1 << keypadButton[direction];
                int cellX = unit.gridX + g_dirToXOffset[direction];
                noCharge |= bit;
                if (FindLandUnitAt(cellX, cellY, LAND_SIDE_PARTY) != LAND_NO_UNIT) {
                    blocked |= 1 << keypadButton[direction];
                } else {
                    int enemy = FindLandUnitAt(cellX, cellY, LAND_SIDE_DEFENDERS);
                    if (enemy != LAND_NO_UNIT && (g_landUnits[1][enemy].flags & LUF_Visible)) {
                        unsigned int enemyBit = 1 << keypadButton[direction];
                        blocked |= enemyBit;
                        noCharge &= ~enemyBit;
                    }
#ifdef PIRATES_BUGFIX
                    // The original reads the cell before the range test below: off the grid at its edges.
                    if (cellX >= 0 && cellX < LAND_GRID_SIZE && cellY >= 0 && cellY < LAND_GRID_SIZE
                        && g_landTerrain[cellX][cellY] == LT_Blocked) {
#else
                    if (g_landTerrain[cellX][cellY] == LT_Blocked) {
#endif
                        blocked |= 1 << keypadButton[direction];
                    }
                }
                if (cellX < 0 || cellX >= LAND_GRID_SIZE) {
                    blocked |= bit;
                }
                if (cellY < 0 || cellY >= LAND_GRID_SIZE) {
                    blocked |= bit;
                }
                if (g_landActiveSide == LAND_SIDE_PARTY && cellX >= 0 && cellX <= LAND_GRID_SIZE - 1 && cellY >= 0
                    && cellY <= LAND_GRID_SIZE - 1 && g_landUnits[0][g_landSelectedUnit].destX == 0
                    && !(g_landUnits[0][g_landSelectedUnit].flags & (LUF_Firing | LUF_Charging | LUF_Engaged))) {
                    g_pLandGround->SetCell(LGL_Move, (unsigned short)cellX, (unsigned short)cellY,
                                           !(blocked & bit), 1.0f);
                    g_pLandGround->SetCell(LGL_Attack, (unsigned short)cellX, (unsigned short)cellY,
                                           !(noCharge & bit), 1.0f);
                }
            }

            // The enemies in range and in sight, marked on the ground; the one Shift would fire at blinks.
            g_landFireTargetCount = 0;
            int nearestDistance = 100000;
            int nearest = LAND_NO_UNIT;
            if (!(unit.flags & (LUF_Charging | LUF_Engaged))) {
                for (int i = 0; i < LAND_UNITS_PER_SIDE; i++) {
                    const LandUnit& enemy = g_landUnits[1][i];
                    if (enemy.type == LUT_None || enemy.liveFigures == 0 || !(enemy.flags & LUF_Visible)
                        || enemy.panic >= LAND_ROUTED) {
                        continue;
                    }
                    int distance = GetRoughDistanceFromComponents(enemy.figureX[0] - unit.figureX[0],
                                                                  enemy.figureY[0] - unit.figureY[0]);
                    if (distance > g_landUnitTypes[unit.type].range * LAND_CELL_SIZE + LAND_FIRE_RANGE_SLACK
                        || !HasLineOfSight(unit.figureX[0], unit.figureY[0], enemy.figureX[0], enemy.figureY[0],
                                           LAND_SIDE_PARTY, selected)) {
                        continue;
                    }
                    if (g_landFireTargetIndex != g_landFireTargetCount || (g_landFrame & 4)) {
                        g_landProjectedModel->DrawProjected(enemy.figureX[0], enemy.figureY[0],
                                                            DirectionToHeading(unit.facing),
                                                            g_landFireTargetIndex != g_landFireTargetCount
                                                                ? s_landTargetSize
                                                                : s_landTargetSize + 15,
                                                            "lb_target.dds", false);
                    }
                    if (distance < nearestDistance) {
                        nearestDistance = distance;
                        nearest = g_landFireTargetCount;
                    }
                    g_landFireTargets[g_landFireTargetCount] = i;
                    g_landFireTargetCount++;
                }
            }
            if (g_landFireTargetIndex == LAND_NO_UNIT) {
                g_landFireTargetIndex = nearest;
            }
            g_clickRegionCount = 0;
            DrawLandModifierKeys();
#ifdef PIRATES_LINUX
            if (SdlKeyState(VK_CONTROL)) {
#else
            if (GetAsyncKeyState(VK_CONTROL)) {
#endif
                DrawKeypad(s_landKeyFire, 0, KPM_LandBattleTurn);
#ifdef PIRATES_LINUX
            } else if (SdlKeyState(VK_SHIFT)) {
#else
            } else if (GetAsyncKeyState(VK_SHIFT)) {
#endif
                DrawKeypad(g_landFireTargetCount < 2 ? s_landKeyNextTarget : 0, 0, KPM_LandBattleS);
            } else {
                if (g_landFireTargetCount == 0) {
                    blocked |= (s_landAllHighlights & ~KPH_Num5) | s_landKeyFire;
                } else if (g_landFrame & 4) {
                    blocked |= s_landAllHighlights;
                }
                unsigned int keys = noCharge | KPH_Num5 | s_landKeyFire;
                if (g_landFrame & 4) {
                    keys |= ~keys << 16;
                }
                DrawKeypad(keys & blocked, 0, KPM_LandBattle);
            }
        }
    }

    // The goal hint, in a frame under the banner, until its time is up.
    if (g_landMessageTimer != LAND_NO_MESSAGE) {
#ifdef PIRATES_MODERN
        // Widescreen: the interface's size in pixels (MeasureTextScaled, GetHudTextHeight); vanilla's window width
        // and height disagree on any shape but 4:3.
        int pixelWidth = GetInterfacePixelWidth();
        int scale = pixelWidth * s_landMessageSize / 1024;
        g_hudTextSize = s_landMessageSize;
        g_pCurrentFont = g_pDefaultFont;
        int width = 10 - (int)(g_interfaceWidth * MeasureText(g_pDefaultFont, g_landMessage, false) / pixelWidth
                               * scale * -0.01f);
#else
        int scale = g_windowWidth * s_landMessageSize / 1024;
        g_hudTextSize = s_landMessageSize;
        g_pCurrentFont = g_pDefaultFont;
        int width = 10 - (int)(g_interfaceWidth * MeasureText(g_pDefaultFont, g_landMessage, false) / g_windowWidth
                               * scale * -0.01f);
#endif
        int middle = g_hudWidth / 2;
        if (width < middle) {
            width = middle;
        }
#ifdef PIRATES_MODERN
        int heightScale = pixelWidth * s_landMessageSize / 1024;
        g_hudTextSize = s_landMessageSize;
        g_pCurrentFont = g_pDefaultFont;
        int height = 8 - (int)((MeasureTextHeight(g_landMessage, g_pDefaultFont) * g_interfaceHeight /
                                GetInterfacePixelHeight() + 2.0f)
                               * heightScale * -0.01f);
#else
        int heightScale = g_windowWidth * s_landMessageSize / 1024;
        g_hudTextSize = s_landMessageSize;
        g_pCurrentFont = g_pDefaultFont;
        int height = 8 - (int)((MeasureTextHeight(g_landMessage, g_pDefaultFont) * g_interfaceHeight / g_windowHeight
                                + 2.0f)
                               * heightScale * -0.01f);
#endif
        int top = g_hudHeight / 8 - 8;
        int left = middle - width / 2 - 2;
        if (width > height) {
            DrawDialogFrame(width, height, left, top);
        } else {
            DrawHudQuad(NULL, 0, 0, 0, 0, left, top, width, height, s_landShade, 0);
        }
        g_hudTextSize = s_landMessageSize;
        DrawHudText(NULL, g_landMessage, g_hudWidth / 2, g_hudHeight / 8, s_landMessageSize, s_landWhite,
                    HUD_ALIGN_CENTRED, -1, 0);
#ifdef PIRATES_MODERN
        g_landMessageTimer -= g_landFrameTicks;
        if (g_landMessageTimer < LAND_NO_MESSAGE) {
            g_landMessageTimer = LAND_NO_MESSAGE;
        }
#else
        if (!(g_gameFlags & GF_Paused)) {
            g_landMessageTimer--;
        }
#endif
    }

    if (!(g_gameFlags & GF_Paused)) {
        // The camera speeds up towards the aim while it is farther than it takes to brake, and slows down after.
#ifdef PIRATES_MODERN
        // Its speeds are a tick's; a frame goes its share, the fraction of a world unit carried, and no further
        // than the aim.
        double ticks = FrameTicks(LAND_TICK_MS);
        if (g_cameraAimX != -1) {
            int dx = g_cameraAimX - g_landCameraX;
            int dy = g_cameraAimY - g_landCameraY;
            int span = abs(dy) + abs(dx);
            int distance = GetRoughDistanceFromComponents(dx, dy);
            s_landCameraSpeedExact = StepTurnRateFrame(0.0, distance, s_landCameraSpeedExact, s_landCameraAcceleration,
                                                       s_landCameraMaxSpeed, 0.0, ticks);
            g_landCameraSpeed = (int)ceil(s_landCameraSpeedExact);
            double share = s_landCameraSpeedExact * ticks / (span + 1);
            if (share > 1.0) {
                share = 1.0;
            }
            double x = g_landCameraX + s_landCameraCarryX + dx * share;
            double y = g_landCameraY + s_landCameraCarryY + dy * share;
            g_landCameraX = (int)floor(x);
            g_landCameraY = (int)floor(y);
            s_landCameraCarryX = x - g_landCameraX;
            s_landCameraCarryY = y - g_landCameraY;
        }
#else
        if (g_cameraAimX != -1) {
            int dx = g_cameraAimX - g_landCameraX;
            int dy = g_cameraAimY - g_landCameraY;
            int span = abs(dy) + abs(dx);
            int distance = GetRoughDistanceFromComponents(dx, dy);
            int speed = abs(g_landCameraSpeed);
            int faster = speed + s_landCameraAcceleration;
            if (faster / 10 * faster < distance) {
                speed = faster;
            } else {
                speed -= s_landCameraAcceleration;
            }
            if (speed < 0) {
                speed = 0;
            } else if (speed > s_landCameraMaxSpeed) {
                speed = s_landCameraMaxSpeed;
            }
            g_landCameraSpeed = speed;
            g_landCameraX += dx * speed / (span + 1);
            g_landCameraY += dy * speed / (span + 1);
        }
#endif
        const LandUnit& next = g_landUnits[g_landActiveSide][g_landNextUnit];
        if (g_landCameraSpeed == 0 && g_landHintHold == 0
            && (g_landActiveSide == LAND_SIDE_PARTY || (next.flags & LUF_Visible))) {
            ShowLandUnitHint(next.type, false);
        }
        int cameraDistance = g_landCameraDistance;
        int targetDistance = (g_gameFlags & GF_CloseView) ? s_landCameraFar : s_landCameraNear;
        if (g_landUnits[g_landActiveSide][g_landNextUnit].flags & LUF_Charging) {
            targetDistance = s_landCameraCharge;
        }
#ifdef PIRATES_MODERN
        s_landCameraZoomRateExact = StepTurnRateFrame(cameraDistance - g_zoomLevel * 1000, targetDistance,
                                                      s_landCameraZoomRateExact, s_landCameraZoomAcceleration,
                                                      s_landCameraMaxZoomRate, 0.0, ticks);
        g_landCameraZoomRate = (int)s_landCameraZoomRateExact;
        double zoomed = cameraDistance + s_landCameraZoomCarry + s_landCameraZoomRateExact * ticks;
        g_landCameraDistance = (int)floor(zoomed);
        s_landCameraZoomCarry = zoomed - g_landCameraDistance;
#else
        g_landCameraZoomRate = StepTurnRate(cameraDistance - g_zoomLevel * 1000, targetDistance,
                                            g_landCameraZoomRate, s_landCameraZoomAcceleration,
                                            s_landCameraMaxZoomRate, 0);
        g_landCameraDistance = cameraDistance + g_landCameraZoomRate;
#endif
    }

    int half = g_landCameraDistance / 2;
    int eyeHeight = (g_landPlacingTroops ? 0 : g_landUnits[0][0].height) + 500;
    // The camera looks down at 30 degrees from 120 degrees round, with a 45 degree field of view.
    int back = SafeGetAxisAlignedDistance(ANGLE_DEGREES(120), half);
    int reach = back;
    int scale = 1;
    while (abs(reach) > 32000) {
        reach /= 2;
        scale *= 2;
    }
    PlaceCamera(g_landCameraX - GetAxisAlignedDistance(ANGLE_QUARTER_TURN - 1, reach) * scale,
                 g_landCameraY - SafeGetAxisAlignedDistance(ANGLE_HALF_TURN, back),
                 SafeGetAxisAlignedDistance(ANGLE_DEGREES(30), half) + eyeHeight, ANGLE_QUARTER_TURN,
                 ANGLE_DEGREES(30), 0, ANGLE_EIGHTH_TURN);
    SetTimeOfDay(g_timeOfDay);
    DrawLandGamepadArrow();
    if (g_gameFlags & GF_Paused) {
        g_textFormatter.SetText("Paused");
        DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, g_hudHeight / 2 - 12, g_hudTextSize,
                    s_landBlack, HUD_ALIGN_CENTRED, -1, 0);
    }
    RenderFrame(false, 0.0f, NULL);
}

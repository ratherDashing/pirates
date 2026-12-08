#include "land/LandBattleCombat.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "audio/GameAudio.h"
#include "audio/AudioScripts.h"
#include "audio/LandBattleSounds.h"
#include "cheats/CheatCommands.h"
#include "core/Angles.h"
#include "core/FrameTime.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/CityEconomy.h"
#include "game/EventLog.h"
#include "game/GameGlobals.h"
#include "game/ShipSpawn.h"
#include "land/LandBattleSetup.h"
#include "render/HudDraw.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "terrain/LandscapeConfig.h"
#ifdef PIRATES_MODERN
#include "platform/MovieAndGamepad.h"
#endif

static const int s_landNoteColour = 0xffff4040;  // the red of "Cover" and "Forest"
// A unit turns its leader to the target once it is further off than this.
static const int s_headingTolerance = ANGLE_DEGREES(30);
static const int s_landNoteSize = 75;
// The fight's breakdown: a line of text, and how far it is drawn beside and above the figures.
static const int s_landNoteLine = 20;
static const int s_landNoteBeside = 10;
static const int s_landNoteAbove = 140;
// Targeting: an enemy only last seen counts as this much further, and is forgotten nearer than the forget range;
// melee units count an enemy in forest as further still.
// A volley's hit chance is reckoned over distances in this range.
static const int s_landMaxFireDistance = 9999;

typedef void (*HudTextDrawer)(const char* text, int x, int y, int colour, FFont* font);

#ifdef PIRATES_MODERN
// An amount the original added in whole units a tick, as a frame's share (amount), rounded down or up at random by
// its fraction: what the frames of a second add comes to the original's at any frame rate.
static int RoundFrameShare(double amount)
{
    double whole = floor(amount);
    return (int)whole + (rand() * (1.0 / (RAND_MAX + 1.0)) < amount - whole ? 1 : 0);
}
#endif

int FindNearestLandUnit(int side, int x, int y)
{
    int nearest = LAND_NO_UNIT;
    int nearestDistance = 0xffffff;
    for (int i = 0; i < LAND_UNITS_PER_SIDE; i++) {
        const LandUnit& unit = g_landUnits[side][i];
        if (unit.type != LUT_None) {
            int distance = GetRoughDistanceFromComponents(x - unit.figureX[0], y - unit.figureY[0]);
            if (distance < nearestDistance) {
                nearest = i;
                nearestDistance = distance;
            }
        }
    }
    return nearest;
}

void UpdateLandBattleSide(int side)
{
    int sideBase = side * LAND_UNITS_PER_SIDE;
    bool anyStanding = false;
#ifdef PIRATES_MODERN
    double ticks = FrameTicks(LAND_TICK_MS);
    double frameMs = ticks * LAND_TICK_MS;
#endif
    for (int i = 0; i < LAND_UNITS_PER_SIDE; i++) {
        if (side == LAND_SIDE_PARTY && g_landBattleOutcome > 0 && g_landUnits[0][i].panic < LAND_ROUTED) {
            g_landUnits[0][i].destX = g_landGateX;
            g_landUnits[0][i].destY = g_landGateY;
            g_landUnits[0][i].flags &= ~LUF_ReachedGate;
        }
        LandUnit& unit = g_landUnits[side][i];
        unsigned int flags = unit.flags & ~LUF_Moving;
        unit.flags = flags;
        if (unit.type == LUT_None || unit.figures == 0) {
            continue;
        }
        if (unit.panic < LAND_ROUTED) {
            anyStanding = true;
        }
        unsigned int visible = 0;
        int targetHeading = 0;
        int targetDistance = 0;
        int attacking = 0;
        int inMelee = 0;
        int hitChance;
        int attack;
        int defend;
        int target;

        // A routed unit runs for its own edge of the field.
        if (unit.panic >= LAND_ROUTED) {
            if (side == LAND_SIDE_PARTY) {
                if (g_landUnits[0][i].figureX[0] > g_landOriginX - LAND_CELL_SIZE) {
                    g_landUnits[0][i].destX = g_landUnits[0][i].figureX[0] - LAND_CELL_SIZE;
                    g_landUnits[0][i].destY =
                        g_landUnits[0][i].figureY[0] + ((i & 1) ? LAND_CELL_SIZE / 6 : -LAND_CELL_SIZE / 6);
                    if (g_landNewTurn) {
                        if (!(flags & LUF_StayVisible)) {
                            g_landUnits[0][i].flags = flags & ~LUF_Visible;
                        }
                        g_landUnits[0][i].flags &= ~LUF_StayVisible;
                    }
                }
            } else if (unit.figureX[0] < g_landOriginX + (LAND_GRID_SIZE + 1) * LAND_CELL_SIZE) {
                unit.destX = unit.figureX[0] + (side != LAND_SIDE_PARTY ? LAND_CELL_SIZE : -LAND_CELL_SIZE);
                unit.destY = unit.figureY[0] + ((i & 1) ? LAND_CELL_SIZE / 6 : -LAND_CELL_SIZE / 6);
                if (g_landNewTurn) {
                    if (!(flags & LUF_StayVisible)) {
                        unit.flags = flags & ~LUF_Visible;
                    }
                    unit.flags &= ~LUF_StayVisible;
                }
                for (int f = 0; f < LAND_FIGURES_PER_UNIT; f++) {
                    if (unit.figureFadeOut[f] == 0) {
#ifdef PIRATES_MODERN
                        unit.figureFadeOut[f] = ChanceOverFrame(0.1, ticks);
#else
                        unit.figureFadeOut[f] = rand() % 10 == 0;
#endif
                    }
                }
            }
        }
        if (g_landBattleOutcome != 0) {
#ifdef PIRATES_MODERN
            g_landBattleOutcome += Sign(g_landBattleOutcome) * g_landFrameTicks;
#else
            g_landBattleOutcome += Sign(g_landBattleOutcome);
#endif
        }
        if (side == LAND_SIDE_PARTY && g_landUnits[0][i].panic < LAND_ROUTED) {
            if (GetRoughDistanceFromComponents(g_landUnits[0][i].gridX - LAND_GATE_GRID_X,
                                               g_landUnits[0][i].gridY - LAND_GATE_GRID_Y) < 1) {
#ifdef PIRATES_MODERN
                g_landBattleOutcome += g_landFrameTicks;
#else
                g_landBattleOutcome++;
#endif
                g_landUnits[0][i].flags |= LUF_ReachedGate | LUF_StayVisible | LUF_Visible;
                g_landReachedGate = true;
                g_landUnits[0][i].lastSeenX = g_landUnits[0][i].figureX[0];
                g_landUnits[0][i].lastSeenY = g_landUnits[0][i].figureY[0];
            }
        }

        if ((unit.flags & (LUF_Firing | LUF_Charging)) || g_landNewTurn) {
            // Spot the enemy and pick the target: the nearest one in sight, else the nearest last seen.
            unit.targetDistance = LAND_FAR;
            unit.target = LAND_NO_UNIT;
            for (int j = 0; j < LAND_UNITS_PER_SIDE; j++) {
                LandUnit& enemy = g_landUnits[1 - side][j];
                if (enemy.type == LUT_None || enemy.liveFigures == 0) {
                    continue;
                }
                if (HasLineOfSight(unit.figureX[0], unit.figureY[0], enemy.figureX[0], enemy.figureY[0], side, i)
                    || (enemy.flags & LUF_Firing)) {
                    if (side == LAND_SIDE_PARTY && !(g_landUnits[1][j].flags & LUF_Visible) && !g_landEnemySighted) {
                        g_landEnemySighted = true;
                        PlayLandEnemySightedSound();
                        if (g_landActiveSide != LAND_SIDE_PARTY) {
                            g_cameraAimX = g_landUnits[1][j].figureX[0];
                            g_cameraAimY = g_landUnits[1][j].figureY[0];
                        }
                    }
                    enemy.flags |= LUF_Visible | LUF_StayVisible;
                    enemy.lastSeenX = enemy.figureX[0];
                    visible |= 1 << j;
                    enemy.lastSeenY = enemy.figureY[0];
                }
                if (enemy.panic >= LAND_ROUTED) {
                    continue;
                }
                if (!(enemy.flags & LUF_Visible)
                    || (g_landUnitTypes[unit.type].range != 0 && !(visible & (1 << j))
                        && !(enemy.flags & LUF_ReachedGate))) {
                    if (enemy.lastSeenX != 0) {
                        int distance = GetRoughDistanceFromComponents(enemy.lastSeenX - unit.figureX[0],
                                                                      enemy.lastSeenY - unit.figureY[0])
                                       + s_landLastSeenPenalty;
                        if (distance < unit.targetDistance) {
                            unit.target = j;
                            unit.targetDistance = distance;
                        }
                        if (distance < s_landLastSeenForget) {
                            enemy.lastSeenX = 0;
                        }
                    }
                } else {
                    int distance = GetRoughDistanceFromComponents(enemy.figureX[0] - unit.figureX[0],
                                                                  enemy.figureY[0] - unit.figureY[0]);
                    if (enemy.flags & LUF_ReachedGate) {
                        distance /= 2;
                    }
                    if (g_landUnitTypes[unit.type].melee >= s_landStrongMelee
                        && GetLandTerrain(enemy.lastSeenX, enemy.lastSeenY) == LT_Forest && distance > LAND_CELL_SIZE) {
                        distance += s_landForestPenalty;
                    }
                    if (distance < unit.targetDistance) {
                        unit.target = j;
                        unit.targetDistance = distance;
                    }
                }
            }
            int nearestFriend = 0xffffff;
            for (int j = 0; j < LAND_UNITS_PER_SIDE; j++) {
                const LandUnit& other = g_landUnits[side][j];
                if (other.type != LUT_None && other.liveFigures != 0 && other.panic < LAND_ROUTED && j != i) {
                    int distance = GetRoughDistanceFromComponents(other.figureX[0] - unit.figureX[0],
                                                                  other.figureY[0] - unit.figureY[0]);
                    if (distance < nearestFriend) {
                        nearestFriend = distance;
                    }
                }
            }
            if (side == LAND_SIDE_PARTY && (g_landUnits[0][i].flags & LUF_Firing)) {
                g_landUnits[0][i].target = (short)g_landFireTargets[g_landFireTargetIndex];
            }
            target = unit.target;
            if (target != LAND_NO_UNIT) {
                const LandUnit& enemy = g_landUnits[1 - side][target];
                int dx = enemy.figureX[0] - unit.figureX[0];
                int dy = enemy.figureY[0] - unit.figureY[0];
                targetHeading = GetHeadingFromVector(dx, dy);
                targetDistance = GetRoughDistanceFromComponents(dx, dy);
                unit.targetDistance = targetDistance;
            }
            // In melee the target is whoever stands in the cell the unit faces.
            if (unit.flags & LUF_Engaged) {
                target = FindLandUnitAt(unit.gridX + g_dirToXOffset[unit.facing],
                                        unit.gridY + g_dirToYOffset[unit.facing], 1 - side);
                if (target != LAND_NO_UNIT) {
                    const LandUnit& enemy = g_landUnits[1 - side][target];
                    targetDistance = GetRoughDistanceFromComponents(enemy.figureX[0] - unit.figureX[0],
                                                                    enemy.figureY[0] - unit.figureY[0]);
                    unit.targetDistance = targetDistance;
                    targetHeading = GetHeadingFromVector(enemy.figureX[0] - unit.figureX[0],
                                                         enemy.figureY[0] - unit.figureY[0]);
                }
            }

            if (target == LAND_NO_UNIT) {
                if (side != LAND_SIDE_PARTY && (unit.flags & (LUF_Firing | LUF_Charging))) {
                    unit.stepCounter = LAND_STEPS_DONE;
                    unit.savedMoves = unit.movesLeft;
                    unit.movesLeft = 0;
                }
            } else if (unit.flags & (LUF_Firing | LUF_Charging)) {
                LandUnit& enemy = g_landUnits[1 - side][target];
                const LandUnitType& type = g_landUnitTypes[unit.type];
                int range = type.range;
                int distance = unit.targetDistance;
                g_landCombatActive = 1;
                hitChance = 0;
                if (distance <= range * LAND_CELL_SIZE + LAND_FIRE_RANGE_SLACK && (visible & (1 << target))) {
                    attacking = 1;
                    if (abs(targetHeading - unit.figureHeading[0]) > s_headingTolerance) {
                        unit.figureHeading[0] = targetHeading;
                    }
                    if (unit.flags & LUF_Firing) {
                        unit.facing = (((targetHeading >> 28) + 1) >> 1) & 7;
                    }
                    if (distance < LAND_CELL_SIZE) {
                        distance = LAND_CELL_SIZE;
                    } else if (distance > s_landMaxFireDistance) {
                        distance = s_landMaxFireDistance;
                    }
                    hitChance = type.firepower * (range * 2 * LAND_CELL_SIZE / distance);
                    if (GetLandTerrain(enemy.figureX[0], enemy.figureY[0]) != LT_Forest) {
                        hitChance *= 2;
                    }
                } else {
                    if (side == LAND_SIDE_PARTY && (g_landUnits[0][i].flags & LUF_Firing)) {
                        QueuePlaySound2D(S2D_LandBattle_UnitPositionSelected, -1, -1, -1, NULL, -1.0f, -1);
                        g_landCombatResolveTime = 0;
                    }
                    unit.flags &= ~LUF_Firing;
                    enemy.flags &= ~LUF_UnderFire;
                }
                if (unit.targetDistance < LAND_CELL_SIZE) {
                    if ((attacking
                         || (unit.destX == 0 && side == LAND_SIDE_PARTY
                             && g_landUnitTypes[g_landUnits[0][i].type].range != 0
                             && !(g_landUnits[0][i].flags & LUF_UnderFire)))
                        && unit.destX == 0 && abs(targetHeading - unit.figureHeading[0]) > s_headingTolerance) {
                        unit.figureHeading[0] = targetHeading;
                    }
                    if (unit.flags & LUF_Charging) {
                        inMelee = 1;
                        attacking = 1;
                        if (abs(targetHeading - unit.figureHeading[0]) > s_headingTolerance) {
                            unit.figureHeading[0] = targetHeading;
                        }
                        hitChance = g_landUnitTypes[unit.type].melee * 4;
                        if (unit.targetDistance < LAND_CELL_SIZE / 3) {
                            unit.destX = 0;
                        }
                        if (unit.type == LUT_Cavalry && GetLandTerrain(unit.figureX[0], unit.figureY[0]) == LT_Forest) {
                            hitChance /= 3;
                        }
                    }
                }

                // The breakdown of the fight, drawn at the target.
                int screenX;
                int screenY;
                if (unit.flags & LUF_Firing) {
                    int moves = type.moves;
                    int spare = unit.savedMoves;
                    if (spare < 0) {
                        spare = 0;
                    }
                    if (spare > moves - 1) {
                        spare = moves - 1;
                    }
                    attack = (int)(type.firepower * 3.6666667f * (moves + spare) * (120.0f - unit.panic)
                                   * 0.0083333338f
                                   * ((float)((type.range + 2) * 2 * LAND_CELL_SIZE - unit.targetDistance)
                                      / (type.range * 2 * LAND_CELL_SIZE + LAND_CELL_SIZE / 2)));
                    if (attack < 3) {
                        attack = 3;
                    } else if (attack > 60) {
                        attack = 60;
                    }
                    WorldToScreen(enemy.figureX[0], enemy.figureY[0], enemy.height, &screenX, &screenY);
                    if (GetLandTerrainAtCell(enemy.gridX, enemy.gridY) == LT_Forest) {
                        attack /= 2;
                        g_textFormatter.SetText("Cover: /2");
                        g_hudTextSize = s_landNoteSize;
                        DrawHudTextCentred(g_strBuffer, screenX,
                                           screenY - ((g_gameFlags & GF_CloseView) ? 40 : 60) + 16, s_landNoteColour,
                                           NULL);
                    }
                    if (enemy.flags & LUF_UnderFire) {
                        g_textFormatter.SetText("Damage:+@NUM%", attack);
                        g_hudTextSize = s_landNoteSize;
                        DrawHudTextCentred(g_strBuffer, screenX, screenY - ((g_gameFlags & GF_CloseView) ? 40 : 60),
                                           s_landNoteColour, NULL);
                    }
                    g_cameraAimX = (unit.figureX[0] + enemy.figureX[0] - LAND_CELL_SIZE) / 2;
                    g_cameraAimY = (unit.figureY[0] + enemy.figureY[0]) / 2;
                }
                int panicEdge;
                if (unit.flags & LUF_Engaged) {
                    attack = g_landUnitTypes[unit.type].melee;
                    defend = g_landUnitTypes[enemy.type].melee;
                    if (enemy.type == LUT_Cavalry) {
                        defend /= 2;
                    }
                    panicEdge = unit.panic - enemy.panic;
                    int enemyGround = (int)g_pLandscapeManager->GetGroundHeight(true, (float)enemy.x,
                                                                                  (float)enemy.y, false);
                    int heightEdge = (int)g_pLandscapeManager->GetGroundHeight(true, (float)unit.x, (float)unit.y,
                                                                                 false)
                                     - enemyGround;

                    HudTextDrawer draw;
                    WorldToScreen(enemy.figureX[0], enemy.figureY[0], enemy.height, &screenX, &screenY);
                    if (enemy.figureY[0] < unit.figureY[0]) {
                        draw = DrawHudTextRight;
                        screenX -= s_landNoteBeside;
                    } else {
                        draw = DrawHudTextLeft;
                        screenX += s_landNoteBeside;
                    }
                    screenY -= s_landNoteAbove;
                    g_textFormatter.SetText("@LAND_PARTY", unit.type);
                    g_hudTextSize = s_landNoteSize;
                    draw(g_strBuffer, screenX, screenY - 16, -1, NULL);
                    g_textFormatter.SetText("Attack:@NUM", attack);
                    draw(g_strBuffer, screenX, screenY, -1, NULL);
                    screenY += s_landNoteLine;
                    int angle = (unit.facing + 4 - enemy.facing) & 7;
                    if (angle >= 4) {
                        angle -= 8;
                    }
                    if (abs(angle) > 1) {
                        g_textFormatter.SetText("Flank Attack! x2");
                        draw(g_strBuffer, screenX, screenY, -1, NULL);
                        screenY += s_landNoteLine;
                        attack *= 2;
                    }
                    if (panicEdge <= -LAND_PANIC_STEP) {
                        g_textFormatter.SetText("Morale +@NUM", panicEdge / -LAND_PANIC_STEP);
                        draw(g_strBuffer, screenX, screenY, -1, NULL);
                        screenY += s_landNoteLine;
                        attack += panicEdge / -20;
                    }
                    if (heightEdge > 100) {
                        int bonus = heightEdge / 100;
                        g_textFormatter.SetText("Height +@NUM", bonus);
                        draw(g_strBuffer, screenX, screenY, -1, NULL);
                        screenY += s_landNoteLine;
                        attack += bonus;
                    }
                    if (unit.type == LUT_Cavalry && GetLandTerrainAtCell(enemy.gridX, enemy.gridY) == LT_Forest) {
                        g_textFormatter.SetText("Forest: /3");
                        draw(g_strBuffer, screenX, screenY, s_landNoteColour, NULL);
                        screenY += s_landNoteLine;
                        attack /= 3;
                    }

                    WorldToScreen(enemy.figureX[0], enemy.figureY[0], enemy.height, &screenX, &screenY);
                    if (enemy.figureY[0] < unit.figureY[0]) {
                        draw = DrawHudTextLeft;
                        screenX += s_landNoteBeside;
                    } else {
                        draw = DrawHudTextRight;
                        screenX -= s_landNoteBeside;
                    }
                    screenY -= s_landNoteAbove;
                    g_textFormatter.SetText("@LAND_PARTY", enemy.type);
                    g_hudTextSize = s_landNoteSize;
                    draw(g_strBuffer, screenX, screenY - 16, -1, NULL);
                    g_textFormatter.SetText("Defend:@NUM", defend);
                    draw(g_strBuffer, screenX, screenY, -1, NULL);
                    screenY += s_landNoteLine;
                    if (enemy.flags & LUF_Ambushed) {
                        g_textFormatter.SetText("Ambush! x2");
                        draw(g_strBuffer, screenX, screenY, -1, NULL);
                        screenY += s_landNoteLine;
                        defend *= 2;
                    }
                    if (panicEdge >= LAND_PANIC_STEP) {
                        g_textFormatter.SetText("Morale +@NUM", panicEdge / LAND_PANIC_STEP);
                        draw(g_strBuffer, screenX, screenY, -1, NULL);
                        screenY += s_landNoteLine;
                        defend += panicEdge / 20;
                    }
                    if (heightEdge < -100) {
                        g_textFormatter.SetText("Height +@NUM", heightEdge / -100);
                        draw(g_strBuffer, screenX, screenY, -1, NULL);
                        screenY += s_landNoteLine;
                        defend += heightEdge / -100;
                    }
                    if (enemy.type == LUT_Cavalry && GetLandTerrainAtCell(enemy.gridX, enemy.gridY) == LT_Forest) {
                        g_textFormatter.SetText("Forest: /3");
                        draw(g_strBuffer, screenX, screenY, s_landNoteColour, NULL);
                        screenY += s_landNoteLine;
                        // The note says a third, as for an attacker; a defender's strength is halved.
                        defend /= 2;
                    }
                    g_cameraAimX = enemy.figureX[0];
                    g_cameraAimY = enemy.figureY[0];
                    // The closer the fight, the longer it is shown.
                    if (g_landCombatResolveTime == 0) {
#ifdef PIRATES_MODERN
                        // Whole ms: a deadline seconds away on the wall clock.
                        g_landCombatResolveTime = (int)GetElapsedTimeMs() + 30000 / (abs(attack - defend) + 3);
#else
                        g_landCombatResolveTime = GetElapsedTimeMs() + 30000 / (abs(attack - defend) + 3);
#endif
                    }
                }

                // Decide the outcome once, when the engagement starts; it is applied when its time is up.
                hitChance += (unit.height - enemy.height) * hitChance * 4 / (targetDistance + LAND_CELL_SIZE / 2);
                if (hitChance < 0) {
                    hitChance = 0;
                }
                short panic = unit.panic;
                if (panic >= LAND_ROUTED) {
                    unit.destX = unit.figureX[0] + (side != LAND_SIDE_PARTY ? LAND_CELL_SIZE : -LAND_CELL_SIZE);
                    unit.destY = unit.figureY[0] + ((i & 1) ? LAND_CELL_SIZE / 4 : -LAND_CELL_SIZE / 4);
                }
                if ((unit.flags & (LUF_Firing | LUF_Engaged)) && !(unit.flags & LUF_Resolved)) {
                    unit.pendingPanic = panic;
                    enemy.pendingPanic = enemy.panic;
                    unit.flags |= LUF_Visible | LUF_StayVisible;
                    enemy.flags |= LUF_Visible | LUF_StayVisible;
                    if (unit.flags & LUF_Firing) {
                        enemy.pendingPanic += rand1(attack / 2) + attack;
                    }
                    if (unit.flags & LUF_Charging) {
                        bool decisive = attack > defend * 2;
                        if (attack < defend) {
                            attack = attack * 2 - defend;
                        } else {
                            defend = defend * 2 - attack;
                        }
                        int attackRoll = rand1(attack << 4);
                        int defendRoll = rand1(defend << 4);
                        if (attackRoll < defendRoll && (g_difficulty != 0 || attack < defend)) {
                            unit.pendingPanic = LAND_ROUTED;
                        } else {
                            enemy.pendingPanic = LAND_ROUTED;
                            if (!decisive) {
                                unit.pendingPanic += (LAND_ROUTED - unit.panic) / 4;
                            }
                        }
                    }
                    unit.flags |= LUF_Resolved;
                }
                if (GetElapsedTimeMs() > g_landCombatResolveTime && (unit.flags & (LUF_Firing | LUF_Engaged))) {
                    if (unit.flags & LUF_Firing) {
                        enemy.panic = enemy.pendingPanic;
                        if (enemy.pendingPanic >= LAND_ROUTED) {
                            PlayLandUnitRoutSound(&enemy, side == LAND_SIDE_PARTY);
                        }
                        unit.stepCounter = LAND_STEPS_DONE;
                        unit.movesLeft = 0;
                    }
                    if (unit.flags & LUF_Charging) {
                        bool decisive = attack > defend * 2;
                        if (attack < defend) {
                            attack = attack * 2 - defend;
                        } else {
                            defend = defend * 2 - attack;
                        }
                        if (unit.pendingPanic == LAND_ROUTED) {
                            unit.panic = LAND_ROUTED;
                            unit.destX = 0;
                            unit.movesLeft = 0;
                            unit.x = -1;
                            unit.stepCounter = LAND_STEPS_DONE;
                            PlayLandUnitRoutSound(&unit, side != LAND_SIDE_PARTY);
                        } else {
                            // The winner takes the cell.
                            enemy.panic = LAND_ROUTED;
                            unit.destX = unit.x = enemy.x;
                            unit.destY = unit.y = enemy.y;
                            unit.gridX = enemy.gridX;
                            unit.gridY = enemy.gridY;
                            if (decisive) {
                                unit.flags &= ~LUF_Engaged;
                            } else {
                                unit.panic += 20;
                                unit.stepCounter = LAND_STEPS_DONE;
                                unit.movesLeft = 0;
                                for (int f = 0; f < LAND_FIGURES_PER_UNIT; f++) {
                                    if (unit.figureX[f] != 0 && unit.figureAnim[f] != LFA_Die) {
                                        unit.figureAnim[f] = LFA_Stagger;
                                        unit.figureAnimTime[f] = rand() % 100;
                                    }
                                }
                            }
                            PlayLandUnitRoutSound(&enemy, side == LAND_SIDE_PARTY);
                        }
                    }
                    unit.flags &= ~(LUF_Firing | LUF_Charging | LUF_Engaged | LUF_Resolved);
                    enemy.flags &= ~(LUF_UnderFire | LUF_Charging | LUF_Ambushed);
                }
            }
        }

        // Move the figures: the leader towards the destination, the others to their places in formation.
        int speed = g_landUnitTypes[unit.type].moves * LAND_CELL_SIZE / 50;
        if (GetLandTerrain(unit.figureX[0], unit.figureY[0]) == LT_Forest) {
            speed = 40;
        }
        int step = speed * 2;
        int aheadX = SafeGetAxisAlignedDistance(unit.heading, 125) + unit.figureX[0];
        int aheadY = SafeGetAxisAlignedDistance(unit.heading + ANGLE_QUARTER_TURN, 125) + unit.figureY[0];
        int slope = (int)g_pLandscapeManager->GetGroundHeight(true, (float)aheadX, (float)aheadY, false)
                    - unit.height;
        if (unit.panic >= LAND_ROUTED) {
            step += 40;
        }
#ifdef PIRATES_MODERN
        // The step a tick (the slope's term with the tick's length, where the original had the last frame's): the
        // figures stop within it of where they go, as the original's did, and a frame walks its share of it.
        step = (step - LAND_TICK_MS * slope * step / 1000 / 6) / ((unit.flags & LUF_Charging) ? 2 : 3);
#else
        step = (step - g_landTimeStep * slope * step / 1000 / 6) / ((unit.flags & LUF_Charging) ? 2 : 3);
#endif
        if (step < 10) {
            step = 10;
        }
        // Defenders nobody can see close in fast.
        if (side == LAND_SIDE_PARTY || (unit.flags & LUF_Visible) || unit.shownFigures != 0) {
            step += step / 2;
        } else {
            step *= 8;
        }
#ifdef PIRATES_MODERN
        double frameStep = step * ticks;
#endif
        if (unit.destX != 0) {
            int dx = unit.destX - unit.figureX[0];
            int dy = unit.destY - unit.figureY[0];
            if (GetRoughDistanceFromComponents(dx, dy) < step) {
                unit.destX = 0;
                if (side == LAND_SIDE_PARTY && !(g_landHintsShown & LAND_HINT_GOAL) && g_difficulty == 0
                    && g_landPlacingTroops == 0) {
                    g_landHintsShown |= LAND_HINT_GOAL;
                    g_textFormatter.SetText("Your goal is to defeat the enemy and reach the city gates.\n");
                    WordWrap(LAND_MESSAGE_LINE_LENGTH, 0);
                    strcpy(g_landMessage, g_strBuffer);
                    g_landMessageTimer = LAND_HINT_FRAMES;
                }
            } else {
                unit.heading = unit.figureHeading[0] = GetHeadingFromVector(dx, dy);
            }
            if (unit.panic < LAND_ROUTED) {
                g_landCombatActive = 1;
            }
        }
        unit.liveFigures = 0;
        for (int f = 0; f < LAND_FIGURES_PER_UNIT; f++) {
            if (unit.figureX[f] == 0) {
                continue;
            }
            if (unit.figureAnim[f] == LFA_Die) {
                int lastFrame = (int)(g_landUnitModels[unit.type][0]->GetAnimationDuration(LFA_Die) * 1000.0f) - 1;
#ifdef PIRATES_MODERN
                int time = unit.figureAnimTime[f] + RoundFrameShare(frameMs);
#else
                int time = unit.figureAnimTime[f] + g_landTimeStep;
#endif
                if (time < 0) {
                    time = 0;
                }
                if (time > lastFrame) {
                    time = lastFrame;
                }
                unit.figureAnimTime[f] = (short)time;
                if (unit.figureAnimTime[f] == lastFrame) {
                    unit.figureX[f] = 0;
                }
                continue;
            }
            unit.liveFigures++;
            int goalX;
            int goalY;
            if (f == 0) {
                goalX = unit.destX;
                goalY = unit.destY;
            } else {
                GetFormationPosition(unit.type, side == LAND_SIDE_PARTY, unit.figureHeading[0], unit.figureX[0],
                                     unit.figureY[0], f, &goalX, &goalY);
            }
            int dx = goalX - unit.figureX[f];
            int dy = goalY - unit.figureY[f];
            int distance = GetRoughDistanceFromComponents(dx, dy);
            if (goalX == 0) {
                distance = 0;
            }
#ifdef PIRATES_MODERN
            // The original's per-frame terms (f * 3, which sets the figures' paces apart) as a frame's share.
            double advance;
            if (unit.figureAnim[f] == LFA_Walk) {
                advance = frameMs * 5 / 2 - (frameMs * 3 / 2 + f * 3 * ticks) * slope * 8 / 1000 + f * 3 * ticks;
            } else {
                advance = frameMs + f * 3 * ticks;
            }
            if (GetLandTerrain(unit.figureX[0], unit.figureY[0]) == LT_Forest) {
                advance -= frameMs / 4;
            }
            if (unit.panic >= LAND_ROUTED) {
                advance += frameMs / 2;
            }
            unit.figureAnimTime[f] += RoundFrameShare(advance);
#else
            int timeStep = g_landTimeStep;
            if (unit.figureAnim[f] == LFA_Walk) {
                unit.figureAnimTime[f] += timeStep * 5 / 2 - (timeStep * 3 / 2 + f * 3) * slope * 8 / 1000 + f * 3;
            } else {
                unit.figureAnimTime[f] += timeStep + f * 3;
            }
            if (GetLandTerrain(unit.figureX[0], unit.figureY[0]) == LT_Forest) {
                unit.figureAnimTime[f] -= timeStep / 4;
            }
            if (unit.panic >= LAND_ROUTED) {
                unit.figureAnimTime[f] += timeStep / 2;
            }
#endif
            if (unit.figureAnimTime[f] < 0) {
                unit.figureAnimTime[f] = 0;
            }
#ifdef PIRATES_MODERN
            // A figure out of place walks its share of the step, no further than its place; one standing sets off
            // with a step at the original's odds a tick.
            if (distance >= step && unit.figureAnim[f] != LFA_Stagger) {
                bool walking = unit.figureAnim[f] == LFA_Walk || f == 0;
                if (walking || ChanceOverFrame(1.0 / 6, ticks)) {
                    int move = walking ? RoundFrameShare(frameStep) : step;
                    if (move > distance) {
                        move = distance;
                    }
                    int heading = GetHeadingFromVector(dx, dy);
                    unit.figureHeading[f] = heading;
                    unit.figureX[f] += SafeGetAxisAlignedDistance(heading, move);
                    unit.figureY[f] += SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, move);
#else
            if (distance >= step && unit.figureAnim[f] != LFA_Stagger) {
                if (unit.figureAnim[f] == LFA_Walk || rand() % 6 == 0 || f == 0) {
                    int heading = GetHeadingFromVector(dx, dy);
                    unit.figureHeading[f] = heading;
                    unit.figureX[f] += SafeGetAxisAlignedDistance(heading, step);
                    unit.figureY[f] += SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, step);
#endif
                    if (unit.figureAnim[f] != LFA_Walk) {
                        unit.figureAnimTime[f] = 0;
                    }
                    unit.figureAnim[f] = LFA_Walk;
                    unit.flags |= LUF_Moving;
                }
                continue;
            }

            unit.figureHeading[f] = unit.figureHeading[0];
            int fightAnim;
            switch (unit.type) {
            case LUT_Gunmen:
            case LUT_Soldiers:
            case LUT_NativeArchers:
            case LUT_Officers:
                if (inMelee && g_landUnitTypes[unit.type].range != 0) {
                    fightAnim = LFA_Fight + 1;
                    break;
                }
                // fall through
            case LUT_Cavalry:
                fightAnim = LFA_Fight;
                break;
            default:
                if (inMelee && g_landUnitTypes[unit.type].range != 0) {
                    fightAnim = LFA_Fight + 1;
                } else {
                    fightAnim = LFA_Fight + f % 4;
                }
            }
            if (attacking) {
                // A figure's firing cycle: aim (the shoot animation), wait out the reload, then the attack
                // animation, in which the shot or blow lands.
#ifdef PIRATES_MODERN
                // figureReload is the cycle's time in ms (the original's ticks, which it took for 30 ms each).
                int cycle = unit.figureReload[f];
                unit.figureHeading[f] = targetHeading;
                int reloadTime = cycle + RoundFrameShare(frameMs);
                unit.figureReload[f] = (short)(reloadTime < SHRT_MAX ? reloadTime : SHRT_MAX);
#else
                short reload = unit.figureReload[f];
                int cycle = reload * 30;
                unit.figureHeading[f] = targetHeading;
                unit.figureReload[f] = reload + 1;
#endif
                int aimTime = (int)(g_landUnitModels[unit.type][0]->GetAnimationDuration(LFA_Shoot) * 1000.0f);
                if (cycle == 0) {
                    unit.flags &= ~(LUF_FigureFired << f);
                }
                if (inMelee) {
                    cycle += aimTime;
                }
                if (cycle < aimTime) {
                    unit.figureAnim[f] = LFA_Shoot;
                    unit.figureAnimTime[f] = cycle;
                } else if (cycle < g_landUnitTypes[unit.type].reload * 500) {
                    unit.figureAnim[f] = LFA_Shoot;
                    unit.figureAnimTime[f] = aimTime - 1;
                    if (aimTime == 0) {
                        unit.figureAnim[f] = fightAnim;
                        unit.figureAnimTime[f] = 0;
                    }
                } else {
                    cycle -= g_landUnitTypes[unit.type].reload * 500;
                    int strikeTime = (int)(g_landUnitModels[unit.type][0]->GetAnimationDuration(fightAnim) * 1000.0f);
                    if (cycle < strikeTime) {
                        unit.figureAnimTime[f] = cycle;
                        unit.figureAnim[f] = fightAnim;
                        LandUnit& enemy = g_landUnits[1 - side][target];
                        enemy.flags |= LUF_UnderFire;
                        unsigned int fired = LUF_FigureFired << f;
                        if (unit.flags & fired) {
                            continue;
                        }
                        PlayLandUnitFireSound(&unit, f, inMelee != 0);
                        unit.flags |= fired | LUF_Visible | LUF_StayVisible;
                        g_landHintsShown = LAND_ALL_HINTS;
                        unit.lastSeenX = unit.figureX[0];
                        unit.lastSeenY = unit.figureY[0];
#ifdef PIRATES_MODERN
                        // Cheat (cheats/CheatCommands.h): the party's units lose no men.
                        if (rand1(inMelee ? 100 : 20) < hitChance
                            && (LAND_ROUTED - enemy.pendingPanic) / 13 + 1 < enemy.figures
                            && !(side != LAND_SIDE_PARTY && g_bCheatImmortal)) {
#else
                        if (rand1(inMelee ? 100 : 20) < hitChance
                            && (LAND_ROUTED - enemy.pendingPanic) / 13 + 1 < enemy.figures) {
#endif
                            int victim;
                            int tries = 0;
                            do {
                                victim = rand() % LAND_FIGURES_PER_UNIT;
                                if (++tries >= 100) {
                                    goto nextFigure;
                                }
                            } while (enemy.figureAnim[victim] == LFA_Die || enemy.figureX[victim] == 0 || victim == 0);
                            enemy.figureAnim[victim] = LFA_Die;
                            enemy.figureFadeOut[victim] = 1;
                            enemy.figureAnimTime[victim] = 0;
                            enemy.figureHeading[victim] = rand() % 360 * ANGLE_DEGREES(1);
                            PlayLandFigureDeathSound(&enemy, victim);
#ifdef PIRATES_MODERN
                            // The pad: one of the party's men falls.
                            if (side != LAND_SIDE_PARTY) {
                                PulseGamepadRumble(0.5f, 150);
                            }
#endif
                            if (enemy.figures > 2) {
                                enemy.figures--;
                            }
                        }
                    } else {
                        cycle -= strikeTime;
                        if (inMelee) {
                            unit.figureReload[f] = 0;
                        }
                        if (cycle < aimTime) {
                            unit.figureAnim[f] = LFA_Shoot;
                            unit.figureAnimTime[f] = aimTime - cycle - 1;
#ifdef PIRATES_MODERN
                        } else if (cycle >= g_landUnitTypes[unit.type].reload * 800 && ChanceOverFrame(1.0 / 16, ticks)) {
#else
                        } else if (cycle >= g_landUnitTypes[unit.type].reload * 800 && rand() % 16 == 0) {
#endif
                            unit.figureReload[f] = 0;
                        } else {
                            unit.figureAnim[f] = LFA_Shoot;
                            unit.figureAnimTime[f] = 0;
                        }
                    }
                }
            } else {
                short anim = unit.figureAnim[f];
                if (anim == LFA_Idle || anim == LFA_Stagger) {
                    int animTime = (int)(g_landUnitModels[unit.type][0]->GetAnimationDuration(anim) * 1000.0f);
                    if (unit.figureAnimTime[f] > animTime) {
                        unit.figureAnim[f] = LFA_Stand;
                        unit.figureAnimTime[f] = 0;
                    }
                } else {
                    if (anim != LFA_Stand) {
                        unit.figureAnimTime[f] = 0;
                    }
                    unit.figureAnim[f] = LFA_Stand;
                    // Now and then a figure of the selected unit fidgets.
#ifdef PIRATES_MODERN
                    if (side == LAND_SIDE_PARTY && i == g_landSelectedUnit && ChanceOverFrame(1.0 / 50, ticks)
#else
                    if (side == LAND_SIDE_PARTY && i == g_landSelectedUnit && rand() % 50 == 0
#endif
                        && GetLandTerrain(g_landUnits[0][i].figureX[0], g_landUnits[0][i].figureY[0]) != LT_Forest) {
                        g_landUnits[0][i].figureAnim[f] = LFA_Idle;
                        g_landUnits[0][i].figureAnimTime[f] = 0;
                    }
                }
            }
        nextFigure:;
        }
    }
    if (!anyStanding) {
#ifdef PIRATES_MODERN
        g_landBattleOutcome += (side != LAND_SIDE_PARTY ? 1 : -1) * g_landFrameTicks;
#else
        g_landBattleOutcome += side != LAND_SIDE_PARTY ? 1 : -1;
#endif
    }
}

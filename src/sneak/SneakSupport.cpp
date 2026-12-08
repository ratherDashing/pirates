#include "sneak/SneakSupport.h"

#include <NiCamera.h>
#include <NiPoint3.h>
#include <stdlib.h>
#include <string.h>

#include "audio/AudioControl.h"
#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "core/Angles.h"
#include "core/FrameTime.h"
#include "game/GameGlobals.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "platform/MovieAndGamepad.h"
#include "render/CameraOrbit.h"
#include "render/HudDraw.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#ifdef PIRATES_LINUX
#include "platform/SdlHost.h"
#endif

SneakActor g_sneakActors[SNEAK_ACTOR_COUNT];
SneakTownsperson g_sneakTownspeople[SNEAK_TOWNSPERSON_COUNT];
char g_sneakMap[SNEAK_MAP_SIZE][SNEAK_MAP_SIZE];
int g_sneakPatrolCost[SNEAK_MAP_SIZE][SNEAK_MAP_SIZE];
char g_sneakReached[SNEAK_MAP_SIZE][SNEAK_MAP_SIZE];
char g_sneakCrowd[SNEAK_MAP_SIZE][SNEAK_MAP_SIZE];

SceneModel* g_sneakTownspersonModels[SNEAK_TOWNSPERSON_TYPES];
SceneModel* g_sneakGuardModels[SNEAK_ACTOR_COUNT];
SceneModel* g_sneakPlayerModel;

int g_sneakAnimPlayerCaughtLoop;
int g_sneakAnimPlayerCaught;
int g_sneakAnimGuardArrest;
int g_sneakAnimGuardKnockedOut;
int g_sneakAnimGuardRun;
int g_sneakAnimGuardSpot;
int g_sneakAnimGuardTurnLeftAlert;
int g_sneakAnimGuardTurnRightAlert;
int g_sneakAnimGuardTurnLeft;
int g_sneakAnimGuardTurnRight;
int g_sneakAnimGuardLookAlert;
int g_sneakAnimGuardLook;
int g_sneakAnimGuardComeTo;
int g_sneakAnimPlayerStalk;
int g_sneakAnimPlayerKnockOut;
int g_sneakAnimPlayerBack;
int g_sneakAnimPlayerWalk;
int g_sneakAnimPlayerTurnLeft;
int g_sneakAnimPlayerTurnRight;
int g_sneakAnimPlayerStand;
int g_sneakAnimPlayerRun;
int g_sneakAnimPlayerHide = 40;
int g_sneakAnimPlayerUnhide = 41;
int g_sneakAnimGuardWalk = 4;

int g_sneakIdleEndLength;
int g_sneakIdleLoopLength;
int g_sneakIdleStartLength;
#ifdef PIRATES_MODERN
double g_sneakIdleTime;
#else
int g_sneakIdleTime;
#endif

int g_sneakNearestGuardDistance;
int g_sneakLastNearestGuardDistance;
int g_sneakPlayerCellY;
int g_sneakPlayerCellX;
int g_sneakAlert;
int g_sneakSpottedTime;
int g_sneakFloodLimit;
int g_sneakCaughtTime;
int g_sneakFrame;

int g_sneakExitX;
int g_sneakExitY;
int g_sneakShownExitX;
int g_sneakShownExitY;
int g_sneakExitMarkerX;
int g_sneakExitMarkerY;
int g_sneakExitMarkerFade;
int g_sneakExitMarkerFadeStep;

int g_sneakMansionCellX;
int g_sneakMansionCellY;
int g_sneakTavernCellX;
int g_sneakTavernCellY;

int g_sneakHideCellX;
int g_sneakHideCellY;
int g_sneakHideHeading;

int g_sneakCameraDistance;
int g_sneakCameraYaw;
int g_sneakStalking;
int g_sneakStalkSwing;
int g_sneakUnused;
int g_sneakAlertMusic;

static const char* const s_sneakInputSection = "Sneak";
// An axis counts as pushed beyond this.
static const float s_sneakAxisThreshold = 0.5f;

static const int s_sneakTurnAcceleration = ANGLE_DEGREES(0.5);  // per update, per update
static const int s_sneakMaxTurnRate = ANGLE_DEGREES(5);        // per update
static const int s_sneakClimbDistance = 1120;
// The player climbs a wall only when heading this close to straight at it.
static const int s_sneakClimbAngle = ANGLE_DEGREES(15);
static const int s_sneakGuardTurnAcceleration = ANGLE_DEGREES(1);
static const int s_sneakGuardMaxTurnRate = ANGLE_DEGREES(10);
// A knocked-out guard stays down this long (ms) before its animation even starts.
static const int s_sneakKnockedOutTime = 1050;

// Ranges from the player, in position units.
static const int s_sneakChatRange = 750;                  // townspeople meeting
static const int s_sneakKnockOutRange = 500;              // a guard crept up on from behind
static const int s_sneakArrestRange = 1250;
static const int s_sneakHearRange = 2000;                 // a guard notices the player moving about behind it
static const int s_sneakStalkRange = 3000;
// A guard is moved nearer only while none is this close to the player.
static const int s_sneakGuardsCloseRange = 2000;
static const int s_sneakNoGuardNear = 0xffff;             // g_sneakNearestGuardDistance before the guards' update

// g_sneakAlert: each sighting adds to it (while it is below the cap); from the full alert on, guards run flat out
// and stop marking the streets they take.
static const int s_sneakAlertPerSighting = 200;
static const int s_sneakAlertSightingCap = 700;
static const int s_sneakFullAlert = 500;
static const int s_sneakSpottedTime = 100;                // updates
static const int s_sneakCaughtTime = 100;                 // updates from the arrest to the end of the game

// Standing still this long (ms) starts the idle animation.
static const int s_sneakIdleDelay = 1500;
static const int s_sneakHideCameraDistance = 14000;
// Guards are placed and moved this many cells in from the map's edges.
static const int s_sneakGuardMargin = 4;

#ifdef PIRATES_MODERN
// This update's frame in the original's updates (SNEAK_TICK_MS), and the whole updates it completes: the counters that
// went down by one an update go down by those.
static double s_sneakTicks;
static double s_sneakTickCarry;
static int s_sneakWholeTicks;
static int s_sneakLastFrame;                              // g_sneakFrame at the last update
// The fractions of a unit carried from frame to frame: of the steps along a heading (x and y) and of the townspeople's
// walk. The animation times are exact (SneakActor::animationTime, SneakTownsperson::animationTime, g_sneakIdleTime).
static double s_sneakActorCarryX[SNEAK_ACTOR_COUNT];
static double s_sneakActorCarryY[SNEAK_ACTOR_COUNT];
static double s_sneakTownspersonStepCarry[SNEAK_TOWNSPERSON_COUNT];
static double s_sneakFadeCarry;
// SafeGetAxisAlignedDistance at this length, for a step's fraction along a heading.
static const int s_sneakUnitDistance = 16384;
// The player's turn rate tops out where the original's did: the first whole number of accelerations past the maximum.
static const int s_sneakTopTurnRate =
    (s_sneakMaxTurnRate + s_sneakTurnAcceleration - 1) / s_sneakTurnAcceleration * s_sneakTurnAcceleration;

// A step of `distance` along `heading` over this frame, in whole units, the fractions carried for the actor.
static __forceinline void SneakStepOverFrame(int index, int heading, int distance, int& x, int& y)
{
    double share = distance * s_sneakTicks / s_sneakUnitDistance;
    double moveX = SafeGetAxisAlignedDistance(heading, s_sneakUnitDistance) * share + s_sneakActorCarryX[index];
    double moveY =
        SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, s_sneakUnitDistance) * share + s_sneakActorCarryY[index];
    x = (int)floor(moveX);
    y = (int)floor(moveY);
    s_sneakActorCarryX[index] = moveX - x;
    s_sneakActorCarryY[index] = moveY - y;
}

// Counts down by this frame's whole updates, to 0.
static __forceinline void CountDownOverFrame(int& counter)
{
    counter -= s_sneakWholeTicks;
    if (counter < 0) {
        counter = 0;
    }
}
#endif

static __forceinline int SneakPatrolCostAt(int x, int y)
{
#ifdef PIRATES_BUGFIX
    if (!IsInSneakMap(x, y)) {
        return 0;
    }
#endif
    return g_sneakPatrolCost[x][y];
}

void GenerateSneakMap()
{
    memset(g_sneakMap, SNEAK_CELL_BUILDING, sizeof(g_sneakMap));
    // The wall: the outside eats into the edges, deeper toward the corners.
    for (int x = 0; x < SNEAK_MAP_SIZE; x++) {
        int depth = rand() % 3 + abs(x - SNEAK_MAP_SIZE / 2) / 3;
        if (depth == 0) {
            depth = 1;
        }
        for (int i = 0; i < depth; i++) {
            g_sneakMap[x][SNEAK_MAP_SIZE - 1 - i] = SNEAK_CELL_OUTSIDE;
        }
    }
    for (int y = 0; y < SNEAK_MAP_SIZE; y++) {
        int fromMiddle = abs(y - SNEAK_MAP_SIZE / 2) / 3;
        int depth = rand() % 3 + fromMiddle;
        if (depth == 0) {
            depth = 1;
        }
        for (int i = 0; i < depth; i++) {
            g_sneakMap[i][y] = SNEAK_CELL_OUTSIDE;
        }
        depth = rand() % 3 + fromMiddle;
        if (depth == 0) {
            depth = 1;
        }
        for (int i = 0; i < depth; i++) {
            g_sneakMap[SNEAK_MAP_SIZE - 1 - i][y] = SNEAK_CELL_OUTSIDE;
        }
    }
    // Blocks of 2 by 2 on a 3-cell grid: one touched by the outside is cleared with the ground round it.
    for (int x = 2; x < SNEAK_MAP_SIZE; x += 3) {
        for (int y = 2; y < SNEAK_MAP_SIZE; y += 3) {
            char cell = g_sneakMap[x][y];
            if (cell == SNEAK_CELL_OUTSIDE) {
                for (int i = x - 1; i <= x + 2; i++) {
                    for (int j = y - 1; j <= y + 2; j++) {
                        if (IsInSneakMap(i, j)) {
                            g_sneakMap[i][j] = SNEAK_CELL_OUTSIDE;
                        }
                    }
                }
            } else {
                for (int i = x; i <= x + 1; i++) {
                    for (int j = y; j <= y + 1; j++) {
                        if (IsInSneakMap(i, j)) {
                            g_sneakMap[i][j] = cell;
                        }
                    }
                }
            }
        }
    }
    // Streets out from the grid's crossings: full ones near the middle, patchy ones far out.
    for (int x = 1; x < SNEAK_MAP_SIZE; x += 3) {
        for (int y = 1; y < SNEAK_MAP_SIZE; y += 3) {
            if (g_sneakMap[x][y] == SNEAK_CELL_OUTSIDE) {
                continue;
            }
            for (int dir = DIR_N; dir < DIR_COUNT; dir += 2) {
                int length = rand() % 3 + 1;
                int fromMiddle = GetRoughDistanceFromComponents(x - SNEAK_MAP_SIZE / 2, y - SNEAK_MAP_SIZE / 2);
                if (fromMiddle < 5) {
                    length = 3;
                }
                if (fromMiddle > 12) {
                    length = rand() % 4;
                }
                int i = x;
                int j = y;
                for (int n = 0; n < length; n++) {
                    if (IsInSneakMap(i, j)) {
                        g_sneakMap[i][j] = SNEAK_CELL_STREET;
                    }
                    i += g_dirToXOffset[dir];
                    j += g_dirToYOffset[dir];
                }
            }
        }
    }
    // The Governor's mansion, with a street round it.
    for (int x = 24; x >= 20; x--) {
        for (int y = 20; y <= 24; y++) {
            g_sneakMap[x][y] = SNEAK_CELL_BUILDING;
        }
    }
    g_sneakExitX = SNEAK_NO_EXIT;
    g_sneakShownExitX = SNEAK_NO_EXIT;
    for (int x = 24; x >= 18; x--) {
        g_sneakMap[x][19] = SNEAK_CELL_STREET;
        g_sneakMap[x][25] = SNEAK_CELL_STREET;
    }
    for (int y = 24; y >= 18; y--) {
        g_sneakMap[19][y] = SNEAK_CELL_STREET;
        g_sneakMap[25][y] = SNEAK_CELL_STREET;
    }
    g_sneakTavernCellX = 27;
    g_sneakTavernCellY = 30;
    g_sneakMansionCellX = 22;
    g_sneakMansionCellY = 19;
    g_sneakExitMarkerFade = 0;
    g_sneakUnused = 0;
    g_sneakStalking = 0;
    g_sneakStalkSwing = 0;
    // The tavern's streets.
    for (int i = 0; i < 4; i++) {
        g_sneakMap[26 + i][31] = SNEAK_CELL_STREET;
        g_sneakMap[26 + i][28] = SNEAK_CELL_STREET;
        g_sneakMap[28][29 + i] = SNEAK_CELL_STREET;
        g_sneakMap[25][29 + i] = SNEAK_CELL_STREET;
    }
}

void FloodSneakMap(int x, int y, int distance)
{
    char cell = SneakMapAt(x, y);
    if (cell == SNEAK_CELL_BUILDING || cell == SNEAK_CELL_OUTSIDE) {
        return;
    }
    if (g_sneakFloodLimit == -1) {
        if (g_sneakReached[x][y] != 0) {
            return;
        }
    } else if (distance > g_sneakFloodLimit || g_sneakPatrolCost[x][y] <= distance) {
        return;
    }
    if (!IsInSneakMap(x, y)) {
        return;
    }
    g_sneakReached[x][y] = 1;
    if (g_sneakFloodLimit != -1) {
        g_sneakPatrolCost[x][y] = distance;
    }
    for (int dir = DIR_N; dir < DIR_COUNT; dir += 2) {
        FloodSneakMap(x + g_dirToXOffset[dir], y + g_dirToYOffset[dir], distance + 1);
    }
}

void UpdateSneakTownspeople()
{
    memset(g_sneakCrowd, 0, sizeof(g_sneakCrowd));
    for (int i = 0; i < SNEAK_TOWNSPERSON_COUNT; i++) {
        SneakTownsperson& person = g_sneakTownspeople[i];
        if (person.type == 0) {
            continue;
        }
        g_sneakCrowd[SneakCell(person.x)][SneakCell(person.y)] |= 1;
        int speed = SNEAK_CELL_SIZE / (i % 10 + 50);
        int duration = g_sneakTownspersonModels[person.type]->GetAnimationKeyTimeMs(person.animation, NULL);
#ifdef PIRATES_MODERN
        person.animationTime += 50 * s_sneakTicks;
#else
        person.animationTime += 50;
#endif
        if (person.partner != SNEAK_NO_PARTNER) {
            SneakTownsperson& partner = g_sneakTownspeople[person.partner];
#ifdef PIRATES_MODERN
            // One chance in ten an update, as often a second at any frame rate.
            if (person.animation == TPA_STAND && partner.animation == TPA_STAND && ChanceOverFrame(0.1, s_sneakTicks)) {
#else
            if (person.animation == TPA_STAND && partner.animation == TPA_STAND && rand() % 10 == 0) {
#endif
                person.animation = TPA_CHAT;
                person.animationTime = 0;
            }
            if (person.animationTime >= duration) {
                if (person.animation == TPA_CHAT && rand() % 4 == 0) {
                    partner.animation = TPA_WALK;
                    person.animation = TPA_WALK;
                    partner.partner = SNEAK_NO_PARTNER;
                    person.partner = SNEAK_NO_PARTNER;
                    person.flags |= STF_JUST_PARTED;
                    partner.flags |= STF_JUST_PARTED;
                } else {
                    person.animation = TPA_STAND;
                }
                person.animationTime = 0;
            }
        }
        if (person.animation != TPA_WALK) {
            continue;
        }
        // Someone near, coming the other way, a little off to the left: stop and talk.
        if (!(person.flags & STF_JUST_PARTED)) {
            for (int j = g_sneakFrame & 7; j < SNEAK_TOWNSPERSON_COUNT; j++) {
                SneakTownsperson& other = g_sneakTownspeople[j];
                if (other.type == 0 || other.partner != SNEAK_NO_PARTNER) {
                    continue;
                }
                int dx = other.x - person.x;
                int dy = other.y - person.y;
                if (GetRoughDistanceFromComponents(dx, dy) < s_sneakChatRange && other.direction == (person.direction ^ DIR_S)
                    && GetDirectionFromVector(dx, dy) == ((person.direction - 1) & 7)) {
                    person.partner = j;
                    other.partner = i;
                    person.animation = TPA_STAND;
                    other.animation = TPA_STAND;
                    other.animationTime = 0;
                    person.animationTime = 0;
                    break;
                }
            }
        }
        int cellX = SneakCell(person.x);
        int cellY = SneakCell(person.y);
        if (g_sneakMap[SneakCell(person.x + g_dirToXOffset[person.direction] * (SNEAK_CELL_SIZE / 3))]
                      [SneakCell(person.y + g_dirToYOffset[person.direction] * (SNEAK_CELL_SIZE / 3))] == SNEAK_CELL_BUILDING) {
            int dir;
            do {
                dir = rand() % 4 * 2;
                person.direction = dir;
            } while (g_sneakMap[cellX + g_dirToXOffset[dir]][cellY + g_dirToYOffset[dir]] == SNEAK_CELL_BUILDING);
            // A quarter cell to the right of the cell's middle.
            int left = (dir - 2) & 7;
            person.x = cellX * SNEAK_CELL_SIZE - g_dirToXOffset[left] * SNEAK_CELL_SIZE / 4;
            person.y = cellY * SNEAK_CELL_SIZE - g_dirToYOffset[left] * SNEAK_CELL_SIZE / 4;
        } else {
#ifdef PIRATES_MODERN
            speed = SneakStepsOverFrame(speed, s_sneakTicks, s_sneakTownspersonStepCarry[i]);
#endif
            person.x += g_dirToXOffset[person.direction] * speed;
            person.y += g_dirToYOffset[person.direction] * speed;
            if (cellX != SneakCell(person.x)) {
                person.flags &= ~STF_JUST_PARTED;
            }
            if (cellY != SneakCell(person.y)) {
                person.flags &= ~STF_JUST_PARTED;
            }
        }
    }
}

static __forceinline void UpdateSneakPlayer()
{
    SneakActor& player = g_sneakActors[SNEAK_PLAYER];
    int duration = g_sneakPlayerModel->GetAnimationKeyTimeMs(player.animation, NULL);
#ifdef PIRATES_MODERN
    int advance = 0;
    if (player.animation == g_sneakAnimPlayerTurnRight || player.animation == g_sneakAnimPlayerTurnLeft) {
        duration /= 4;
        advance = 20;
    }
    if (player.flags & (SPF_RUNNING | SPF_CLIMBING)) {
        advance += 25;
    } else {
        advance += g_sneakStalking != 0 ? 60 : 40;
    }
    player.animationTime += advance * s_sneakTicks;
#else
    if (player.animation == g_sneakAnimPlayerTurnRight || player.animation == g_sneakAnimPlayerTurnLeft) {
        duration /= 4;
        player.animationTime += 20;
    }
    if (player.flags & (SPF_RUNNING | SPF_CLIMBING)) {
        player.animationTime += 25;
    } else {
        player.animationTime += g_sneakStalking != 0 ? 60 : 40;
    }
#endif
    int previous = player.animation;
    if (g_sneakCaughtTime != 0) {
        if (player.animation != g_sneakAnimPlayerCaught && player.animation != g_sneakAnimPlayerCaughtLoop) {
            player.flags &= ~SPF_RUNNING;
            player.animationTime = 0;
            player.animation = g_sneakAnimPlayerCaught;
        }
        if (player.animation == g_sneakAnimPlayerCaught
            && player.animationTime > g_sneakPlayerModel->GetAnimationKeyTimeMs(g_sneakAnimPlayerCaught, NULL)) {
            player.animation = g_sneakAnimPlayerCaughtLoop;
            player.animationTime = 0;
        }
#ifdef PIRATES_MODERN
        g_sneakCaughtTime += s_sneakWholeTicks;
        if (g_sneakCaughtTime > s_sneakCaughtTime) {
#else
        if (++g_sneakCaughtTime > s_sneakCaughtTime) {
#endif
            g_sneakAlert = SNEAK_ALERT_CAUGHT;
        }
        g_gameFlags |= GF_CloseUpCamera;
        goto animationDone;
    }
    g_gameFlags &= ~GF_CloseUpCamera;
    if (player.flags & SPF_KNOCKING_OUT) {
        if (player.animationTime > 250) {
            g_gameFlags |= GF_CloseUpCamera;
        }
        previous = player.animation = g_sneakAnimPlayerKnockOut;
        player.flags &= ~(SPF_MOVING | SPF_RUNNING);
        goto animationDone;
    }
    if (player.flags & SPF_CLIMBING) {
        previous = player.animation = SPA_CLIMB;
        player.flags &= ~(SPF_MOVING | SPF_RUNNING);
        if (player.animationTime < duration) {
            goto animationDone;
        }
        // Over the top: down on the far side.
        player.flags &= ~SPF_CLIMBING;
        player.animationTime = 0;
        player.x += SafeGetAxisAlignedDistance(player.heading, s_sneakClimbDistance);
        player.y += SafeGetAxisAlignedDistance(player.heading + ANGLE_QUARTER_TURN, s_sneakClimbDistance);
    }
    if (player.animation != g_sneakAnimPlayerHide && player.animation != g_sneakAnimPlayerUnhide) {
        player.animation = g_sneakAnimPlayerStand;
    }
    player.flags &= ~(SPF_MOVING | SPF_RUNNING | SPF_BACKWARDS);
    if (player.waitTime == 0) {
        float move = GetInputAxis(INPUT_AXIS_Y, s_sneakInputSection);
        if (move > 0.0f && move > s_sneakAxisThreshold) {
            GamepadInput& pad = g_gamepads.pads[g_activeGamepadPort];
#ifdef PIRATES_LINUX
            if (SdlKeyState(VK_SHIFT) < 0 || pad.channels[GPAD_LEFT_TRIGGER].value != 0.0f
#else
            if (GetAsyncKeyState(VK_SHIFT) < 0 || pad.channels[GPAD_LEFT_TRIGGER].value != 0.0f
#endif
                || pad.channels[GPAD_RIGHT_TRIGGER].value != 0.0f) {
                player.flags |= SPF_RUNNING;
                g_sneakHints |= SH_RUN;
                player.animation = g_sneakAnimPlayerRun;
            } else {
                player.animation = g_sneakAnimPlayerWalk;
            }
            player.flags |= SPF_MOVING;
        } else {
            move = GetInputAxis(INPUT_AXIS_Y, s_sneakInputSection);
            if (move < 0.0f && -move > s_sneakAxisThreshold) {
                player.flags |= SPF_MOVING | SPF_BACKWARDS;
                player.animation = g_sneakAnimPlayerBack;
            } else {
                player.animation = g_sneakAnimPlayerStand;
            }
        }
    } else {
#ifdef PIRATES_MODERN
        CountDownOverFrame(player.waitTime);
#else
        player.waitTime--;
#endif
    }
    if ((player.flags & SPF_MOVING) || player.animation == g_sneakAnimPlayerUnhide) {
        if ((player.flags & SPF_HIDING) && player.animation != g_sneakAnimPlayerUnhide) {
            player.animationTime = 0;
            player.animation = g_sneakAnimPlayerUnhide;
            player.waitTime = 100;
        }
    }
    if (player.flags & SPF_HIDING) {
        if (player.animation == g_sneakAnimPlayerHide
            && player.animationTime >= g_sneakPlayerModel->GetAnimationKeyTimeMs(player.animation, NULL)) {
            int dir = DirectionOfHeading(g_sneakHideHeading);
            player.x = g_sneakHideCellX * SNEAK_CELL_SIZE - g_dirToXOffset[dir] * SNEAK_CELL_SIZE / 10;
            player.y = g_sneakHideCellY * SNEAK_CELL_SIZE - g_dirToYOffset[dir] * SNEAK_CELL_SIZE / 10;
            player.heading = g_sneakHideHeading;
            player.turnRate = 0;
            player.animation = SPA_IDLE;
            player.waitTime = 0;
            g_sneakCameraDistance = s_sneakHideCameraDistance;
            g_sneakCameraYaw = ANGLE_HALF_TURN;
        } else if (player.animation == g_sneakAnimPlayerUnhide) {
            float time = (float)player.animationTime;
            if (player.animationTime >= g_sneakPlayerModel->GetAnimationKeyTimeMs(player.animation, NULL)) {
                int dir = DirectionOfHeading(player.heading);
                int x = g_dirToXOffset[dir] * SNEAK_CELL_SIZE + player.x;
                int y = player.y + g_dirToYOffset[dir] * SNEAK_CELL_SIZE;
                if (SneakMapAt(x / SNEAK_CELL_SIZE, y / SNEAK_CELL_SIZE) != SNEAK_CELL_BUILDING) {
                    player.x = x;
                    player.y = y;
                    player.flags &= ~SPF_HIDING;
                    player.waitTime = 0;
                }
                player.animation = g_sneakAnimPlayerStand;
                g_sneakCameraYaw = 0;
            } else {
                // The camera swings back round behind the player as they come out.
                int length = g_sneakPlayerModel->GetAnimationKeyTimeMs(player.animation, NULL);
                g_sneakCameraYaw = (int)((1.0f - time / length) * 2147483648.0f);
            }
        } else if (player.animation == g_sneakAnimPlayerHide) {
            g_gameFlags |= GF_CloseUpCamera;
        } else {
            player.animation = SPA_IDLE;
        }
    }
    // Standing still plays the idle animation, start then loop; moving off plays its end from the matching point.
#ifdef PIRATES_MODERN
    g_sneakIdleTime += 30 * s_sneakTicks;
#else
    g_sneakIdleTime += 30;
#endif
    if (player.animation == g_sneakAnimPlayerStand) {
        if (g_sneakIdleTime > 0) {
            player.animationTime = g_sneakIdleTime;
            player.animation = SPA_IDLE_START;
#ifdef PIRATES_MODERN
            double intoLoop = g_sneakIdleTime - g_sneakIdleStartLength;
            if (intoLoop >= 0) {
                player.animation = SPA_IDLE;
                g_sneakIdleTime = fmod(intoLoop, g_sneakIdleLoopLength) + g_sneakIdleStartLength;
#else
            int intoLoop = g_sneakIdleTime - g_sneakIdleStartLength;
            if (intoLoop >= 0) {
                player.animation = SPA_IDLE;
                g_sneakIdleTime = intoLoop % g_sneakIdleLoopLength + g_sneakIdleStartLength;
#endif
                player.animationTime = g_sneakIdleTime - g_sneakIdleStartLength;
            }
        }
    } else {
        if (g_sneakIdleTime > 0) {
            if (g_sneakIdleTime < g_sneakIdleStartLength) {
                g_sneakIdleTime = g_sneakIdleStartLength * 2 - g_sneakIdleTime + g_sneakIdleLoopLength;
            } else if (g_sneakIdleTime < g_sneakIdleLoopLength + g_sneakIdleStartLength) {
                g_sneakIdleTime = g_sneakIdleLoopLength + g_sneakIdleStartLength;
            }
            if (g_sneakIdleTime < g_sneakIdleEndLength + g_sneakIdleLoopLength + g_sneakIdleStartLength) {
                player.animationTime = g_sneakIdleTime - g_sneakIdleLoopLength - g_sneakIdleStartLength;
                player.animation = SPA_IDLE_END;
#ifdef PIRATES_MODERN
                g_sneakIdleTime += 10 * s_sneakTicks;
#else
                g_sneakIdleTime += 10;
#endif
                goto idleDone;
            }
        }
        g_sneakIdleTime = -s_sneakIdleDelay;
    }
idleDone:
#ifdef PIRATES_MODERN
    // The turn's acceleration, its decay and the turn itself are per update, scaled to the frame; the decay stops at
    // 0 (the angle units are fine enough that the fractions are not carried).
    if (!(player.flags & SPF_HIDING)) {
        float turn = GetInputAxis(INPUT_AXIS_X, s_sneakInputSection);
        int change = (int)(s_sneakTurnAcceleration * s_sneakTicks);
        if (turn > 0.0f && turn > s_sneakAxisThreshold) {
            if (player.turnRate < s_sneakMaxTurnRate) {
                player.turnRate = player.turnRate + change < s_sneakTopTurnRate ? player.turnRate + change
                                                                                 : s_sneakTopTurnRate;
            }
        } else {
            turn = GetInputAxis(INPUT_AXIS_X, s_sneakInputSection);
            if (turn < 0.0f && -turn > s_sneakAxisThreshold) {
                if (player.turnRate > -s_sneakMaxTurnRate) {
                    player.turnRate = player.turnRate - change > -s_sneakTopTurnRate ? player.turnRate - change
                                                                                     : -s_sneakTopTurnRate;
                }
            } else {
                int decay = (int)(s_sneakMaxTurnRate / 10 * s_sneakTicks);
                player.turnRate = abs(player.turnRate) <= decay ? 0 : player.turnRate - Sign(player.turnRate) * decay;
            }
        }
    }
    player.heading += (int)(player.turnRate * s_sneakTicks);
#else
    if (!(player.flags & SPF_HIDING)) {
        float turn = GetInputAxis(INPUT_AXIS_X, s_sneakInputSection);
        if (turn > 0.0f && turn > s_sneakAxisThreshold) {
            if (player.turnRate < s_sneakMaxTurnRate) {
                player.turnRate += s_sneakTurnAcceleration;
            }
        } else {
            turn = GetInputAxis(INPUT_AXIS_X, s_sneakInputSection);
            if (turn < 0.0f && -turn > s_sneakAxisThreshold) {
                if (player.turnRate > -s_sneakMaxTurnRate) {
                    player.turnRate -= s_sneakTurnAcceleration;
                }
            } else {
                player.turnRate -= Sign(player.turnRate) * s_sneakMaxTurnRate / 10;
            }
        }
    }
    player.heading += player.turnRate;
#endif
    if (player.turnRate != 0 && g_sneakIdleTime < 0) {
        g_sneakIdleTime = -s_sneakIdleDelay;
    }
animationDone:
    if (player.animationTime >= duration || player.animation != previous) {
        player.animationTime = 0;
        if (player.animation == g_sneakAnimPlayerTurnRight) {
            player.heading = (player.heading + 2) % DIR_COUNT;
        }
        if (player.animation == g_sneakAnimPlayerTurnLeft) {
            player.heading = (player.heading + 6) % DIR_COUNT;
        }
        if (player.animation == g_sneakAnimPlayerKnockOut) {
            player.flags &= ~SPF_KNOCKING_OUT;
        }
    }
    if (player.heading == player.targetDirection
        && (player.animation == g_sneakAnimPlayerTurnRight || player.animation == g_sneakAnimPlayerTurnLeft)) {
        if (player.flags & SPF_MOVING) {
            player.animation = (player.flags & SPF_RUNNING) ? g_sneakAnimPlayerRun : g_sneakAnimPlayerWalk;
        } else {
            player.animation = g_sneakAnimPlayerStand;
        }
    }
    if (player.animation == g_sneakAnimPlayerWalk || player.animation == g_sneakAnimPlayerRun
        || player.animation == g_sneakAnimPlayerBack) {
        int heading = player.heading;
        int direction = DirectionOfHeading(heading);
        unsigned int backwards = player.flags & SPF_BACKWARDS;
        if (backwards) {
            direction ^= DIR_S;
            heading -= ANGLE_HALF_TURN;
        }
        int stride = 16;
        if (player.flags & SPF_RUNNING) {
            stride = 32;
        } else if (g_sneakStalking != 0) {
            stride = 21;
        }
#ifdef PIRATES_MODERN
        // The stride is per update: this frame's share of it, the fractions carried (not carried past a wall).
        int strideX;
        int strideY;
        SneakStepOverFrame(SNEAK_PLAYER, heading, stride, strideX, strideY);
#else
        int side = heading + ANGLE_QUARTER_TURN;
        int strideX = SafeGetAxisAlignedDistance(heading, stride);
        int strideY = SafeGetAxisAlignedDistance(side, stride);
#endif
        int nextY = strideY + player.y;
        int cellX = SneakCell(strideX + player.x);
        int cellY = SneakCell(nextY);
        if (nextY < -SNEAK_CELL_SIZE / 2) {
            cellY = -1;
        }
        if (SneakMapAt(cellX, cellY) != SNEAK_CELL_BUILDING) {
            player.x += strideX;
            player.y += strideY;
            if (SneakPatrolCostAt(cellX, cellY) == SNEAK_COST_HIDING_PLACE) {
                g_sneakHints |= SH_HIDE;
                player.flags |= SPF_HIDING;
                player.animationTime = 0;
                player.animation = g_sneakAnimPlayerHide;
                player.waitTime = 1000;
                g_sneakHideCellX = cellX;
                g_sneakHideCellY = cellY;
                // Back into the hiding place, facing out to the street.
                for (unsigned int dir = DIR_N; dir < DIR_COUNT; dir += 2) {
                    if (g_sneakMap[cellX + g_dirToXOffset[dir]][cellY + g_dirToYOffset[dir]] == SNEAK_CELL_STREET) {
                        g_sneakHideHeading = DirectionToHeading(dir);
                        player.heading = g_sneakHideHeading + ANGLE_HALF_TURN;
                        player.x = g_dirToXOffset[dir] * 600 + cellX * SNEAK_CELL_SIZE;
                        player.y = g_dirToYOffset[dir] * 600 + cellY * SNEAK_CELL_SIZE;
                        player.turnRate = 0;
                        break;
                    }
                }
            }
        } else {
            int fromX = SneakCell(player.x);
            int fromY = SneakCell(player.y);
            int toward = DirectionToHeading(GetDirectionFromVector(cellX - fromX, cellY - fromY));
            if (cellX == fromX && cellY == fromY) {
                toward = player.heading;
            }
            if (cellY < 0 || (direction & 1) != 0 || abs(toward - player.heading) >= s_sneakClimbAngle
                || g_sneakPatrolCost[cellX][cellY] != SNEAK_COST_CLIMBABLE) {
                // Slide along the wall, or stop.
                if (SneakMapAt(fromX, SneakCell(player.y + strideY)) != SNEAK_CELL_BUILDING) {
                    player.y += strideY;
#ifdef PIRATES_MODERN
                    s_sneakActorCarryX[SNEAK_PLAYER] = 0.0;
#endif
                } else if (SneakMapAt(SneakCell(player.x + strideX), fromY) != SNEAK_CELL_BUILDING) {
                    player.x += strideX;
#ifdef PIRATES_MODERN
                    s_sneakActorCarryY[SNEAK_PLAYER] = 0.0;
#endif
                } else {
                    player.animation = g_sneakAnimPlayerStand;
#ifdef PIRATES_MODERN
                    s_sneakActorCarryX[SNEAK_PLAYER] = 0.0;
                    s_sneakActorCarryY[SNEAK_PLAYER] = 0.0;
#endif
                }
            } else if (backwards) {
                player.animation = g_sneakAnimPlayerStand;
            } else if (cellX % 3 == 1 && SneakMapAt(cellX, cellY + g_dirToYOffset[direction]) <= SNEAK_CELL_STREET
                       && SneakMapAt(cellX, cellY - g_dirToYOffset[direction]) <= SNEAK_CELL_STREET) {
                player.flags |= SPF_CLIMBING;
                player.heading = (player.heading + ANGLE_QUARTER_TURN / 4) & ~(ANGLE_QUARTER_TURN - 1);
                g_sneakHints |= SH_CLIMB;
                player.animationTime = 0;
            }
        }
    }
    g_sneakPlayerCellX = SneakCell(player.x);
    g_sneakPlayerCellY = SneakCell(player.y);
    g_sneakStalking = 0;
    g_sneakNearestGuardDistance = s_sneakNoGuardNear;
}

static __forceinline void UpdateSneakGuard(int index)
{
    SneakActor& guard = g_sneakActors[index];
    SneakActor& player = g_sneakActors[SNEAK_PLAYER];
    int animation = guard.animation;
    if (animation == g_sneakAnimGuardSpot && (guard.alertTime != 0 || (guard.flags & SGF_SUSPICIOUS))) {
        if (g_sneakGuardModels[0]->GetAnimationKeyTimeMs(animation, NULL) <= guard.animationTime) {
            animation = g_sneakAnimGuardRun;
            guard.animation = animation;
        }
    }
    if (animation == g_sneakAnimGuardLook && (guard.flags & SGF_SUSPICIOUS)) {
        animation = g_sneakAnimGuardLookAlert;
    }
    int duration = g_sneakGuardModels[0]->GetAnimationKeyTimeMs(animation, NULL);
    // Guards hurry more the higher the alert and the difficulty.
    int pace;
    if (g_sneakAlert < s_sneakFullAlert) {
        pace = (g_sneakAlert + s_sneakAlertPerSighting - 1) / s_sneakAlertPerSighting + 4 + g_difficulty;
    } else {
        pace = g_difficulty + 7;
    }
    int distance = GetRoughDistanceFromComponents(guard.x - player.x, guard.y - player.y);
    if (distance < g_sneakNearestGuardDistance) {
        g_sneakNearestGuardDistance = distance;
    }
    if (g_sneakVariant != 0) {
        pace++;
    }
    int speed = pace * SNEAK_CELL_SIZE / 90 / 6;
#ifdef PIRATES_MODERN
    CountDownOverFrame(guard.waitTime);
    guard.animationTime += speed * 8 / 2 * s_sneakTicks;
#else
    if (guard.waitTime != 0) {
        guard.waitTime--;
    }
    guard.animationTime += speed * 8 / 2;
#endif
    unsigned int flags = guard.flags;
    if (flags & SGF_KNOCKED_OUT) {
        guard.animation = g_sneakAnimGuardKnockedOut;
        if (guard.animationTime <= duration) {
            return;
        }
        guard.animationTime = duration - 1;
        // Comes to when another guard passes by.
        if (g_sneakPatrolCost[SneakCell(guard.x)][SneakCell(guard.y)] > g_sneakFrame - 10) {
            NiPoint3 position((float)guard.x, (float)guard.y, 0.0f);
            guard.flags = (flags & ~SGF_KNOCKED_OUT) | SGF_COMING_TO;
            guard.animation = g_sneakAnimGuardComeTo;
            guard.animationTime = 0;
            QueuePlaySound3D(S3D_Town_GuardWakeUp, position, -1, -1, -1, -1, 0, -1.0f, -1);
        }
        return;
    }
    if (flags & SGF_ARRESTING) {
        guard.heading = GetHeadingFromVector(player.x - guard.x, player.y - guard.y) - ANGLE_HALF_TURN;
        g_sneakPatrolCost[SneakCell(guard.x)][SneakCell(guard.y)] = g_sneakFrame - 10;
        if (guard.animation == g_sneakAnimGuardArrest) {
            if (guard.animationTime > duration) {
                guard.animation = g_sneakAnimGuardArrest + 1;
                guard.animationTime = 0;
            }
        } else if (guard.animation != g_sneakAnimGuardArrest + 1) {
            guard.animation = g_sneakAnimGuardArrest;
            guard.animationTime = 0;
        }
        return;
    }
    if (flags & SGF_COMING_TO) {
        guard.animation = g_sneakAnimGuardComeTo;
        if (guard.animationTime > duration) {
            guard.flags = flags & ~SGF_COMING_TO;
            guard.animation = g_sneakAnimGuardLook;
            guard.animationTime = 0;
        }
        return;
    }
    if (guard.animationTime >= duration) {
        int finished = guard.animation;
        guard.animationTime -= duration;
        if (finished == g_sneakAnimGuardTurnRight) {
            guard.heading = (guard.heading + 2) % DIR_COUNT;
        }
        if (finished == g_sneakAnimGuardTurnLeft) {
            guard.heading = (guard.heading + 6) % DIR_COUNT;
        }
        if (finished == g_sneakAnimGuardLook) {
            if (rand() % 2 != 0 && guard.waitTime == 0) {
                guard.animation = g_sneakAnimGuardWalk;
            }
        }
        if (rand() % 3 == 0 && !(guard.flags & SGF_SUSPICIOUS) && g_sneakAlert != 0) {
            guard.flags |= SGF_SUSPICIOUS;
        } else {
            guard.flags &= ~SGF_SUSPICIOUS;
        }
        if (guard.animation == g_sneakAnimGuardWalk || guard.animation == g_sneakAnimGuardRun) {
            guard.homeX = guard.x;
            guard.homeY = guard.y;
        }
    }
    if (guard.heading == guard.targetDirection
        && (guard.animation == g_sneakAnimGuardTurnRight || guard.animation == g_sneakAnimGuardTurnLeft)) {
        if (guard.alertTime == 0 && !(guard.flags & SGF_SUSPICIOUS) && g_sneakAlert == 0) {
            guard.animation = g_sneakAnimGuardWalk;
        } else {
            guard.animation = g_sneakAnimGuardRun;
        }
    }
    if (guard.animation == g_sneakAnimGuardWalk || guard.animation == g_sneakAnimGuardRun) {
        int aheadX = ((g_dirToXOffset[guard.heading] + 1) * (SNEAK_CELL_SIZE / 2) + guard.x) / SNEAK_CELL_SIZE;
        int aheadY = ((g_dirToYOffset[guard.heading] + 1) * (SNEAK_CELL_SIZE / 2) + guard.y) / SNEAK_CELL_SIZE;
        int cellX = SneakCell(guard.x);
        int cellY = SneakCell(guard.y);
        if ((cellX == aheadX && cellY == aheadY)
            || (SneakMapAt(aheadX, aheadY) != SNEAK_CELL_BUILDING
                && SneakPatrolCostAt(aheadX, aheadY) != SNEAK_COST_HIDING_PLACE && aheadX > 0 && aheadY > 0
                && aheadX < SNEAK_MAP_SIZE && aheadY < SNEAK_MAP_SIZE)) {
            // Steer for the next cell, a fifth of a cell to the right of its middle.
            int right = (guard.targetDirection + 2) & 7;
            int toY = ((g_dirToYOffset[guard.targetDirection] + cellY) * SNEAK_CELL_SIZE
                       + g_dirToYOffset[right] * SNEAK_CELL_SIZE / 5)
                - guard.y;
            int toX = ((g_dirToXOffset[guard.targetDirection] + cellX) * SNEAK_CELL_SIZE
                       + g_dirToXOffset[right] * SNEAK_CELL_SIZE / 5)
                - guard.x;
            int wanted = GetHeadingFromVector(toX, toY);
#ifdef PIRATES_MODERN
            // The turn rate is per update, over this frame; the turn stops at the heading wanted. From the turn left
            // (wrapped, as the original's int difference).
            int left = (int)((unsigned int)wanted - (unsigned int)guard.guardHeading);
            double rate = StepTurnRateFrame(0.0, left, guard.guardTurnRate, s_sneakGuardTurnAcceleration,
                                            s_sneakGuardMaxTurnRate, 0.0, s_sneakTicks);
            guard.guardTurnRate = (int)rate;
            double turn = rate * s_sneakTicks;
            guard.guardHeading += fabs(turn) < fabs((double)left) ? (int)turn : left;
#else
            int turn = StepTurnRate(guard.guardHeading, wanted, guard.guardTurnRate, s_sneakGuardTurnAcceleration,
                                    s_sneakGuardMaxTurnRate, 0);
            guard.guardTurnRate = turn;
            guard.guardHeading += turn;
#endif
            if (abs(wanted - guard.guardHeading) < s_sneakGuardMaxTurnRate) {
                guard.heading = guard.targetDirection;
            }
#ifdef PIRATES_MODERN
            int stepX;
            int stepY;
            SneakStepOverFrame(index, guard.guardHeading, speed, stepX, stepY);
            guard.x += stepX;
            guard.y += stepY;
#else
            guard.x += SafeGetAxisAlignedDistance(guard.guardHeading, speed);
            guard.y += SafeGetAxisAlignedDistance(guard.guardHeading + ANGLE_QUARTER_TURN, speed);
#endif
            if (cellX != SneakCell(guard.x)) {
                guard.flags &= ~SGF_TURN_CHOSEN;
            }
            if (cellY != SneakCell(guard.y)) {
                guard.flags &= ~SGF_TURN_CHOSEN;
            }
        } else {
            int dir;
            int x;
            int y;
            do {
                dir = rand() % 4 * 2;
                x = g_dirToXOffset[dir] + cellX;
                y = g_dirToYOffset[dir] + cellY;
                guard.targetDirection = dir;
            } while (SneakMapAt(x, y) == SNEAK_CELL_BUILDING || SneakPatrolCostAt(x, y) == SNEAK_COST_HIDING_PLACE
                     || x <= 0 || y <= 0 || x >= SNEAK_MAP_SIZE || y >= SNEAK_MAP_SIZE);
            guard.heading = dir;
        }
        // Near the middle of a new cell: choose the way on, the street cell least recently gone to.
        if (!(guard.flags & SGF_TURN_CHOSEN)
            && GetRoughDistanceFromComponents(guard.x - cellX * SNEAK_CELL_SIZE, guard.y - cellY * SNEAK_CELL_SIZE)
                   < SNEAK_CELL_SIZE / 3) {
            int lowest = 0x7fffffff;
            for (int dir = DIR_N; dir < DIR_COUNT; dir += 2) {
                int x = cellX + g_dirToXOffset[dir];
                int y = cellY + g_dirToYOffset[dir];
                if (x < s_sneakGuardMargin || x >= SNEAK_MAP_SIZE - s_sneakGuardMargin || y < s_sneakGuardMargin
                    || y >= SNEAK_MAP_SIZE - s_sneakGuardMargin
                    || g_sneakMap[x][y] != SNEAK_CELL_STREET) {
                    continue;
                }
                int cost = g_sneakPatrolCost[x][y];
                // Off alert, only into a street that goes on.
                if (cost < lowest
                    && (g_sneakAlert != 0
                        || g_sneakMap[cellX + g_dirToXOffset[dir] * 2][cellY + g_dirToYOffset[dir] * 2]
                               == SNEAK_CELL_STREET
                        || g_sneakMap[cellX + g_dirToXOffset[(dir + 1) & 7]][cellY + g_dirToYOffset[(dir + 1) & 7]]
                               == SNEAK_CELL_STREET
                        || g_sneakMap[cellX + g_dirToXOffset[(dir - 1) & 7]][cellY + g_dirToYOffset[(dir - 1) & 7]]
                               == SNEAK_CELL_STREET)) {
                    guard.targetDirection = dir;
                    lowest = cost;
                }
            }
            guard.flags |= SGF_TURN_CHOSEN;
            if (g_sneakAlert < s_sneakFullAlert) {
                g_sneakPatrolCost[cellX + g_dirToXOffset[guard.targetDirection]]
                                 [cellY + g_dirToYOffset[guard.targetDirection]] = g_sneakFrame;
            }
            if (guard.waitTime != 0
                || (guard.targetDirection == guard.heading && rand1(g_sneakVariant != 0 ? 6 : 3) == 0
                    && g_sneakAlert == 0 && g_sneakPatrolCost[cellX][cellY] > 10)) {
                guard.homeX = guard.x;
                guard.homeY = guard.y;
                guard.animation = g_sneakAnimGuardLook;
            }
        }
    }
#ifdef PIRATES_MODERN
    CountDownOverFrame(guard.alertTime);
#else
    if (guard.alertTime != 0) {
        guard.alertTime--;
    }
#endif
    int cellX = SneakCell(guard.x);
    int cellY = SneakCell(guard.y);
    int dx = guard.x - player.x;
    int dy = guard.y - player.y;
    // Looking down the street it faces, as far as a building, a hiding place or (by day) a crowd; further for a
    // player who runs or climbs.
    if (abs(guard.heading - GetDirectionFromVector(-dx, -dy)) < 2) {
        for (int step = 0; step <= ((player.flags & (SPF_RUNNING | SPF_CLIMBING)) ? 9 : 5) / 2; step++) {
            int x = g_dirToXOffset[guard.heading] * step + cellX;
            int y = g_dirToYOffset[guard.heading] * step + cellY;
            if (SneakMapAt(x, y) == SNEAK_CELL_BUILDING || SneakPatrolCostAt(x, y) == SNEAK_COST_HIDING_PLACE) {
                break;
            }
            if (step != 0 && g_sneakVariant != 0 && g_sneakCrowd[x][y] != 0 && !(player.flags & SPF_RUNNING)) {
                break;
            }
            if (guard.alertTime <= 0 && g_sneakPlayerCellX == x && g_sneakPlayerCellY == y) {
                if (g_sneakAlert < s_sneakAlertSightingCap) {
                    g_sneakAlert += s_sneakAlertPerSighting;
                }
                NiPoint3 position((float)guard.x, (float)guard.y, 0.0f);
                guard.alertTime = s_sneakSpottedTime;
                g_sneakSpottedTime = s_sneakSpottedTime;
                QueuePlaySound3D(S3D_Town_Spotted, position, -1, -1, -1, -1, 0, -1.0f, -1);
                // The guards close in on where the player was seen.
                memset(g_sneakReached, 0, sizeof(g_sneakReached));
                memset(g_sneakPatrolCost, 2, sizeof(g_sneakPatrolCost));
                g_sneakFloodLimit = 99;
                FloodSneakMap(g_sneakPlayerCellX, g_sneakPlayerCellY, 5);
            }
            if (step <= 1 && g_sneakPlayerCellX == x && g_sneakPlayerCellY == y && distance < s_sneakArrestRange
                && !(player.flags & SPF_CLIMBING)) {
                guard.flags |= SGF_ARRESTING;
#ifdef PIRATES_MODERN
                // The pad: the guard's hand on the collar.
                if (g_sneakCaughtTime == 0) {
                    PulseGamepadRumble(0.8f, 300);
                }
#endif
                g_sneakCaughtTime = 1;
            }
        }
    }
    if (g_sneakAlert == 0 && guard.animation != g_sneakAnimGuardTurnRight
        && guard.animation != g_sneakAnimGuardTurnLeft) {
        int behind = GetRoughDistanceFromComponents(dx, dy);
        if (behind < s_sneakKnockOutRange) {
            // Crept up on from behind: knocked out.
            guard.flags |= SGF_KNOCKED_OUT;
            guard.animationTime = -s_sneakKnockedOutTime;
            player.flags |= SPF_KNOCKING_OUT;
            player.animationTime = 0;
            player.heading = GetHeadingFromVector(player.x - guard.x, player.y - guard.y) - ANGLE_HALF_TURN;
            g_sneakPatrolCost[cellX][cellY] = 0;
            g_sneakHints |= SH_KNOCK_OUT;
            for (int dir = DIR_N; dir < DIR_COUNT; dir += 2) {
                int x = cellX + g_dirToXOffset[dir];
                int y = cellY + g_dirToYOffset[dir];
                for (int n = 1; n <= 4; n++) {
#ifdef PIRATES_BUGFIX
                    // Past the left or right edge the original writes outside the map, over the model pointers
                    // before it. Past the top or bottom it reads and writes the neighbouring column's cells, inside
                    // the arrays: that stays, it steers the guards (bugfix audit 2026-11-13).
                    int flat = x * SNEAK_MAP_SIZE + y;
                    if (flat < 0 || flat >= SNEAK_MAP_SIZE * SNEAK_MAP_SIZE
                        || (&g_sneakMap[0][0])[flat] == SNEAK_CELL_BUILDING) {
                        break;
                    }
                    (&g_sneakPatrolCost[0][0])[flat] = n + 100;
#else
                    if (g_sneakMap[x][y] == SNEAK_CELL_BUILDING) {
                        break;
                    }
                    g_sneakPatrolCost[x][y] = n + 100;
#endif
                    x += g_dirToXOffset[dir];
                    y += g_dirToYOffset[dir];
                }
            }
        } else {
            // The player moving about close behind: a walker makes the guard look about, a runner makes it turn.
            if (behind < s_sneakHearRange) {
                int direction = guard.heading;
                if (GetDirectionFromVector(dx, dy) == direction && player.animation != SPA_IDLE) {
                    guard.animationTime = 0;
                    if (!(player.flags & SPF_RUNNING)) {
                        guard.waitTime = 100;
                        guard.animation = g_sneakAnimGuardLook;
                        guard.flags |= SGF_SUSPICIOUS;
                    } else {
                        guard.targetDirection = (direction + 2) & 7;
                    }
                }
            }
            if (behind < s_sneakStalkRange) {
                int direction = guard.heading;
                if (GetDirectionFromVector(dx, dy) == direction && DirectionOfHeading(player.heading) == direction
                    && player.animation != SPA_IDLE && !(player.flags & SPF_CLIMBING)) {
                    g_sneakStalking = 1;
                }
            }
        }
    }
    // A guard left far behind is moved somewhere off screen nearer the player.
    if (g_sneakFrame <= 100 || (g_sneakSpottedTime == 0 && g_difficulty == 0)) {
        return;
    }
#ifdef PIRATES_MODERN
    // Tried once an update of the original's, not every frame.
    if (s_sneakWholeTicks == 0) {
        return;
    }
#endif
    int fraction;
    if (g_sneakCameraDistance < 6000 || g_sneakSpottedTime != 0) {
        fraction = 6;
    } else {
        fraction = g_difficulty / 2 + 3;
    }
    if (GetRoughDistanceFromComponents(g_sneakPlayerCellX - cellX, g_sneakPlayerCellY - cellY)
            <= SNEAK_MAP_SIZE / fraction
        || g_sneakLastNearestGuardDistance <= s_sneakGuardsCloseRange) {
        return;
    }
    int tries = 0;
    int screenX;
    int screenY;
    do {
        do {
            guard.cellX = rand() % (SNEAK_MAP_SIZE - 2 * s_sneakGuardMargin) + s_sneakGuardMargin;
            guard.cellY = rand() % (SNEAK_MAP_SIZE - 2 * s_sneakGuardMargin) + s_sneakGuardMargin;
            NiPoint3 point((float)(guard.cellX * SNEAK_CELL_SIZE), (float)(guard.cellY * SNEAK_CELL_SIZE), 0.0f);
            float pointX;
            float pointY;
            g_spCamera->WorldPtToScreenPt(point, pointX, pointY);
            pointY = 1.0f - pointY;
            screenX = (int)(g_interfaceWidth * pointX);
            screenY = (int)(g_interfaceHeight * pointY);
            if (++tries >= (g_difficulty * 5 + 5) * 2) {
                goto placed;
            }
        } while (g_sneakReached[guard.cellX][guard.cellY] == 0
                 || (screenX >= 0 && screenX < g_hudWidth && screenY >= 0 && screenY < g_hudHeight));
    } while (GetRoughDistanceFromComponents(g_sneakPlayerCellX - guard.cellX, g_sneakPlayerCellY - guard.cellY)
             < (g_sneakCameraDistance >= 6000) * 2 + 4);
placed:
    if (tries >= (g_difficulty * 5 + 5) * 2) {
        return;
    }
    for (int other = 1; other < SNEAK_ACTOR_COUNT; other++) {
        if (other != index
            && GetRoughDistanceFromComponents(guard.cellX - g_sneakActors[other].cellX,
                                              guard.cellY - g_sneakActors[other].cellY) < 3) {
            return;
        }
    }
    guard.homeX = guard.x = guard.cellX * SNEAK_CELL_SIZE;
    guard.homeY = guard.y = guard.cellY * SNEAK_CELL_SIZE;
    guard.animationTime = rand() % 1000;
    if (guard.alertTime == 0 && !(guard.flags & SGF_SUSPICIOUS) && g_sneakAlert == 0) {
        guard.animation = g_sneakAnimGuardWalk;
    } else {
        guard.animation = g_sneakAnimGuardRun;
    }
    guard.active = 1;
    g_sneakLastNearestGuardDistance = 0;
}

void UpdateSneakPlayerAndGuards()
{
#ifdef PIRATES_MODERN
    s_sneakTicks = FrameTicks(SNEAK_TICK_MS);
    s_sneakTickCarry += s_sneakTicks;
    s_sneakWholeTicks = (int)s_sneakTickCarry;
    s_sneakTickCarry -= s_sneakWholeTicks;
#endif
    // On alert, a guard comes out of the mansion once its door is off screen.
    SneakActor& alarmGuard = g_sneakActors[SNEAK_ALARM_GUARD];
    int screenX;
    int screenY;
    if (g_sneakAlert != 0 && alarmGuard.x == 0
        && !WorldToScreen(g_sneakMansionCellX * SNEAK_CELL_SIZE, g_sneakMansionCellY * SNEAK_CELL_SIZE, 0, &screenX, &screenY)) {
        alarmGuard.cellX = g_sneakMansionCellX;
        alarmGuard.cellY = g_sneakMansionCellY;
        alarmGuard.homeX = alarmGuard.x = g_sneakMansionCellX * SNEAK_CELL_SIZE;
        alarmGuard.homeY = alarmGuard.y = g_sneakMansionCellY * SNEAK_CELL_SIZE;
        alarmGuard.animationTime = rand() % 1000;
        alarmGuard.active = 1;
        alarmGuard.animation = g_sneakAnimGuardWalk;
    }
    // The nearest way out: an outside cell on a street line, or past the edge.
#ifdef PIRATES_MODERN
    // Every 16 updates of the original's: once g_sneakFrame has passed a multiple of 16.
    if (g_sneakExitX == SNEAK_NO_EXIT || (g_sneakFrame >> 4) != (s_sneakLastFrame >> 4)) {
#else
    if (g_sneakExitX == SNEAK_NO_EXIT || (g_sneakFrame & 15) == 0) {
#endif
        int nearest = 99999;
        for (int x = 0; x < SNEAK_MAP_SIZE; x++) {
            for (int y = -1; y < SNEAK_MAP_SIZE; y++) {
                if ((x % 3 == 1 || y % 3 == 1) && (y < 0 || g_sneakMap[x][y] == SNEAK_CELL_OUTSIDE)) {
                    int distance =
                        GetRoughDistanceFromComponents((x - g_sneakPlayerCellX) * 2, (y - g_sneakPlayerCellY) * 2);
                    if (distance < nearest) {
                        nearest = distance;
                        g_sneakExitX = x;
                        g_sneakExitY = y;
                    }
                }
            }
        }
    }
    if (g_sneakExitX != g_sneakShownExitX || g_sneakExitY != g_sneakShownExitY) {
        g_sneakShownExitX = g_sneakExitX;
        g_sneakShownExitY = g_sneakExitY;
        if (g_sneakExitX == SNEAK_NO_EXIT) {
            g_sneakExitMarkerX = g_sneakExitX;
            g_sneakExitMarkerY = g_sneakExitY;
            g_sneakExitMarkerFadeStep = 4;
        } else {
            g_sneakExitMarkerFadeStep = -4;
        }
    }
#ifdef PIRATES_MODERN
    int fadeStep = SneakStepsOverFrame(g_sneakExitMarkerFadeStep, s_sneakTicks, s_sneakFadeCarry);
#else
    int fadeStep = g_sneakExitMarkerFadeStep;
#endif
    if (g_sneakExitMarkerFadeStep < 0) {
        g_sneakExitMarkerFade += fadeStep;
        if (g_sneakExitMarkerFade <= 0) {
            // Faded out: move it and fade in.
            g_sneakExitMarkerFadeStep = -g_sneakExitMarkerFadeStep;
            g_sneakExitMarkerX = g_sneakExitX;
            g_sneakExitMarkerY = g_sneakExitY;
            g_sneakExitMarkerFade = 0;
        }
    } else if (g_sneakExitMarkerFadeStep > 0) {
        g_sneakExitMarkerFade += fadeStep;
        if (g_sneakExitMarkerFade >= 100) {
            g_sneakExitMarkerFadeStep = 0;
            g_sneakExitMarkerFade = 100;
        }
    }
    for (int i = 0; i < SNEAK_ACTOR_COUNT; i++) {
        if (i == SNEAK_PLAYER) {
            UpdateSneakPlayer();
        } else if (g_sneakActors[i].active != 0) {
            UpdateSneakGuard(i);
        }
    }
    g_sneakLastNearestGuardDistance = g_sneakNearestGuardDistance;
    if (g_sneakAlert != 0) {
        g_sneakAlertMusic = SNM_Alarm;
        if (g_sneakSpottedTime == 0
            || SneakPatrolCostAt(g_sneakPlayerCellX, g_sneakPlayerCellY) == SNEAK_COST_HIDING_PLACE) {
#ifdef PIRATES_MODERN
            CountDownOverFrame(g_sneakAlert);
#else
            g_sneakAlert--;
#endif
        }
        if (g_sneakAlert == 0) {
            g_sneakAlertMusic = AreGuardsNear() ? SNM_GuardsNear : SNM_Calm;
        }
    }
#ifdef PIRATES_MODERN
    CountDownOverFrame(g_sneakSpottedTime);
    s_sneakLastFrame = g_sneakFrame;
#else
    if (g_sneakSpottedTime != 0) {
        g_sneakSpottedTime--;
    }
#endif
}

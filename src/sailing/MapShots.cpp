#include "sailing/MapShots.h"

#include <NiPoint3.h>
#include <stdlib.h>

#include "audio/AudioScripts.h"
#include "audio/GameAudio.h"
#include "cheats/CheatCommands.h"
#include "core/Angles.h"
#include "game/CityQueries.h"
#include "game/GameGlobals.h"
#include "game/ShipSpawn.h"
#include "render/ModelCollision.h"
#include "render/SceneModel.h"
#include "render/Sky.h"
#include "sailing/GameModels.h"
#include "sailing/MapShips.h"
#include "sailing/SailingLoop.h"
#include "terrain/LandscapeConfig.h"
#ifdef PIRATES_MODERN
#include "platform/MovieAndGamepad.h"
#endif

static const int s_shotMuzzleTilt = -ANGLE_DEGREES(20);  // down
// Med units a shot flies each frame; also the ms of an effect's animation per frame.
static const int s_shotStep = 50;
static const int s_shotArcDivisor = 150;  // the arc's height is flightFrames * 1000 / this
static const int s_shotSize = 3000;
static const int s_shotTrailSize = 750;
static const int s_shotShadowSize = 75;
static const int s_shotMuzzleSize = 150;
static const int s_shotEffectSize = 100;
static const int s_shotDustSize = 1000;
static const int s_shotSplashHeight = 20;
static const int s_shotImpactHeight = 30;
// The shots are tested against the first ships of the player's fleet only.
static const int s_shotTargetShips = 4;
static const int s_shotHitRange = 1000;
static const int s_shotNearTown = 500;
static const int s_shotMinHullDamage = 5;
static const int s_shotMaxHullDamage = 100;
static const short s_shotWreckedFlagshipHull = 90;
static const int s_shotSoundHeight = 20;
static const int s_shotHitSoundHeight = 30;

#ifdef PIRATES_MODERN
// Each shot's flight in sailing ticks, fractional (MapShot::frame holds its whole ticks).
static double s_shotProgress[MAP_SHOT_COUNT];
#endif

static __forceinline void PlayMapShotSound(eScript3D sound, int x, int y, float height)
{
    QueuePlaySound3D(sound, NiPoint3((float)x, (float)y, height), -1, -1, -1, -1, NULL, -1.0f, -1);
}

int FireMapShot(int height, int fromX, int fromY, int toX, int toY, int arcHeading, int flags, int city, bool sound)
{
    if (g_gameFlags & GF_Paused) {
        return -1;
    }
    int i = 0;
    while (g_mapShots[i].x != 0) {
        if (++i >= MAP_SHOT_COUNT) {
            return -1;
        }
    }
    MapShot& shot = g_mapShots[i];
    shot.z = height;
    shot.fromZ = height;
    shot.x = fromX;
    shot.fromX = fromX;
    shot.y = fromY;
    shot.fromY = fromY;
    int heading = GetHeadingFromVector(toX - fromX, toY - fromY);
    shot.heading = heading;
    if (arcHeading != MAP_SHOT_ANY_HEADING) {
        int off = abs(arcHeading - heading);
        bool outside;
        if (arcHeading & 1) {
            outside = abs(off - ANGLE_QUARTER_TURN) > ANGLE_EIGHTH_TURN;
        } else {
            outside = abs(off) > ANGLE_QUARTER_TURN;
        }
        if (outside) {
            shot.x = 0;
            return -1;
        }
    }
    shot.frame = 0;
#ifdef PIRATES_MODERN
    s_shotProgress[i] = 0.0;
#endif
    shot.flightFrames = (short)(GetRoughDistanceFromComponents(fromX - toX, fromY - toY) / s_shotStep);
    shot.flags = (unsigned short)flags;
    shot.city = (short)city;
    if (sound) {
        PlayMapShotSound(S3D_Sailing_ECannon, fromX, fromY, (float)s_shotSoundHeight);
    }
    return i;
}

#ifdef PIRATES_MODERN
// UpdateMapShots on the frame's time: a shot flies its 50 units a sailing tick over the frame's ticks (drawn where it
// is), its effects play by the same clock, and its hits are tested on the frames that cross one of its ticks, where
// the original tested them once a tick (so that shots hit as often as the original's at any frame rate).
void UpdateMapShots()
{
    double ticks = SailingFrameTicks();
    for (int i = 0; i < MAP_SHOT_COUNT; i++) {
        MapShot& shot = g_mapShots[i];
        int x = shot.x;
        if (x == 0) {
            continue;
        }
        short previousFrame = shot.frame;
        s_shotProgress[i] += ticks;
        if (s_shotProgress[i] < previousFrame) {
            s_shotProgress[i] = previousFrame;
        }
        double progress = s_shotProgress[i];
        shot.frame = (short)progress;
        bool crossedTick = shot.frame != previousFrame;
        short flightFrames = shot.flightFrames;
        if (shot.frame < flightFrames && flightFrames != 0) {
            int heading = shot.heading;
            int travelled = (int)(progress * s_shotStep);
            x = shot.fromX + SafeGetAxisAlignedDistance(heading, travelled);
            shot.x = x;
            int y = shot.fromY + SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, travelled);
            shot.y = y;
            int z = SafeGetAxisAlignedDistance((int)(long long)((int)(0x80000000u / shot.flightFrames) * progress),
                                               shot.flightFrames * 1000 / s_shotArcDivisor)
                    + shot.z;
            SceneModel* ball = g_shotModels[0].Draw(x, y, z, MakeEulerRotation(0.0f, 0.0f, 0.0f), s_shotSize, -1, 0);
            // Exact: the trail's animation.
            DrawModelAt(&g_smokeTrailModel, shot.x, shot.y, z, 0, 0, 0, -1, g_currentScaledInputLogTimeMs,
                        s_shotTrailSize);
            g_cannonBallShadowModel.Draw(shot.x, shot.y, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), s_shotShadowSize, -1,
                                         0);
            int variant = i % CANNON_EFFECT_VARIANTS;
            int muzzleMs = travelled;
            if ((int)(g_cannonFireModels[variant].m_duration * 1000.0f) > muzzleMs) {
                DrawModelAt(&g_cannonFireModels[variant], shot.fromX, shot.fromY, shot.fromZ, shot.heading,
                            s_shotMuzzleTilt,
                            0, -1, muzzleMs, s_shotMuzzleSize);
            }
            shot.flags &= ~MSF_Hit;
            if (!crossedTick || shot.frame <= shot.flightFrames / 3) {
                continue;
            }
            for (int s = 0; s < s_shotTargetShips; s++) {
                Ship& target = g_ships[s];
                if (target.type == ST_None) {
                    continue;
                }
                if (GetRoughDistanceFromComponents(target.xPosHi / HI_PER_MED - shot.x,
                                                   target.yPosHi / HI_PER_MED - shot.y)
                    < s_shotHitRange) {
                    SceneModel* model = GetShipModel(target.type, s, false);
                    if (model != NULL && ModelsCollide(ball, model)) {
                        shot.flags |= MSF_Hit;
                        shot.frame = shot.flightFrames;
                        s_shotProgress[i] = shot.flightFrames;
                        // The pad: a shot into one of the player's ships (the flagship's the hardest).
                        PulseGamepadRumble(s == 0 ? 0.8f : 0.4f, 250);
                        // Cheat (cheats/CheatCommands.h): the forts' shots do not hole the player's ships.
                        if (rand1(5 - g_difficulty) <= s && !g_bCheatInvulnerable) {
                            int damage = target.hullDamage + 4 + g_difficulty * 2;
                            if (damage < s_shotMinHullDamage) {
                                damage = s_shotMinHullDamage;
                            } else if (damage > s_shotMaxHullDamage) {
                                damage = s_shotMaxHullDamage;
                            }
                            target.hullDamage = (short)damage;
                            if (target.hullDamage >= s_shotMaxHullDamage) {
                                target.hullDamage = s != 0 ? s_shotMaxHullDamage : s_shotWreckedFlagshipHull;
                                if (target.flags & SF_HasTopPirate) {
                                    target.hullDamage = s_shotWreckedFlagshipHull;
                                }
                                PlayMapShotSound(S3D_Sailing_CrewUpset, shot.x, shot.y, (float)s_shotHitSoundHeight);
                            }
                        }
                        PlayMapShotSound(S3D_Sailing_ShipCannonHit, shot.x, shot.y, (float)s_shotHitSoundHeight);
                    }
                }
                if (shot.flags & MSF_Hit) {
                    goto hit;
                }
            }
            continue;
        }
        if (!(shot.flags & MSF_Hit)) {
            // The landing's sounds on the frame that crosses into its first tick, as the original's on that tick.
            bool landed = crossedTick && shot.frame == shot.flightFrames;
            int ms = (int)((progress - shot.flightFrames) * s_shotStep);
            int variant = i % CANNON_EFFECT_VARIANTS;
            if ((int)(g_cannonBallSplashModels[variant].m_duration * 1000.0f) <= ms) {
                shot.x = 0;
                continue;
            }
            if (!(shot.flags & (MSF_InWater | MSF_OnLand | MSF_NearTown))) {
                int y = shot.y;
                const City& c = g_cities[GetClosestCity(x / MED_PER_LO, y / MED_PER_LO, NM_All, ANY_DISTANCE,
                                                        CF_Invisible | CF_NoHarbour | CF_Inland)];
                if (GetRoughDistanceFromComponents(c.fortXPosMed - x, c.fortYPosMed - y) <= s_shotNearTown) {
                    shot.flags |= MSF_NearTown;
                } else {
                    shot.flags |= (int)g_pLandscapeManager->GetGroundHeight(true, (float)x, (float)y, false) != 0
                                      ? MSF_OnLand
                                      : MSF_InWater;
                }
            }
            if (shot.flags & MSF_InWater) {
                DrawModelAt(&g_cannonBallSplashModels[variant], shot.x, shot.y, s_shotSplashHeight, shot.heading, 0,
                            0, -1,
                            ms, s_shotEffectSize);
            } else if (shot.flags & MSF_OnLand) {
                int ground = (int)g_pLandscapeManager->GetGroundHeight(true, (float)shot.x, (float)shot.y, false);
                DrawModelAt(&g_dustImpactModel, shot.x, shot.y, ground, shot.heading, 0, 0, -1, ms, s_shotDustSize);
            } else {
                DrawModelAt(&g_cannonHitImpactModels[variant], shot.x, shot.y, s_shotImpactHeight, shot.heading,
                            ANGLE_QUARTER_TURN, 0, -1, ms, s_shotEffectSize);
            }
            if (landed) {
                if (shot.flags & MSF_InWater) {
                    PlayMapShotSound(S3D_Sailing_WaterCannonHit, shot.x, shot.y, (float)s_shotSoundHeight);
                } else if (shot.flags & MSF_NearTown) {
                    PlayMapShotSound(S3D_Sailing_RampartCannonHit, shot.x, shot.y, (float)s_shotSoundHeight);
                }
            }
            continue;
        }
    hit:
        {
            int ms = (int)((s_shotProgress[i] - shot.flightFrames) * s_shotStep);
            int variant = i % CANNON_EFFECT_VARIANTS;
            if ((int)(g_cannonHitImpactModels[variant].m_duration * 1000.0f) > ms) {
                short city = shot.city;
                if (city != MAP_SHOT_NO_CITY && !(shot.flags & (MSF_InWater | MSF_OnLand))) {
                    if (GetRoughDistanceFromComponents(shot.x - g_cities[city].fortXPosMed,
                                                       shot.y - g_cities[city].fortYPosMed) > s_shotNearTown
                        && (int)g_pLandscapeManager->GetGroundHeight(true, (float)shot.x, (float)shot.y, false)
                               == 0) {
                        shot.flags |= MSF_InWater;
                    } else {
                        shot.flags |= MSF_OnLand;
                    }
                }
                if (shot.flags & MSF_InWater) {
                    DrawModelAt(&g_cannonBallSplashModels[variant], shot.x, shot.y, s_shotSplashHeight, shot.heading,
                                0, 0,
                                -1, (int)(s_shotProgress[i] * s_shotStep), s_shotEffectSize);
                } else {
                    DrawModelAt(&g_cannonHitImpactModels[variant], shot.x, shot.y, s_shotImpactHeight, shot.heading,
                                ANGLE_QUARTER_TURN, 0, -1, ms, s_shotEffectSize);
                }
            } else {
                shot.x = 0;
            }
        }
    }
}
#else
void UpdateMapShots()
{
    for (int i = 0; i < MAP_SHOT_COUNT; i++) {
        MapShot& shot = g_mapShots[i];
        int x = shot.x;
        if (x == 0) {
            continue;
        }
        short frame = ++shot.frame;
        short flightFrames = shot.flightFrames;
        if (frame < flightFrames && flightFrames != 0) {
            int heading = shot.heading;
            x += SafeGetAxisAlignedDistance(heading, s_shotStep);
            shot.x = x;
            int y = shot.y + SafeGetAxisAlignedDistance(heading + ANGLE_QUARTER_TURN, s_shotStep);
            shot.y = y;
            int z = SafeGetAxisAlignedDistance((int)(0x80000000u / shot.flightFrames) * frame,
                                               shot.flightFrames * 1000 / s_shotArcDivisor)
                    + shot.z;
            SceneModel* ball = g_shotModels[0].Draw(x, y, z, MakeEulerRotation(0.0f, 0.0f, 0.0f), s_shotSize, -1, 0);
            DrawModelAt(&g_smokeTrailModel, shot.x, shot.y, z, 0, 0, 0, -1,
                        (int)(g_currentScaledInputLogTimeSecs * 1000.0f), s_shotTrailSize);
            g_cannonBallShadowModel.Draw(shot.x, shot.y, 0, MakeEulerRotation(0.0f, 0.0f, 0.0f), s_shotShadowSize, -1,
                                         0);
            int variant = i % CANNON_EFFECT_VARIANTS;
            int muzzleMs = shot.frame * s_shotStep;
            if ((int)(g_cannonFireModels[variant].m_duration * 1000.0f) > muzzleMs) {
                DrawModelAt(&g_cannonFireModels[variant], shot.fromX, shot.fromY, shot.fromZ, shot.heading,
                            s_shotMuzzleTilt,
                            0, -1, muzzleMs, s_shotMuzzleSize);
            }
            shot.flags &= ~MSF_Hit;
            if (shot.frame <= shot.flightFrames / 3) {
                continue;
            }
            for (int s = 0; s < s_shotTargetShips; s++) {
                Ship& target = g_ships[s];
                if (target.type == ST_None) {
                    continue;
                }
                if (GetRoughDistanceFromComponents(target.xPosHi / HI_PER_MED - shot.x,
                                                   target.yPosHi / HI_PER_MED - shot.y)
                    < s_shotHitRange) {
                    SceneModel* model = GetShipModel(target.type, s, false);
                    if (model != NULL && ModelsCollide(ball, model)) {
                        shot.flags |= MSF_Hit;
                        shot.frame = shot.flightFrames;
#ifdef PIRATES_MODERN
                        // Cheat (cheats/CheatCommands.h): the forts' shots do not hole the player's ships.
                        if (rand1(5 - g_difficulty) <= s && !g_bCheatInvulnerable) {
#else
                        if (rand1(5 - g_difficulty) <= s) {
#endif
                            int damage = target.hullDamage + 4 + g_difficulty * 2;
                            if (damage < s_shotMinHullDamage) {
                                damage = s_shotMinHullDamage;
                            } else if (damage > s_shotMaxHullDamage) {
                                damage = s_shotMaxHullDamage;
                            }
                            target.hullDamage = (short)damage;
                            if (target.hullDamage >= s_shotMaxHullDamage) {
                                target.hullDamage = s != 0 ? s_shotMaxHullDamage : s_shotWreckedFlagshipHull;
                                if (target.flags & SF_HasTopPirate) {
                                    target.hullDamage = s_shotWreckedFlagshipHull;
                                }
                                PlayMapShotSound(S3D_Sailing_CrewUpset, shot.x, shot.y, (float)s_shotHitSoundHeight);
                            }
                        }
                        PlayMapShotSound(S3D_Sailing_ShipCannonHit, shot.x, shot.y, (float)s_shotHitSoundHeight);
                    }
                }
                if (shot.flags & MSF_Hit) {
                    goto hit;
                }
            }
            continue;
        }
        if (!(shot.flags & MSF_Hit)) {
            int over = shot.frame - shot.flightFrames;
            int ms = over * s_shotStep;
            int variant = i % CANNON_EFFECT_VARIANTS;
            if ((int)(g_cannonBallSplashModels[variant].m_duration * 1000.0f) <= ms) {
                shot.x = 0;
                continue;
            }
            if (!(shot.flags & (MSF_InWater | MSF_OnLand | MSF_NearTown))) {
                int y = shot.y;
                const City& c = g_cities[GetClosestCity(x / MED_PER_LO, y / MED_PER_LO, NM_All, ANY_DISTANCE,
                                                        CF_Invisible | CF_NoHarbour | CF_Inland)];
                if (GetRoughDistanceFromComponents(c.fortXPosMed - x, c.fortYPosMed - y) <= s_shotNearTown) {
                    shot.flags |= MSF_NearTown;
                } else {
                    shot.flags |= (int)g_pLandscapeManager->GetGroundHeight(true, (float)x, (float)y, false) != 0
                                      ? MSF_OnLand
                                      : MSF_InWater;
                }
            }
            if (shot.flags & MSF_InWater) {
                DrawModelAt(&g_cannonBallSplashModels[variant], shot.x, shot.y, s_shotSplashHeight, shot.heading, 0,
                            0, -1,
                            ms, s_shotEffectSize);
            } else if (shot.flags & MSF_OnLand) {
                int ground = (int)g_pLandscapeManager->GetGroundHeight(true, (float)shot.x, (float)shot.y, false);
                DrawModelAt(&g_dustImpactModel, shot.x, shot.y, ground, shot.heading, 0, 0, -1, ms, s_shotDustSize);
            } else {
                over = shot.frame - shot.flightFrames;
                DrawModelAt(&g_cannonHitImpactModels[variant], shot.x, shot.y, s_shotImpactHeight, shot.heading,
                            ANGLE_QUARTER_TURN, 0, -1, over * s_shotStep, s_shotEffectSize);
            }
            if (over == 0) {
                if (shot.flags & MSF_InWater) {
                    PlayMapShotSound(S3D_Sailing_WaterCannonHit, shot.x, shot.y, (float)s_shotSoundHeight);
                } else if (shot.flags & MSF_NearTown) {
                    PlayMapShotSound(S3D_Sailing_RampartCannonHit, shot.x, shot.y, (float)s_shotSoundHeight);
                }
            }
            continue;
        }
    hit:
        {
            int ms = (shot.frame - shot.flightFrames) * s_shotStep;
            int variant = i % CANNON_EFFECT_VARIANTS;
            if ((int)(g_cannonHitImpactModels[variant].m_duration * 1000.0f) > ms) {
                short city = shot.city;
                if (city != MAP_SHOT_NO_CITY && !(shot.flags & (MSF_InWater | MSF_OnLand))) {
                    if (GetRoughDistanceFromComponents(shot.x - g_cities[city].fortXPosMed,
                                                       shot.y - g_cities[city].fortYPosMed) > s_shotNearTown
                        && (int)g_pLandscapeManager->GetGroundHeight(true, (float)shot.x, (float)shot.y, false)
                               == 0) {
                        shot.flags |= MSF_InWater;
                    } else {
                        shot.flags |= MSF_OnLand;
                    }
                }
                if (shot.flags & MSF_InWater) {
                    DrawModelAt(&g_cannonBallSplashModels[variant], shot.x, shot.y, s_shotSplashHeight, shot.heading,
                                0, 0,
                                -1, shot.frame * s_shotStep, s_shotEffectSize);
                } else {
                    DrawModelAt(&g_cannonHitImpactModels[variant], shot.x, shot.y, s_shotImpactHeight, shot.heading,
                                ANGLE_QUARTER_TURN, 0, -1, ms, s_shotEffectSize);
                }
            } else {
                shot.x = 0;
            }
        }
    }
}
#endif

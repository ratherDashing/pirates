#include "sneak/SneakAroundTown.h"

#include <NiCamera.h>
#include <NiFogProperty.h>
#include <NiLight.h>
#include <NiMatrix3.h>
#include <NiPoint3.h>
#include <NiRenderer.h>
#include <stdlib.h>
#include <string.h>

#include "audio/AudioControl.h"
#include "audio/AudioManager.h"
#include "audio/AudioQueue.h"
#include "audio/AudioScripts.h"
#include "audio/AudioSystem.h"
#include "audio/GameAudio.h"
#include "core/Angles.h"
#include "core/FrameTime.h"
#include "core/IniFile.h"
#include "core/Remarks.h"
#include "core/TextFormat.h"
#include "core/TextWrap.h"
#include "game/Challenge.h"
#include "game/GameGlobals.h"
#include "game/GameState.h"
#include "game/ShipSpawn.h"
#include "input/Input.h"
#include "menu/PauseMenu.h"
#include "quest/MapFeatures.h"
#include "render/FShadowManager.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/ModelParts.h"
#include "render/SceneLighting.h"
#include "render/SceneModel.h"
#include "render/SceneModelSetup.h"
#include "render/Sky.h"
#include "render/SneakLighting.h"
#include "render/Water.h"
#include "scene/CrewModels.h"
#include "sneak/SneakDraw.h"
#include "sneak/SneakSupport.h"
#include "ui/MessageBox.h"
#include "ui/PadGlyphs.h"
#ifdef PIRATES_LINUX
#include "platform/SdlHost.h"
#endif
#ifdef PIRATES_MODERN
#include "ui/PadLegend.h"
#endif

SceneModel* g_sneakTownModels[SNEAK_TOWN_MODEL_COUNT];
SceneModel* g_sneakCourtyardModel;
SceneModel* g_sneakChurchModel;
SceneModel* g_sneakDockModel;
SceneModel* g_sneakSignModel;
SceneModel* g_sneakExitCrewModels[SNEAK_EXIT_CREW_COUNT];
SceneModel* g_sneakLightRig;
SceneModel* g_sneakGroundModel;
SceneModel* g_sneakColumnFireModel;

#ifdef PIRATES_MODERN
double g_sneakCameraDistanceRate;
#else
int g_sneakCameraDistanceRate;
#endif
int g_sneakCameraHeading;

int g_sneakMusicPlaying;
Sound3D* g_sneakMansionSound;
Sound3D* g_sneakJailSound;
Sound3D* g_sneakTavernSound;

// The lights SneakAroundTown changes, as they were.
static NiColor s_sneakSavedSunColor;
static NiColor s_sneakSavedAmbientColor;
static NiMatrix3 s_sneakSavedSunRotation;

static const unsigned int s_sneakWhite = 0xffffffff;
static const int s_sneakNoTime = -1;

// Below this g_cityStats wealth a town's two-storey houses are the run-down ones; below the second its one-storey ones.
static const int s_sneakPoorTallHouses = 80;
static const int s_sneakPoorHouses = 120;
static const int s_sneakRichTown = 199;

// The crewmen at the exit marker: crewman models of this kind.
static const int s_sneakExitCrewKind = 9;
static const int s_sneakTorchFadeMs = 1000;

// The flood that marks the town's streets starts here; the player starts in the first of these columns of row 0
// that it reached.
static const int s_sneakTownCentre = 25;
static const int s_sneakStartFirstX = 16;
static const int s_sneakStartLastX = 34;
static const int s_sneakStartStepX = 3;

// Guards are placed in this square of cells, at least this far from the player.
static const int s_sneakGuardAreaFirst = 12;
static const int s_sneakGuardAreaSize = 24;
static const int s_sneakGuardMinDistance = 9;
static const int s_sneakGuardsBase = 5;  // + g_difficulty, the player among them
static const int s_sneakPatrolCostBase = 10;
static const int s_sneakPatrolCostSpread = 10;

static const int s_sneakCameraStartHeading = ANGLE_DEGREES(20);
static const int s_sneakCameraStartDistance = 4000;
static const int s_sneakFirstFrame = 10;
static const int s_sneakIdleStartTime = -2000;
// The point the camera looks at is this far ahead of the player.
static const int s_sneakLookAhead = 1000;

// The sun over the town: pitch and yaw (radians).
static const float s_sneakSunPitch = 0.87266463f;  // 50 degrees
static const float s_sneakSunYaw = -0.7853982f;    // -45 degrees

// The mansion's (or the jail's) looping sound plays at the middle of its cells.
static const float s_sneakMansionSoundPosition = 21500.0f;

// The hints, shown on the easiest level: one every 192 frames, for 64 of them, from frame 128.
static const int s_sneakHintsFrom = 128;
static const int s_sneakHintPeriod = 192;
static const int s_sneakHintShown = 64;
static const int s_sneakHintSize = 75;
static const int s_sneakHintCount = 6;

static const int s_sneakKeyPause = 'P';
static const int s_sneakKeyPauseKey = INPUT_KEY_VIRTUAL + VK_PAUSE;
// Shows the guards' patrol costs round the player as if they were near.
static const int s_sneakKeyDebugPatrol = 'd';
static const int s_sneakDebugPatrolRadius = 6;

static const int s_sneakFrameMs = 30;
static const int s_sneakFrameSleepMs = 2;

// The places that end the game: within a cell and this near (|dx| + |dy|, thousandths of a cell).
static const int s_sneakExitNear = 999;
static const int s_sneakTavernNear = 332;
static const int s_sneakTavernDoorX = 1500;   // the tavern's door from its cell's corner
static const int s_sneakTavernDoorY = 500;
static const int s_sneakMansionNear = 249;
static const int s_sneakMansionDoorCellX = 22;
static const int s_sneakMansionDoorCellY = 19;
static const int s_sneakMansionDoorX = s_sneakMansionDoorCellX * SNEAK_CELL_SIZE;
static const int s_sneakMansionDoorY = s_sneakMansionDoorCellY * SNEAK_CELL_SIZE + SNEAK_CELL_SIZE / 2;
// The guards give up looking for the player this far into an alert.
static const int s_sneakAlertGiveUp = 7000;
static const int s_sneakAlertPrison = 1000;
static const int s_sneakMessageLineLength = 32;
static const int s_sneakNoonTime = 1200;

static __forceinline SceneModel* NewSneakModel(NiNode* parent, const char* fileName)
{
    return new SceneModel(parent, fileName, 0, 0, 0, 0, -1, 0, 0, 0, 0, 0);
}

// One frame of the town, the camera looking ahead of the player.
static __forceinline void DrawSneakFrame(int mode)
{
    SneakActor& player = g_sneakActors[SNEAK_PLAYER];
    DrawSneakTown(player.x + SafeGetAxisAlignedDistance(player.heading, s_sneakLookAhead),
                  player.y + SafeGetAxisAlignedDistance(player.heading + ANGLE_QUARTER_TURN, s_sneakLookAhead), mode);
}

static __forceinline void ShowSneakResult()
{
    WordWrap(s_sneakMessageLineLength, 0);
    ShowMessageBox(g_hudWidth / 5, g_hudHeight / 4, "snapall", 0, (unsigned long)-1, NULL, NULL, -1, 0,
                          0);
}

// Starts a looping sound at the position.
static __forceinline void StartSneakSound(int sound, float x, float y, Sound3D** handle)
{
    if (!GetAudioSystem().IsInitialised()) {
        OutputSoundRemarksF(RL_Info, "The audio manager has not been properly initialized yet", 0);
    } else {
        g_audioManager.PlaySound3D(true, sound, NULL, NiPoint3(x, y, 0.0f), -1, -1, -1, -1, -1, handle, -1.0f);
    }
}

// The town's buildings for the nation, the houses run down in a poor town; the Governor's mansion is the jail when
// escaping from prison.
static __forceinline void LoadSneakTownModels(int nation, int wealth, int bEscapingPrison)
{
    switch (nation) {
    case NAT_Spanish:
        if (wealth < s_sneakPoorTallHouses) {
            g_sneakTownModels[STM_TALL_HOUSE] = NewSneakModel(g_spSetRoot, "ts_s_2sha_d.nif");
        } else {
            g_sneakTownModels[STM_TALL_HOUSE] = NewSneakModel(g_spSetRoot, "ts_s_2sha.nif");
        }
        if (wealth < s_sneakPoorHouses) {
            g_sneakTownModels[STM_HOUSE] = NewSneakModel(g_spSetRoot, "ts_s_1sha_d.nif");
        } else {
            g_sneakTownModels[STM_HOUSE] = NewSneakModel(g_spSetRoot, "ts_s_1sha.nif");
        }
        if (wealth < s_sneakPoorTallHouses) {
            g_sneakTownModels[STM_TALL_HOUSE_B] = NewSneakModel(g_spSetRoot, "ts_s_2shb_d.nif");
        } else {
            g_sneakTownModels[STM_TALL_HOUSE_B] = NewSneakModel(g_spSetRoot, "ts_s_2shb.nif");
        }
        if (wealth < s_sneakPoorHouses) {
            g_sneakTownModels[STM_HOUSE_B] = NewSneakModel(g_spSetRoot, "ts_s_1shb_d.nif");
        } else {
            g_sneakTownModels[STM_HOUSE_B] = NewSneakModel(g_spSetRoot, "ts_s_1shb.nif");
        }
        g_sneakTownModels[STM_WALL] = NewSneakModel(g_spSetRoot, "ts_s_wall.nif");
        g_sneakTownModels[STM_BLOCK] = NewSneakModel(g_spSetRoot, "ts_s_block.nif");
        g_sneakTownModels[STM_MANSION] = NewSneakModel(g_spSetRoot, bEscapingPrison ? "jail.nif" : "ts_s_gov.nif");
        g_sneakTownModels[STM_TAVERN] = NewSneakModel(g_spSetRoot, "ts_s_tav.nif");
        g_sneakTownModels[STM_PROPS] = NewSneakModel(g_spSetRoot, "ts_s_obj_1.nif");
        g_sneakChurchModel = NewSneakModel(g_spSetRoot, "ts_s_church.nif");
        g_sneakCourtyardModel = NewSneakModel(g_spSetRoot, "ts_s_courtyard.nif");
        break;
    case NAT_French:
        if (wealth < s_sneakPoorTallHouses) {
            g_sneakTownModels[STM_TALL_HOUSE] = NewSneakModel(g_spSetRoot, "ts_f_2sha_d.nif");
        } else {
            g_sneakTownModels[STM_TALL_HOUSE] = NewSneakModel(g_spSetRoot, "ts_f_2sha.nif");
        }
        if (wealth < s_sneakPoorHouses) {
            g_sneakTownModels[STM_HOUSE] = NewSneakModel(g_spSetRoot, "ts_f_1sha_d.nif");
        } else {
            g_sneakTownModels[STM_HOUSE] = NewSneakModel(g_spSetRoot, "ts_f_1sha.nif");
        }
        if (wealth < s_sneakPoorTallHouses) {
            g_sneakTownModels[STM_TALL_HOUSE_B] = NewSneakModel(g_spSetRoot, "ts_f_2shb_d.nif");
        } else {
            g_sneakTownModels[STM_TALL_HOUSE_B] = NewSneakModel(g_spSetRoot, "ts_f_2shb.nif");
        }
        if (wealth < s_sneakPoorHouses) {
            g_sneakTownModels[STM_HOUSE_B] = NewSneakModel(g_spSetRoot, "ts_f_1shb_d.nif");
        } else {
            g_sneakTownModels[STM_HOUSE_B] = NewSneakModel(g_spSetRoot, "ts_f_1shb.nif");
        }
        g_sneakTownModels[STM_WALL] = NewSneakModel(g_spSetRoot, "ts_f_wall.nif");
        g_sneakTownModels[STM_BLOCK] = NewSneakModel(g_spSetRoot, "ts_f_block.nif");
        g_sneakTownModels[STM_MANSION] = NewSneakModel(g_spSetRoot, bEscapingPrison ? "jail.nif" : "ts_f_gov.nif");
        g_sneakTownModels[STM_TAVERN] = NewSneakModel(g_spSetRoot, "ts_f_tav.nif");
        g_sneakTownModels[STM_PROPS] = NewSneakModel(g_spSetRoot, "ts_f_obj_1.nif");
        g_sneakChurchModel = NewSneakModel(g_spSetRoot, "ts_church.nif");
        g_sneakCourtyardModel = NewSneakModel(g_spSetRoot, "ts_f_courtyard.nif");
        break;
    case NAT_Dutch:
        if (wealth < s_sneakPoorTallHouses) {
            g_sneakTownModels[STM_TALL_HOUSE] = NewSneakModel(g_spSetRoot, "ts_d_2sh_a_d.nif");
        } else {
            g_sneakTownModels[STM_TALL_HOUSE] = NewSneakModel(g_spSetRoot, "ts_d_2sh_a.nif");
        }
        if (wealth < s_sneakPoorHouses) {
            g_sneakTownModels[STM_HOUSE] = NewSneakModel(g_spSetRoot, "ts_d_1sh_d.nif");
        } else {
            g_sneakTownModels[STM_HOUSE] = NewSneakModel(g_spSetRoot, "ts_d_1sh.nif");
        }
        if (wealth < s_sneakPoorTallHouses) {
            g_sneakTownModels[STM_TALL_HOUSE_B] = NewSneakModel(g_spSetRoot, "ts_d_2sh_b_d.nif");
        } else {
            g_sneakTownModels[STM_TALL_HOUSE_B] = NewSneakModel(g_spSetRoot, "ts_d_2sh_b.nif");
        }
        if (wealth < s_sneakPoorHouses) {
            g_sneakTownModels[STM_HOUSE_B] = NewSneakModel(g_spSetRoot, "ts_d_1shb_d.nif");
        } else {
            g_sneakTownModels[STM_HOUSE_B] = NewSneakModel(g_spSetRoot, "ts_d_1shb.nif");
        }
        g_sneakTownModels[STM_WALL] = NewSneakModel(g_spSetRoot, "ts_d_wall.nif");
        g_sneakTownModels[STM_BLOCK] = NewSneakModel(g_spSetRoot, "ts_d_blck.nif");
        g_sneakTownModels[STM_MANSION] = NewSneakModel(g_spSetRoot, bEscapingPrison ? "jail.nif" : "ts_d_gov.nif");
        g_sneakTownModels[STM_TAVERN] = NewSneakModel(g_spSetRoot, "ts_d_tav.nif");
        g_sneakTownModels[STM_PROPS] = NewSneakModel(g_spSetRoot, "ts_d_obj_01.nif");
        g_sneakChurchModel = NewSneakModel(g_spSetRoot, "ts_church.nif");
        g_sneakCourtyardModel = NewSneakModel(g_spSetRoot, "ts_d_courtyard.nif");
        break;
    default:
        if (wealth < s_sneakPoorTallHouses) {
            g_sneakTownModels[STM_TALL_HOUSE] = NewSneakModel(g_spSetRoot, "ts_e_2h_d.nif");
        } else {
            g_sneakTownModels[STM_TALL_HOUSE] = NewSneakModel(g_spSetRoot, "ts_e_2h.nif");
        }
        if (wealth < s_sneakPoorHouses) {
            g_sneakTownModels[STM_HOUSE] = NewSneakModel(g_spSetRoot, "ts_e_1h_d.nif");
        } else {
            g_sneakTownModels[STM_HOUSE] = NewSneakModel(g_spSetRoot, "ts_e_1h.nif");
        }
        if (wealth < s_sneakPoorTallHouses) {
            g_sneakTownModels[STM_TALL_HOUSE_B] = NewSneakModel(g_spSetRoot, "ts_e_2hb_d.nif");
        } else {
            g_sneakTownModels[STM_TALL_HOUSE_B] = NewSneakModel(g_spSetRoot, "ts_e_2hb.nif");
        }
        if (wealth < s_sneakPoorHouses) {
            g_sneakTownModels[STM_HOUSE_B] = NewSneakModel(g_spSetRoot, "ts_e_1hb_d.nif");
        } else {
            g_sneakTownModels[STM_HOUSE_B] = NewSneakModel(g_spSetRoot, "ts_e_1hb.nif");
        }
        g_sneakTownModels[STM_WALL] = NewSneakModel(g_spSetRoot, "ts_e_wall.nif");
        g_sneakTownModels[STM_BLOCK] = NewSneakModel(g_spSetRoot, "ts_e_block.nif");
        g_sneakTownModels[STM_MANSION] = NewSneakModel(g_spSetRoot, bEscapingPrison ? "jail.nif" : "ts_e_gov.nif");
        g_sneakTownModels[STM_TAVERN] = NewSneakModel(g_spSetRoot, "ts_e_tav.nif");
        g_sneakTownModels[STM_PROPS] = NewSneakModel(g_spSetRoot, "ts_e_obj_1.nif");
        g_sneakChurchModel = NewSneakModel(g_spSetRoot, "ts_church.nif");
        g_sneakCourtyardModel = NewSneakModel(g_spSetRoot, "ts_e_courtyard.nif");
        break;
    }
    g_sneakTownModels[STM_DECORATION] = NewSneakModel(g_spSetRoot, "ts_e_obj_2.nif");
    g_sneakTownModels[STM_GROUND] = NewSneakModel(g_spSetRoot, "ts_e_grnd.dds");
    g_sneakTownModels[STM_HIDING_PLACE] = NewSneakModel(g_spSetRoot, "ts_e_hide_1.nif");
    g_sneakTownModels[STM_PALM] = NewSneakModel(g_spSetRoot, "ts_palm.nif");
}

// A new town until the player has somewhere to start: the jail's door when escaping from prison, else the first
// reachable street cell along the bottom edge.
static __forceinline void PlaceSneakPlayer(HCURSOR waitCursor)
{
    SneakActor& player = g_sneakActors[SNEAK_PLAYER];
    for (;;) {
#ifdef PIRATES_LINUX
        SdlSetCursor(waitCursor);
#else
        SetCursor(waitCursor);
#endif
        GenerateSneakMap();
        memset(g_sneakReached, 0, sizeof(g_sneakReached));
        g_sneakFloodLimit = -1;
        FloodSneakMap(s_sneakTownCentre, s_sneakTownCentre, 5);
        memset(g_sneakActors, 0, sizeof(g_sneakActors));
        if (g_bEscapingPrison) {
            player.cellX = g_sneakMansionCellX;
            player.cellY = g_sneakMansionCellY;
            player.heading = ANGLE_HALF_TURN;
            if (g_sneakMansionCellX != 0) {
                return;
            }
        } else {
            player.cellX = 0;
            for (int y = 0; y <= 0; y++) {
                for (int x = s_sneakStartFirstX; x <= s_sneakStartLastX; x += s_sneakStartStepX) {
                    if (g_sneakReached[x][y] != 0 && g_sneakMap[x][y] != SNEAK_CELL_OUTSIDE) {
                        player.cellX = x;
                        player.cellY = y;
                        if (x != 0) {
                            return;
                        }
                        break;
                    }
                }
            }
        }
    }
}

// The guards after the player: anywhere the flood reached, not near the player.
static __forceinline void PlaceSneakGuards()
{
    SneakActor& player = g_sneakActors[SNEAK_PLAYER];
    for (int i = SNEAK_PLAYER + 1; i < g_difficulty + s_sneakGuardsBase; i++) {
        SneakActor& guard = g_sneakActors[i];
        do {
            do {
                guard.cellX = rand() % s_sneakGuardAreaSize + s_sneakGuardAreaFirst;
                guard.cellY = rand() % s_sneakGuardAreaSize + s_sneakGuardAreaFirst;
            } while (g_sneakReached[guard.cellX][guard.cellY] == 0);
        } while (GetRoughDistanceFromComponents(player.cellX - guard.cellX, player.cellY - guard.cellY) <
                 s_sneakGuardMinDistance);
        guard.homeX = guard.x = guard.cellX * SNEAK_CELL_SIZE;
        guard.homeY = guard.y = guard.cellY * SNEAK_CELL_SIZE;
        guard.active = 1;
        guard.animationTime = rand() % 1000;
        guard.animation = g_sneakAnimGuardWalk;
    }
}

// The sun and the ambient light of the town, as sneak.ini has them, brighter with shadows; the shadows' colour.
static __forceinline void SetSneakLights(const NiColor& sunColor, const NiColor& ambientColor)
{
    NiLight* sun = g_pSceneLight;
    NiLight* ambient = g_pAmbientLight;
    s_sneakSavedSunColor = sun->GetDiffuseColor();
    s_sneakSavedAmbientColor = ambient->GetAmbientColor();
    s_sneakSavedSunRotation = sun->GetRotate();
    g_sneakAlertMusic = SNM_Calm;
    g_sneakMusicPlaying = SNM_Calm;
    NiColorA shadowColor;
    NiMatrix3 rotation;
    if (g_pSneakShadows->m_bEnabled) {
        rotation.FromEulerAnglesXYZ(s_sneakSunPitch, 0.0f, s_sneakSunYaw);
        sun->SetRotate(rotation);
        sun->SetDiffuseColor(sunColor);
        sun->SetDimmer(1.0f);
        sun->Update(0.0f, false);
        ambient->SetDimmer(1.0f);
        shadowColor.r = 0.0f;
        shadowColor.b = 0.2f;
        shadowColor.a = 0.45f;
    } else {
        rotation.FromEulerAnglesXYZ(s_sneakSunPitch, 0.0f, s_sneakSunYaw);
        sun->SetRotate(rotation);
        sun->SetDiffuseColor(sunColor);
        sun->SetDimmer(0.4f);
        ambient->SetDimmer(0.25f);
        shadowColor.r = 0.08f;
        shadowColor.b = 0.08f;
        shadowColor.a = 0.25f;
    }
    ambient->SetAmbientColor(ambientColor);
    shadowColor.g = 0.0f;
    g_pShadowManager->SetShadowColor(shadowColor);
}

static __forceinline void SetSneakAnimations()
{
    g_sneakAnimPlayerTurnLeft = 9;
    g_sneakAnimGuardKnockedOut = 401;
    g_sneakAnimPlayerRun = 5;
    g_sneakAnimPlayerTurnRight = 8;
    if (g_sneakVariant != 0) {
        g_sneakAnimPlayerStand = 17;
        g_sneakAnimPlayerWalk = 1;
        g_sneakAnimPlayerKnockOut = 15;
        g_sneakAnimGuardLook = 3;
        g_sneakAnimGuardLookAlert = 8;
        g_sneakAnimGuardTurnRight = 6;
        g_sneakAnimGuardTurnLeft = 7;
        g_sneakAnimGuardWalk = 21;
        g_sneakAnimGuardRun = 22;
    } else {
        g_sneakAnimPlayerStand = 6;
        g_sneakAnimPlayerWalk = 7;
        g_sneakAnimPlayerKnockOut = 27;
        g_sneakAnimPlayerStalk = 25;
        g_sneakAnimPlayerCaught = 11;
        g_sneakAnimPlayerCaughtLoop = 12;
        g_sneakAnimPlayerBack = 10;
        g_sneakAnimGuardLook = 0;
        g_sneakAnimGuardLookAlert = 13;
        g_sneakAnimGuardTurnRight = 1;
        g_sneakAnimGuardTurnLeft = 2;
        g_sneakAnimGuardWalk = 4;
        g_sneakAnimGuardSpot = 8;
        g_sneakAnimGuardRun = 20;
        g_sneakAnimGuardArrest = 10;
        g_sneakAnimGuardTurnRightAlert = 6;
        g_sneakAnimGuardTurnLeftAlert = 7;
    }
}

static __forceinline void ShowSneakHint()
{
    g_strBuffer[0] = 0;
    const char* hint = NULL;
    switch (g_sneakFrame / s_sneakHintPeriod % s_sneakHintCount) {
    case 0:
        if (!(g_sneakHints & SH_CLIMB)) {
            hint = "Try climbing over walls.";
        }
        break;
    case 1:
        if (!(g_sneakHints & SH_HIDE)) {
            hint = "You can hide behind the hay bales.";
        }
        break;
    case 2:
        if (!(g_sneakHints & SH_KNOCK_OUT)) {
            hint = "Sneak up behind guards to knock them out!";
        }
        break;
    case 3:
        hint = "White arrow signs point to your destination.";
        break;
    case 4:
        if (!(g_sneakHints & SH_RUN)) {
#ifdef PIRATES_MODERN
            // With the pad, the triggers (sneak/SneakSupport.cpp).
            hint = ChoosePrompt("Hold down shift key to run.", "Hold down <LT> or <RT> to run.");
#else
            hint = "Hold down shift key to run.";
#endif
        }
        break;
    }
    if (hint != NULL) {
        g_textFormatter.SetText(hint);
        if (g_strBuffer[0] != 0 && g_sneakFrame % s_sneakHintPeriod < s_sneakHintShown) {
            g_hudTextSize = s_sneakHintSize;
            DrawHudText(NULL, g_strBuffer, g_hudWidth / 2, g_hudHeight - 24, s_sneakHintSize, s_sneakWhite, 4,
                        -1, 0);
        }
    }
}

// The world camera's clip planes while the town is up, and as they were before.
static const float s_sneakSceneNearPlane = 500.0f;
static const float s_sneakSceneFarPlane = 100000.0f;
static float s_sneakSavedFarPlane;
static float s_sneakSavedNearPlane;
static const int s_sneakScreenId = SCREEN_DRAW_ALL & ~SCREEN_DRAW_SKY;

// Sets the sneaking scene up: the town's sounds, the lighting (g_pSneakShadows), the keypad, the sneaking screen, the
// camera's clip planes and no fog.
void SetUpSneakScene()
{
    StartSneakSounds();
    g_pSneakShadows = new SneakShadows;
    LoadKeypadModels(KPL_Sneak);
    PushScreenState(s_sneakScreenId);
    NiFrustum frustum = g_spCamera->GetViewFrustum();
    s_sneakSavedFarPlane = frustum.m_fFar;
    s_sneakSavedNearPlane = frustum.m_fNear;
    SetCameraNearFar(g_spCamera, s_sneakSceneNearPlane, s_sneakSceneFarPlane);
    ((NiFogProperty*)g_spSceneRoot->GetProperty(NiProperty::FOG))->SetFog(false);
    g_sneakCameraYaw = 0;
}

// Undoes SetUpSneakScene.
void TearDownSneakScene()
{
    StopSneakSounds();
    if (g_pSneakShadows != NULL) {
        delete g_pSneakShadows;
        g_pSneakShadows = NULL;
    }
    PopScreenState();
    SetCameraNearFar(g_spCamera, s_sneakSavedNearPlane, s_sneakSavedFarPlane);
    ((NiFogProperty*)g_spSceneRoot->GetProperty(NiProperty::FOG))->SetFog(true);
}

int SneakAroundTown(int cityIndex, eNation nation, int variant, int bEscapingPrison)
{
#ifdef PIRATES_MODERN
    // Iron-man (game/Challenge.h): a window close while sneaking is the original's. The replay of a loaded fight takes
    // a decided sneak's result (and where it led), and has the player caught in one a close cut short (also the
    // prison's escape, resumed).
    IronManScene ironManScene;
    {
        int result;
        int destination;
        int replay = ironManScene.Replay(&result, &destination);
        if (replay != IRP_Play) {
            g_lastCityVisited = cityIndex;
            if (replay == IRP_Lost) {
                g_textFormatter.SetText("The guards have been alerted! You are dragged off to prison.\n");
                WordWrap(s_sneakMessageLineLength, 0);
                ironManScene.Result(0, 0, false);
                return 0;
            }
            g_sneakDestination = (char)destination;
            return result;
        }
        ironManScene.Started();
    }
#endif
    g_lastCityVisited = cityIndex;
    bool waterShown = g_pWater->m_bShown;
    g_pWater->Hide();
    if (cityIndex == SNEAK_TEST_TOWN) {
        cityIndex = 0;
        g_textFormatter.SetText("Choose Town!\n Spanish.\n English.\n French.\n Dutch.\n");
        g_cityStats[0].nation = (char)ShowMessageBox(0, 0, NULL, 0, (unsigned long)-1, NULL, NULL, -1, 0, 0);
        if (g_cityStats[0].nation == -1) {
            return -1;
        }
        g_lastCityVisited = 0;
        g_textFormatter.SetText("Choose Prosperity!\n Poor\n Rich\n");
        g_cityStats[0].wealthLevel =
            ShowMessageBox(0, g_hudHeight / 3, NULL, 0, (unsigned long)-1, NULL, NULL, -1, 0, 0) == 1
                ? s_sneakRichTown
                : 0;
        if (g_cityStats[0].wealthLevel == -1) {
            return -1;
        }
    }
    HCURSOR waitCursor = g_hWaitCursor;
    if (waitCursor == NULL) {
#ifdef PIRATES_LINUX
        waitCursor = SdlLoadCursor(IDC_WAIT);
#else
        waitCursor = LoadCursorA(NULL, IDC_WAIT);
#endif
    }
#ifdef PIRATES_LINUX
    HCURSOR previousCursor = SdlGetCursor();
    SdlSetCursor(waitCursor);
#else
    HCURSOR previousCursor = GetCursor();
    SetCursor(waitCursor);
#endif
    int result;
    {
        SetUpSneakScene();
        NiColorA savedShadowColor = g_pShadowManager->m_shadowColor;
        IniFile ini;
        ini.Load("data\\sneak.ini");
        ini.SetGroup("SNEAK");
        g_sneakVariant = variant;
        g_bEscapingPrison = bEscapingPrison;
        NiColor ambientColor(0.0f, 0.0f, 0.0f);
        NiColor sunColor(0.0f, 0.0f, 0.0f);
        float intensityMod;
        float redGreenMod;
        float ambientMod;
        ini.GetFloat("AmbientRed", &ambientColor.r);
        ini.GetFloat("AmbientGreen", &ambientColor.g);
        ini.GetFloat("AmbientBlue", &ambientColor.b);
        ini.GetFloat("DirRed", &sunColor.r);
        ini.GetFloat("DirGreen", &sunColor.g);
        ini.GetFloat("DirBlue", &sunColor.b);
        ini.GetFloat("IntesityMod", &intensityMod);
        ini.GetFloat("RedGreenMod", &redGreenMod);
        ini.GetFloat("Ambient", &ambientMod);
        g_pSneakShadows->SetLightLevels(intensityMod, redGreenMod, ambientMod);
        NiColor background(0.05f, 0.05f, 0.35f);
        NiRenderer::GetRenderer()->SetBackgroundColor(background);
        memset(g_sneakTownModels, 0, sizeof(g_sneakTownModels));
        SceneModelPtr spTorch =
            new SceneModel("fx_torch_fire.nif", 0, g_spActorRoot, 0, 0, 0, 0, s_sneakWhite, 0, 0, 0, 0);
        g_pSneakShadows->Enable(true);
        g_sneakDockModel = NewSneakModel(g_spSetRoot, "ts_dock.nif");
        g_sneakSignModel = NewSneakModel(g_spSetRoot, "ts_sign.nif");
        for (int i = 0; i < SNEAK_EXIT_CREW_COUNT; i++) {
            g_sneakExitCrewModels[i] =
                CreateCrewmanModel(s_sneakExitCrewKind, i, (unsigned int)-1, 0, 0, 0, -1, g_spCutsceneRoot);
        }
        CityStats& city = g_cityStats[cityIndex];
        LoadSneakTownModels(city.nation, city.wealthLevel, bEscapingPrison);
        g_sneakPlayerModel = LoadCharacterModel(g_spCutsceneRoot, bEscapingPrison ? "pc_sneak_rags.kfm" : "pc_sneak_base.kfm",
                                          0, 0, 0, 0, s_sneakWhite, 0, 0, 0, 0, 0);
        // The characters' lights come from the sun's side of the sky only with the shadows on.
        float lightX = g_pSneakShadows->m_bEnabled ? 1.0f : -1.0f;
        SetModelLightDirection(g_sneakPlayerModel, NiPoint3(lightX, 1.0f, -1.0f));
        SetModelLightDirection(g_sneakExitCrewModels[0], NiPoint3(lightX, 1.0f, -1.0f));
        SetModelLightDirection(g_sneakExitCrewModels[1], NiPoint3(lightX, 1.0f, -1.0f));
        SetModelLightDirection(g_sneakExitCrewModels[2], NiPoint3(lightX, 1.0f, -1.0f));
        switch (city.nation) {
        case NAT_English:
            g_sneakGuardModels[0] = NewSneakModel(g_spCutsceneRoot, "twn_grd_e.kfm");
            break;
        case NAT_French:
            g_sneakGuardModels[0] = NewSneakModel(g_spCutsceneRoot, "twn_grd_f.kfm");
            break;
        case NAT_Dutch:
            g_sneakGuardModels[0] = NewSneakModel(g_spCutsceneRoot, "twn_grd_d.kfm");
            break;
        default:
            g_sneakGuardModels[0] = NewSneakModel(g_spCutsceneRoot, "twn_grd_s.kfm");
            break;
        }
        for (int i = 1; i < SNEAK_ACTOR_COUNT; i++) {
            g_sneakGuardModels[i] = g_sneakGuardModels[0]->Clone(0);
        }
        g_sneakColumnFireModel =
            new SceneModel("columnfire.nif", 0, g_spSetRoot, 0, 0, 0, 0, s_sneakWhite, 0, 0, 0, 0);
        g_sneakGroundModel = new SceneModel("Ground.nif", 0, g_spSetRoot, 0, 0, 0, 0, s_sneakWhite, 0, 0, 0, 0);
        g_pSneakShadows->AddStaticModel(g_sneakGroundModel);
        g_pSneakShadows->AddStaticModel(g_sneakDockModel);
        g_pSneakShadows->AddStaticModel(g_sneakChurchModel);
        g_pSneakShadows->AddStaticModel(g_sneakCourtyardModel);
        for (int i = 0; i < SNEAK_TOWN_MODEL_COUNT; i++) {
            if (i != STM_GROUND && g_sneakTownModels[i] != NULL) {
                g_pSneakShadows->AddStaticModel(g_sneakTownModels[i]);
            }
        }
        g_sneakLightRig =
            new SceneModel("SneakDEMO_light_rig.nif", 0, g_spSetRoot, 0, 0, 0, 0, s_sneakWhite, 0, 0, 0, 0);
        if (bEscapingPrison) {
            AttachEffectToDummies(g_sneakTownModels[STM_MANSION], "fx_torchfire", spTorch, s_sneakTorchFadeMs, s_sneakNoTime);
        }

        PlaceSneakPlayer(waitCursor);
        SneakActor& player = g_sneakActors[SNEAK_PLAYER];
        if (g_bEscapingPrison) {
            StartSneakSound(S3D_Town_JailSneakAmb, s_sneakMansionSoundPosition, s_sneakMansionSoundPosition,
                            &g_sneakJailSound);
        } else {
            StartSneakSound(S3D_Town_MansionSneakAmb, s_sneakMansionSoundPosition, s_sneakMansionSoundPosition,
                            &g_sneakMansionSound);
        }
        StartSneakSound(S3D_Town_TavernSneakAmb, (float)(g_sneakTavernCellX * SNEAK_CELL_SIZE - SNEAK_CELL_SIZE / 2),
                        (float)(g_sneakTavernCellY * SNEAK_CELL_SIZE - SNEAK_CELL_SIZE / 2), &g_sneakTavernSound);
        g_cameraTargetY = player.cellY * SNEAK_CELL_SIZE;
        g_cameraTargetX = player.cellX * SNEAK_CELL_SIZE;
        player.animation = g_sneakAnimPlayerStand;
        g_sneakPlayerCellY = player.cellY;
        g_sneakCameraDistanceRate = 0;
        g_sneakPlayerCellX = player.cellX;
        g_sneakCameraHeading = s_sneakCameraStartHeading;
        g_sneakCameraDistance = s_sneakCameraStartDistance;
        player.x = g_cameraTargetX;
        player.y = g_cameraTargetY;
        memset(g_sneakPatrolCost, 0, sizeof(g_sneakPatrolCost));
        for (int x = 0; x < SNEAK_MAP_SIZE; x++) {
            for (int y = 0; y < SNEAK_MAP_SIZE; y++) {
                g_sneakPatrolCost[x][y] = rand() % s_sneakPatrolCostSpread + s_sneakPatrolCostBase;
            }
        }
        PlaceSneakGuards();
        memset(g_sneakTownspeople, 0, sizeof(g_sneakTownspeople));
        SetSneakLights(sunColor, ambientColor);
        SetSneakAnimations();
        g_sneakFrame = s_sneakFirstFrame;
        g_sneakAnimGuardComeTo = 402;
        g_sneakCaughtTime = 0;
        g_sneakSpottedTime = 0;
        g_sneakAlert = 0;
        g_sneakIdleTime = s_sneakIdleStartTime;
        g_sneakIdleStartLength = (int)(g_sneakPlayerModel->GetAnimationDuration(SPA_IDLE_START) * 1000.0f);
        g_sneakIdleLoopLength = (int)(g_sneakPlayerModel->GetAnimationDuration(SPA_IDLE) * 1000.0f);
        g_sneakIdleEndLength = (int)(g_sneakPlayerModel->GetAnimationDuration(SPA_IDLE_END) * 1000.0f);
        int drawMode = SDM_NEAR_CELLS;
        g_sneakLastNearestGuardDistance = 0;
        bool done = false;
#ifdef PIRATES_LINUX
        SdlSetCursor(previousCursor);
#else
        SetCursor(previousCursor);
#endif
#ifdef PIRATES_MODERN
        // The scene has no keypad to name the pad's buttons (sneak/SneakSupport.cpp reads the stick and triggers).
        PadLegendScope legend("<LS> Move   <LT> <RT> Run   <DPADLEFT> Pause   <START> Menu");
#endif

#ifdef PIRATES_MODERN
        // g_sneakFrame counts the original's updates by the clock, so that the hints, the guards' street stamps and
        // the sneak's other schedules keep their times at any frame rate.
        double updates = s_sneakFirstFrame;
#endif
        for (;;) {
            g_pSneakShadows->ClearFrameLists();
#ifndef PIRATES_MODERN
            int frameStart = GetElapsedTimeMs();
#endif
            UpdateSneakSounds(g_sneakPlayerModel, g_sneakPlayerCellX, g_sneakPlayerCellY);
            if (!(g_gameFlags & GF_Paused)) {
                UpdateSneakPlayerAndGuards();
                UpdateSneakTownspeople();
            }
            DrawSneakFrame(drawMode);
            if (drawMode > SDM_NEAR_CELLS) {
                drawMode--;
            }
#ifdef PIRATES_MODERN
            updates += FrameTicks(SNEAK_TICK_MS);
            g_sneakFrame = (int)updates;
#else
            g_sneakFrame++;
#endif
            if (g_difficulty == 0 && g_sneakFrame > s_sneakHintsFrom) {
                ShowSneakHint();
            }
            switch (GetInput("Sneak")) {
            case VK_ESCAPE:
                g_pPauseMenu->Run(PMP_Options, false, false, true);
                break;
            case s_sneakKeyPause:
            case s_sneakKeyPauseKey:
                g_gameFlags ^= GF_Paused;
                if (g_gameFlags & GF_Paused) {
                    g_audioManager.Pause(true, false);
                } else {
                    g_audioManager.Resume(true);
                }
                break;
            case s_sneakKeyDebugPatrol:
                for (int x = 0; x < SNEAK_MAP_SIZE; x++) {
                    for (int y = 0; y < SNEAK_MAP_SIZE; y++) {
                        if (g_sneakMap[x][y] == SNEAK_CELL_STREET) {
                            int distance =
                                GetRoughDistanceFromComponents(x - g_sneakPlayerCellX, y - g_sneakPlayerCellY);
                            if (distance < s_sneakDebugPatrolRadius) {
                                g_sneakPatrolCost[x][y] = distance + s_sneakPatrolCostBase;
                            }
                        }
                    }
                }
                break;
            }
            // The modern build paces the frame in RenderFrame (render/FramePacing.h).
#ifndef PIRATES_MODERN
            while (!(g_gameFlags & GF_NoFrameLimit)) {
                if ((int)(GetElapsedTimeMs() - frameStart) > s_sneakFrameMs) {
                    break;
                }
                Sleep(s_sneakFrameSleepMs);
            }
#endif

            if (GetRoughDistanceFromComponents(g_sneakPlayerCellX - g_sneakExitX, g_sneakPlayerCellY - g_sneakExitY) <= 1
                && abs(player.x - g_sneakExitX * SNEAK_CELL_SIZE) + abs(player.y - g_sneakExitY * SNEAK_CELL_SIZE)
                       < s_sneakExitNear) {
                DrawSneakFrame(drawMode);
                if (g_bEscapingPrison) {
                    g_textFormatter.SetText(
                        "You escape the clutches of your captors to enjoy a happy reunion with your crew.\n");
                } else {
                    g_textFormatter.SetText("You leave town.\n");
                    g_sneakDestination = SD_LeftTown;
                }
                ShowSneakResult();
                done = true;
            }
            if (!g_bEscapingPrison &&
                GetRoughDistanceFromComponents(g_sneakPlayerCellX - g_sneakTavernCellX + 1,
                                               g_sneakPlayerCellY - g_sneakTavernCellY) <= 1 &&
                abs(player.x - g_sneakTavernCellX * SNEAK_CELL_SIZE + s_sneakTavernDoorX) +
                        abs(player.y - g_sneakTavernCellY * SNEAK_CELL_SIZE + s_sneakTavernDoorY) <
                    s_sneakTavernNear) {
                DrawSneakFrame(drawMode);
                g_textFormatter.SetText("You avoid the guards and arrive at the tavern.\n");
                ShowSneakResult();
                g_sneakDestination = SD_Tavern;
                done = true;
            }
            if (!g_bEscapingPrison &&
                GetRoughDistanceFromComponents(g_sneakPlayerCellX - s_sneakMansionDoorCellX,
                                               g_sneakPlayerCellY - s_sneakMansionDoorCellY) < 1 &&
                abs(player.x - s_sneakMansionDoorX) + abs(player.y - s_sneakMansionDoorY) < s_sneakMansionNear) {
                DrawSneakFrame(drawMode);
                g_textFormatter.SetText("You avoid the guards and arrive at the Governor's mansion.\n");
                ShowSneakResult();
                g_sneakDestination = SD_GovernorsMansion;
                break;
            }
            if (done || g_sneakAlert > s_sneakAlertGiveUp || g_bQuitting) {
                break;
            }
        }

        if (g_sneakAlert > s_sneakAlertPrison) {
            g_textFormatter.SetText("The guards have been alerted! You are dragged off to prison.\n");
            WordWrap(s_sneakMessageLineLength, 0);
            // Never true: the test town's -1 is 0 by now.
            if (cityIndex == SNEAK_TEST_TOWN) {
                DrawSneakFrame(drawMode);
                ShowMessageBox(g_hudWidth / 5, g_hudHeight / 4, "snapall", 0, (unsigned long)-1, NULL,
                                      NULL, -1, 0, 0);
            }
        }
        g_pSneakShadows->ClearFrameLists();
        if (bEscapingPrison) {
            RemoveEffectFromDummies(g_sneakTownModels[STM_MANSION], "fx_torchfire", spTorch);
        }
        g_pShadowManager->SetShadowColor(savedShadowColor);
        SetTimeOfDay(s_sneakNoonTime);
        g_bUpdateEffects = 1;
        if (g_sneakVariant != 0) {
            delete g_sneakTownspersonModels[1];
            delete g_sneakTownspersonModels[2];
            delete g_sneakTownspersonModels[3];
            delete g_sneakTownspersonModels[4];
            delete g_sneakTownspersonModels[5];
            delete g_sneakTownspersonModels[6];
        }
        delete g_sneakTownModels[STM_DECORATION];
        delete g_sneakTownModels[STM_BLOCK];
        delete g_sneakTownModels[STM_TALL_HOUSE];
        delete g_sneakTownModels[STM_HOUSE];
        delete g_sneakTownModels[STM_WALL];
        delete g_sneakTownModels[STM_GROUND];
        delete g_sneakTownModels[STM_PROPS];
        delete g_sneakTownModels[STM_HIDING_PLACE];
        delete g_sneakTownModels[STM_PALM];
        delete g_sneakTownModels[STM_MANSION];
        delete g_sneakTownModels[STM_TAVERN];
        delete g_sneakTownModels[STM_TALL_HOUSE_B];
        delete g_sneakTownModels[STM_HOUSE_B];
        delete g_sneakDockModel;
        delete g_sneakChurchModel;
        delete g_sneakCourtyardModel;
        delete g_sneakSignModel;
        delete g_sneakLightRig;
        delete g_sneakGroundModel;
        delete g_sneakColumnFireModel;
        delete g_sneakPlayerModel;
        for (int i = 0; i < SNEAK_ACTOR_COUNT; i++) {
            delete g_sneakGuardModels[i];
        }
        TearDownSneakScene();
        g_pSceneLight->SetDiffuseColor(s_sneakSavedSunColor);
        g_pAmbientLight->SetAmbientColor(s_sneakSavedAmbientColor);
        g_pSceneLight->SetRotate(s_sneakSavedSunRotation);
        if (waterShown) {
            g_pWater->Show();
        }
        result = g_sneakAlert <= s_sneakAlertPrison;
    }
#ifdef PIRATES_LINUX
    SdlSetCursor(previousCursor);
#else
    SetCursor(previousCursor);
#endif
#ifdef PIRATES_MODERN
    ironManScene.Result(result, g_sneakDestination, false);
#endif
    return result;
}

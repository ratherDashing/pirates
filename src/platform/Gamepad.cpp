#include "platform/Gamepad.h"

#include <math.h>
#include <mmsystem.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "core/Remarks.h"
#include "core/TextFormat.h"
#include "game/GameGlobals.h"
#include "input/Input.h"
#include "platform/MovieAndGamepad.h"
#include "render/FShadowManager.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/SceneModel.h"
#include "render/SceneModelSetup.h"
#ifdef PIRATES_MODERN
#include <SDL3/SDL_atomic.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_joystick.h>
#include <stdio.h>

#include "core/FileStream.h"
#include "core/TextWrap.h"
#include "menu/PauseMenu.h"
#include "platform/Application.h"
#include "platform/HeadlessScript.h"
#include "platform/WinMain.h"
#include "ui/MessageBox.h"
#endif

enum {
    GAMEPAD_PORT_COUNT = 4,
    GAMEPAD_PORTS_PRESENT = 1,  // the joystick stands in for the pad in port 0
    GAMEPAD_PLAYER_COUNT = 2,
    GAMEPAD_CHANNEL_BUTTONS = 0,
    GAMEPAD_CHANNEL_ANALOG = 8,
    GAMEPAD_CHANNEL_THUMBS = 16,
    GAMEPAD_DIGITAL_BUTTON_COUNT = 8,
    GAMEPAD_ANALOG_BUTTON_COUNT = 8,
    GAMEPAD_THUMB_AXIS_COUNT = 4,
};

enum eGamepadButton {
    GPB_DPadUp = 0x01,
    GPB_DPadDown = 0x02,
    GPB_DPadLeft = 0x04,
    GPB_DPadRight = 0x08,
    GPB_Start = 0x10,
    GPB_Back = 0x20,
    GPB_LeftThumb = 0x40,
    GPB_RightThumb = 0x80,
};

enum eGamepadAnalogButton {
    GPA_A = 0,
    GPA_B = 1,
    GPA_X = 2,
    GPA_Y = 3,
    GPA_Black = 4,
    GPA_White = 5,
    GPA_LeftTrigger = 6,
    GPA_RightTrigger = 7,
};

enum eGamepadThumbAxis {
    GPT_LeftX = 0,
    GPT_LeftY = 1,
    GPT_RightX = 2,
    GPT_RightY = 3,
};

// The Xbox gamepad's input and rumble records; the PC build fills them from the WinMM joystick.
struct Gamepad {
    WORD buttons;
    BYTE analogButtons[GAMEPAD_ANALOG_BUTTON_COUNT];
    SHORT thumbs[GAMEPAD_THUMB_AXIS_COUNT];
};

struct GamepadState {
    DWORD packetNumber;
    Gamepad gamepad;
};

struct GamepadFeedbackHeader {
    DWORD status;
    HANDLE event;
    BYTE reserved[58];
};

struct GamepadRumble {
    WORD leftMotorSpeed;
    WORD rightMotorSpeed;
};

struct GamepadFeedback {
    GamepadFeedbackHeader header;
    GamepadRumble rumble;
};

struct GamepadPort {
    HANDLE device;
    GamepadState state;
    GamepadFeedback feedback;
};

char g_bGamepadReconnectActive;

static const char* s_gamepadRemarksGroup = "GamePad";
// Registered when the program starts, as the original's static initialiser does (the id is not used).
static const char* s_gamepadRemarksGroupId = RegisterRemarkGroup(s_gamepadRemarksGroup);
#ifdef PIRATES_MODERN
// The modern build starts with the radial shape's dead zone (platform/Gamepad.h's g_gamepadDeadZoneShape).
static float s_gamepadThumbDeadZone = GAMEPAD_DEAD_ZONE_RADIAL_DEFAULT;
#else
static float s_gamepadThumbDeadZone = 0.375f;
#endif
static MMRESULT s_gamepadJoystickStatus = JOYERR_UNPLUGGED;
static GamepadPort s_gamepadPorts[GAMEPAD_PORT_COUNT];
static int s_openGamepadCount;
static DWORD s_connectedGamepadPorts;
static bool s_gamepadConnected[GAMEPAD_PORT_COUNT];
static bool s_bGamepadReconnectScreenEnabled;

#ifdef PIRATES_MODERN
bool g_bGamepadEnabled = true;
bool g_bGamepadVibration = true;
int g_duelChordMs = DUEL_CHORD_MS_DEFAULT;
int g_gamepadDeadZoneShape = GAMEPAD_DEAD_ZONE_RADIAL;
int g_gamepadRumbleStrength = GAMEPAD_RUMBLE_STRENGTH_MAX;
int g_gamepadNintendoLayout = 0;

float GetGamepadDeadZone() {
    return s_gamepadThumbDeadZone;
}

void SetGamepadDeadZone(float deadZone) {
    s_gamepadThumbDeadZone = deadZone < 0.0f ? 0.0f : deadZone > GAMEPAD_DEAD_ZONE_MAX ? GAMEPAD_DEAD_ZONE_MAX : deadZone;
}

// The pads through SDL3. A port's SDL_Gamepad is opened when the pad comes in and closed when it goes; the port's
// device handle (OpenGamepadDevice) follows it at the next poll, as the Xbox's did on its notifications.
static bool s_bSdlStarted;
static SDL_Gamepad* s_sdlGamepads[GAMEPAD_PORT_COUNT];
// Ports opened outside GetGamepadChanges (when the pads start), reported as insertions by its next call.
static DWORD s_pendingInsertions;
// The device whose button was used last (IsLastButtonInputGamepad) and, for a pad, its port (-1: none yet); and the
// mouse moved since the pad's last press, which gives it the pointer and the selection (IsLastInputGamepad).
static bool s_bLastInputFromPad;
static int s_lastInputPort = -1;
static bool s_bMousePointerInUse;
// The mouse's last position that counted as input: a WM_MOUSEMOVE nearer than s_mouseInputDistance to it does not.
static int s_lastMouseInputX = -1;
static int s_lastMouseInputY = -1;
static const int s_mouseInputDistance = 8;
// RunGamepadDisconnectPause: a pad in use was pulled out, and the pause is up.
static bool s_bDisconnectPending;
static bool s_bDisconnectPauseUp;
// The thumbs past this fraction of their travel read as full (the inner dead zone is s_gamepadThumbDeadZone), so a
// stick whose gate stops short still reaches the end: steering takes its hardest turn only at full travel.
static const float s_gamepadThumbOuterZone = 0.95f;
// The triggers read 0 up to XInput's threshold (XINPUT_GAMEPAD_TRIGGER_THRESHOLD, of 255): the maps take any value
// above 0 as held, and a trigger at rest is not always at 0.
static const int s_gamepadTriggerThreshold = 30;
// A trigger held reads as held until it is back below this (of 255): one pulled to about the threshold would
// otherwise flicker between held and let go, and each flicker is a press (a second turn in the dance, which spoils
// its flourish).
static const int s_gamepadTriggerReleaseThreshold = 15;
// Each port's triggers, held at the last read (GPA_LeftTrigger, GPA_RightTrigger).
static bool s_gamepadTriggerHeld[GAMEPAD_PORT_COUNT][2];
// A rumble lasts this long unless it is sent again: the ramps (UpdateGamepadRumble) send it every frame, so the
// motors stop by themselves when the game stops driving them.
static const Uint32 s_gamepadRumbleMs = 250;
// /headlesstest: the script's pad (platform/HeadlessScript.h), an SDL virtual pad and the only pad read; 0 when it
// is not attached.
static SDL_JoystickID s_headlessPadId;
// The buttons that went down and up since each port's last read, from SDL's events (WatchGamepadButtonEvents), as
// SDL_GamepadButton bits: a button pressed and let go between two reads would not be seen in the pad's state.
static SDL_AtomicInt s_gamepadDownEdges[GAMEPAD_PORT_COUNT];
static SDL_AtomicInt s_gamepadUpEdges[GAMEPAD_PORT_COUNT];
// Per port, as SDL_GamepadButton bits: the buttons as the last read gave them out, as the pad had them then, and the
// ones with a whole press still to give out (ReadGamepadButtons).
static unsigned int s_gamepadButtonsReported[GAMEPAD_PORT_COUNT];
static unsigned int s_gamepadButtonsActual[GAMEPAD_PORT_COUNT];
static unsigned int s_gamepadButtonsOwed[GAMEPAD_PORT_COUNT];
// The sticks for the analog reads (GetGamepadAnalogThumb), by port and eGamepadThumbAxis.
static float s_gamepadAnalogThumbs[GAMEPAD_PORT_COUNT][GAMEPAD_THUMB_AXIS_COUNT];
// The extra buttons (eGamepadExtraButton): held on each port, and when each last went down on any (g_gamepadTimeMs).
static unsigned char s_gamepadExtraHeld[GAMEPAD_PORT_COUNT];
static unsigned int s_gamepadExtraPressTimeMs[GAMEPAD_EXTRA_BUTTON_COUNT];
// A mapping database the player may put beside the game's files or in the saves folder (SDL's
// gamecontrollerdb.txt format), for a pad SDL does not know. None ships.
static const char* const s_gamepadMappingFile = "gamecontrollerdb.txt";
#endif

static bool OutputGamepadRemarksF(int level, const char* format, ...) {
    if (!g_bOutputRemarks || (level != 0 && g_remarkLevels == 0)) {
        return false;
    }
    va_list args;
    va_start(args, format);
    return OutputRemarksVF(s_gamepadRemarksGroup, level, format, args);
}

static HANDLE OpenGamepadDevice() {
    ++s_openGamepadCount;
    return (HANDLE)1;
}

static void CloseGamepadDevice() {
    --s_openGamepadCount;
}

#ifdef PIRATES_MODERN
// /headlesstest: what the pads do, in the debugger output ("headless: pad ..."), for the scripted runs to check.
static void LogHeadlessPad(const char* format, ...) {
    if (!g_bHeadlessTest) {
        return;
    }
    char text[256] = "headless: pad ";
    size_t prefix = strlen(text);
    va_list args;
    va_start(args, format);
    _vsnprintf(text + prefix, sizeof(text) - prefix - 2, format, args);
    va_end(args);
    text[sizeof(text) - 2] = '\0';
    strcat(text, "\n");
    OutputDebugStringA(text);
}

static int FindSdlGamepadPort(SDL_JoystickID id) {
    for (int port = 0; port < GAMEPAD_PORT_COUNT; ++port) {
        if (s_sdlGamepads[port] != NULL && SDL_GetGamepadID(s_sdlGamepads[port]) == id) {
            return port;
        }
    }
    return -1;
}

// Opens the pad into the first free port: the port, or -1 (all four taken, already open, or not to be read).
static int OpenSdlGamepad(SDL_JoystickID id) {
    if (FindSdlGamepadPort(id) >= 0 || (g_bHeadlessTest && id != s_headlessPadId)) {
        return -1;
    }
    for (int port = 0; port < GAMEPAD_PORT_COUNT; ++port) {
        if (s_sdlGamepads[port] != NULL) {
            continue;
        }
        SDL_Gamepad* gamepad = SDL_OpenGamepad(id);
        if (gamepad == NULL) {
            OutputGamepadRemarksF(1, "SDL_OpenGamepad: %s", SDL_GetError());
            return -1;
        }
        s_sdlGamepads[port] = gamepad;
        SDL_SetAtomicInt(&s_gamepadDownEdges[port], 0);
        SDL_SetAtomicInt(&s_gamepadUpEdges[port], 0);
        s_gamepadButtonsReported[port] = 0;
        s_gamepadButtonsActual[port] = 0;
        s_gamepadButtonsOwed[port] = 0;
        // Every pad is player 1's (D11): the pad's player light shows 1, not the order it was plugged in.
        SDL_SetGamepadPlayerIndex(gamepad, 0);
        OutputGamepadRemarksF(1, "GamePad[%d]: %s (type %d)", port, SDL_GetGamepadName(gamepad),
                              (int)SDL_GetGamepadType(gamepad));
        LogHeadlessPad("%d in: %s (type %d)", port, SDL_GetGamepadName(gamepad), (int)SDL_GetGamepadType(gamepad));
        return port;
    }
    return -1;
}

static void CloseSdlGamepad(int port) {
    LogHeadlessPad("%d out", port);
    SDL_CloseGamepad(s_sdlGamepads[port]);
    s_sdlGamepads[port] = NULL;
}

// Opens every pad SDL has that has no port yet: the ports opened.
static DWORD OpenWaitingSdlGamepads() {
    DWORD opened = 0;
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    if (ids != NULL) {
        for (int i = 0; i < count; ++i) {
            int port = OpenSdlGamepad(ids[i]);
            if (port >= 0) {
                opened |= 1 << port;
            }
        }
        SDL_free(ids);
    }
    return opened;
}

static bool SDLCALL HeadlessPadRumble(void*, Uint16 low, Uint16 high) {
    char text[64];
    sprintf(text, "headless: pad rumble %u %u\n", (unsigned int)low, (unsigned int)high);
    OutputDebugStringA(text);
    return true;
}

// The family the script's pad passes for while attached (eHeadlessPadFamily).
static int s_headlessPadFamily;

// The script's pad: a virtual SDL gamepad with the standard buttons and axes, in SDL's order, with the USB ids of a
// pad of the family (SDL tells the family from them).
static void AttachHeadlessPad(int family) {
    static const Uint16 s_headlessPadIds[][2] = {{0x045e, 0x0b12}, {0x054c, 0x0ce6}, {0x057e, 0x2009},
                                                 {0x28de, 0x1205}, {0x28de, 0x11ff}};
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = HEADLESS_PAD_BUTTONS;
    desc.button_mask = (1u << HEADLESS_PAD_BUTTONS) - 1;
    desc.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    desc.name = "Headless test pad";
    if (family < 0 || family > HEADLESS_PAD_FAMILY_SteamVirtual) {
        family = HEADLESS_PAD_FAMILY_Xbox;
    }
    desc.vendor_id = s_headlessPadIds[family][0];
    desc.product_id = s_headlessPadIds[family][1];
    s_headlessPadFamily = family;
    desc.Rumble = HeadlessPadRumble;
    s_headlessPadId = SDL_AttachVirtualJoystick(&desc);
    if (s_headlessPadId == 0) {
        OutputGamepadRemarksF(1, "SDL_AttachVirtualJoystick: %s", SDL_GetError());
    }
}

// Plugs the script's pad in or out as the script has it, and gives it the script's buttons and axes (SDL applies
// them at its next update, in the event pump).
static void SyncHeadlessPad() {
    HeadlessPadState state;
    GetHeadlessPad(&state);
    if (s_headlessPadId != 0 && state.plugged && state.family != s_headlessPadFamily) {
        SDL_DetachVirtualJoystick(s_headlessPadId);
        s_headlessPadId = 0;
    }
    if (state.plugged && s_headlessPadId == 0) {
        AttachHeadlessPad(state.family);
    } else if (!state.plugged && s_headlessPadId != 0) {
        SDL_DetachVirtualJoystick(s_headlessPadId);
        s_headlessPadId = 0;
    }
    int port = s_headlessPadId != 0 ? FindSdlGamepadPort(s_headlessPadId) : -1;
    if (port < 0) {
        return;
    }
    SDL_Joystick* joystick = SDL_GetGamepadJoystick(s_sdlGamepads[port]);
    // A press the script began and ended since the last call: down for one update of SDL's, so that its events come
    // as a real pad's quick tap does; the loop below lets it go.
    static unsigned int s_headlessButtonsSynced;
    unsigned int taps = state.tapped & ~state.buttons & ~s_headlessButtonsSynced;
    if (taps != 0) {
        for (int button = 0; button < HEADLESS_PAD_BUTTONS; ++button) {
            if (taps >> button & 1) {
                SDL_SetJoystickVirtualButton(joystick, button, true);
            }
        }
        SDL_UpdateJoysticks();
        LogHeadlessPad("%d tap %x", port, taps);
    }
    s_headlessButtonsSynced = state.buttons;
    for (int button = 0; button < HEADLESS_PAD_BUTTONS; ++button) {
        SDL_SetJoystickVirtualButton(joystick, button, (state.buttons >> button & 1) != 0);
    }
    for (int axis = 0; axis < SDL_GAMEPAD_AXIS_COUNT; ++axis) {
        SDL_SetJoystickVirtualAxis(joystick, axis, state.axes[axis]);
    }
}

// SDL's event watch: notes each pad button going down or up as its event is queued, whoever takes the event from
// the queue afterwards (on Linux the window's pump does, platform/SdlHost.cpp). SDL may call it from another thread.
static bool SDLCALL WatchGamepadButtonEvents(void*, SDL_Event* event) {
    if (event->type != SDL_EVENT_GAMEPAD_BUTTON_DOWN && event->type != SDL_EVENT_GAMEPAD_BUTTON_UP) {
        return true;
    }
    int port = FindSdlGamepadPort(event->gbutton.which);
    if (port < 0 || event->gbutton.button >= 32) {
        return true;
    }
    SDL_AtomicInt* edges = event->gbutton.down ? &s_gamepadDownEdges[port] : &s_gamepadUpEdges[port];
    int bit = 1 << event->gbutton.button;
    int old;
    do {
        old = SDL_GetAtomicInt(edges);
    } while (!SDL_CompareAndSwapAtomicInt(edges, old, old | bit));
    return true;
}

// The player's mapping databases, if any: beside the game's files, then the saves folder's (which wins).
static void LoadGamepadMappings() {
    String userFile = GetUserGameDirectory() + s_gamepadMappingFile;
    const char* const files[] = {s_gamepadMappingFile, userFile.m_chars};
    for (const char* file : files) {
        if (!DoesPathExist(file)) {
            continue;
        }
        int added = SDL_AddGamepadMappingsFromFile(file);
        if (added < 0) {
            OutputGamepadRemarksF(1, "GamePad mappings: %s: %s", file, SDL_GetError());
        } else {
            OutputGamepadRemarksF(1, "GamePad mappings: %s: %d added", file, added);
        }
        LogHeadlessPad("mappings %s: %d", file, added);
    }
}

static void StartGamepadBackend() {
    if (s_bSdlStarted) {
        return;
    }
    // Whether the window has the focus is the game's to check (ReadGamepadState); SDL has no window of its own here.
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        OutputGamepadRemarksF(1, "SDL_Init: %s", SDL_GetError());
        return;
    }
    s_bSdlStarted = true;
    LoadGamepadMappings();
    SDL_AddEventWatch(WatchGamepadButtonEvents, NULL);
    if (g_bHeadlessTest) {
        HeadlessPadState state;
        GetHeadlessPad(&state);
        AttachHeadlessPad(state.family);
    }
    s_pendingInsertions |= OpenWaitingSdlGamepads();
}

// Closes the pads and their ports without a removal (no disconnect pause): their channels go to 0 at the next poll.
static void StopGamepadBackend() {
    for (int port = 0; port < GAMEPAD_PORT_COUNT; ++port) {
        GamepadPort& pad = s_gamepadPorts[port];
        if (pad.device != NULL) {
            CloseGamepadDevice();
            pad.device = NULL;
            OutputGamepadRemarksF(1, "Closing GamePad[%d]", port);
        }
        s_gamepadConnected[port] = false;
        if (s_sdlGamepads[port] != NULL) {
            CloseSdlGamepad(port);
        }
    }
    s_connectedGamepadPorts = 0;
    s_pendingInsertions = 0;
    s_bDisconnectPending = false;
    if (s_bSdlStarted) {
        s_headlessPadId = 0;
        SDL_RemoveEventWatch(WatchGamepadButtonEvents, NULL);
#ifdef PIRATES_LINUX
        // SDL also has the window here, which Direct3D (DXVK) still draws into: only the controllers stop.
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
#else
        SDL_Quit();
#endif
        s_bSdlStarted = false;
    }
}

void SetGamepadsEnabled(bool enabled) {
    g_bGamepadEnabled = enabled;
    if (enabled) {
        StartGamepadBackend();
    } else {
        StopGamepadBackend();
    }
}

void CloseGamepads() {
    StopGamepadBackend();
}

// SDL's pads coming in and going out since the last call, as port masks.
static void GetGamepadChanges(DWORD* insertions, DWORD* removals) {
    *insertions = s_pendingInsertions;
    *removals = 0;
    s_pendingInsertions = 0;
    if (!s_bSdlStarted) {
        return;
    }
    if (g_bHeadlessTest) {
        SyncHeadlessPad();
    }
    bool portFreed = false;
    SDL_Event event;
#ifdef PIRATES_LINUX
    // The window's events are in the same queue here (platform/SdlHost takes those): only pads coming and going.
    SDL_PumpEvents();
    while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, SDL_EVENT_GAMEPAD_ADDED, SDL_EVENT_GAMEPAD_REMOVED) > 0) {
#else
    while (SDL_PollEvent(&event)) {
#endif
        if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
            int port = OpenSdlGamepad(event.gdevice.which);
            if (port >= 0) {
                *insertions |= 1 << port;
            }
        } else if (event.type == SDL_EVENT_GAMEPAD_REMOVED) {
            int port = FindSdlGamepadPort(event.gdevice.which);
            if (port >= 0) {
                CloseSdlGamepad(port);
                *removals |= 1 << port;
                portFreed = true;
            }
        }
    }
    // A fifth pad waits for a port.
    if (portFreed) {
        *insertions |= OpenWaitingSdlGamepads();
    }
}
#else
// The PC has no notification of pads being plugged in or pulled out.
static void GetGamepadChanges(DWORD* insertions, DWORD* removals) {
    *insertions = 0;
    *removals = 0;
}
#endif

bool OpenGamepads() {
    for (int port = 0; port < GAMEPAD_PORT_COUNT; ++port) {
        GamepadPort& pad = s_gamepadPorts[port];
        memset(&pad, 0, sizeof(pad));
#ifndef PIRATES_MODERN
        if ((1 << port) & GAMEPAD_PORTS_PRESENT) {
            pad.device = OpenGamepadDevice();
            OutputGamepadRemarksF(1, "Opening GamePad[%d] (0x%X)", port, pad.device);
        }
#endif
    }
#ifdef PIRATES_MODERN
    // The pads that are in come as insertions at the first poll.
    if (g_bGamepadEnabled) {
        StartGamepadBackend();
    }
#endif
    return true;
}

#ifdef PIRATES_MODERN
static bool ReadGamepadState(int port, GamepadState* state);
#else
static bool ReadGamepadState(GamepadState* state);
#endif
static void ShowGamepadReconnectScreen(DWORD* connectedPorts);

void PollGamepads() {
    DWORD insertions;
    DWORD removals;
    GetGamepadChanges(&insertions, &removals);
    for (int port = 0; port < GAMEPAD_PORT_COUNT; ++port) {
        GamepadPort& pad = s_gamepadPorts[port];
        if (removals & (1 << port)) {
            CloseGamepadDevice();
            pad.device = NULL;
            OutputGamepadRemarksF(1, "Closing GamePad[%d]", port);
            s_connectedGamepadPorts &= ~removals;
#ifdef PIRATES_MODERN
            // The PC's players have no ports of their own (g_playerGamepadPorts stays 0: every pad is player 1's), so
            // the Xbox's reconnect screen below never shows; the pad in use going out pauses instead.
            if (s_bLastInputFromPad && s_lastInputPort == port) {
                s_bDisconnectPending = true;
            }
#endif
            for (int player = 0; player < GAMEPAD_PLAYER_COUNT; ++player) {
                if (g_playerGamepadPorts[player] == port + 1 && s_bGamepadReconnectScreenEnabled) {
                    g_bGamepadReconnectActive = true;
                    ShowGamepadReconnectScreen(&s_connectedGamepadPorts);
                }
            }
        }
        if (insertions & (1 << port)) {
            pad.device = OpenGamepadDevice();
            OutputGamepadRemarksF(1, "Opening GamePad[%d] (0x%X)", port, pad.device);
            s_connectedGamepadPorts |= insertions;
        }
        if (pad.device != NULL) {
#ifdef PIRATES_MODERN
            ReadGamepadState(port, &pad.state);
#else
            ReadGamepadState(&pad.state);
#endif
        }
        s_gamepadConnected[port] = pad.device != NULL;
    }
}

void UpdateGamepadChannels() {
    for (int port = 0; port < GAMEPAD_PORT_COUNT; ++port) {
        const GamepadPort& pad = s_gamepadPorts[port];
        int gamepadIndex = port + 1;
        if (pad.device == NULL) {
#ifdef PIRATES_MODERN
            // A pad pulled out lets go of what it held (the Xbox's channels kept their last values).
            for (int channel = 0; channel < GAMEPAD_CHANNEL_COUNT; ++channel) {
                SetGamepadChannelState(gamepadIndex, channel, 0.0f);
            }
            memset(s_gamepadAnalogThumbs[port], 0, sizeof(s_gamepadAnalogThumbs[port]));
            s_gamepadExtraHeld[port] = 0;
#endif
            continue;
        }
        const Gamepad& gamepad = pad.state.gamepad;
        for (int i = 0; i < GAMEPAD_DIGITAL_BUTTON_COUNT; ++i) {
            SetGamepadChannelState(gamepadIndex, GAMEPAD_CHANNEL_BUTTONS + i,
                                   (float)((unsigned short)(gamepad.buttons >> i) & 1));
        }
        for (int i = 0; i < GAMEPAD_ANALOG_BUTTON_COUNT; ++i) {
            SetGamepadChannelState(gamepadIndex, GAMEPAD_CHANNEL_ANALOG + i,
                                   gamepad.analogButtons[i] * (1.0f / 255.0f));
        }
#ifdef PIRATES_MODERN
        // The channels are the sticks' digital reads and keep the per-axis dead zone; the analog reads take the
        // shape's (platform/Gamepad.h).
        float digitalDeadZone =
            g_gamepadDeadZoneShape == GAMEPAD_DEAD_ZONE_RADIAL ? GAMEPAD_DIGITAL_DEAD_ZONE : s_gamepadThumbDeadZone;
        for (int i = 0; i < GAMEPAD_THUMB_AXIS_COUNT; ++i) {
            float value = gamepad.thumbs[i] * (1.0f / 32767.0f);
            if (fabs((double)value) > digitalDeadZone) {
                value = (value > 0.0f ? value - digitalDeadZone : value + digitalDeadZone) / (1.0f - digitalDeadZone);
            } else {
                value = 0.0f;
            }
            SetGamepadChannelState(gamepadIndex, GAMEPAD_CHANNEL_THUMBS + i, value);
        }
        bool analogWasOn[GAMEPAD_THUMB_AXIS_COUNT];
        for (int i = 0; i < GAMEPAD_THUMB_AXIS_COUNT; ++i) {
            analogWasOn[i] = s_gamepadAnalogThumbs[port][i] != 0.0f;
        }
        for (int stick = 0; stick < GAMEPAD_THUMB_AXIS_COUNT; stick += 2) {
            float* analog = &s_gamepadAnalogThumbs[port][stick];
            if (g_gamepadDeadZoneShape != GAMEPAD_DEAD_ZONE_RADIAL) {
                analog[0] = g_gamepads.pads[gamepadIndex].channels[GAMEPAD_CHANNEL_THUMBS + stick].value;
                analog[1] = g_gamepads.pads[gamepadIndex].channels[GAMEPAD_CHANNEL_THUMBS + stick + 1].value;
                continue;
            }
            float x = gamepad.thumbs[stick] * (1.0f / 32767.0f);
            float y = gamepad.thumbs[stick + 1] * (1.0f / 32767.0f);
            float length = (float)sqrt((double)(x * x + y * y));
            if (length <= s_gamepadThumbDeadZone) {
                analog[0] = 0.0f;
                analog[1] = 0.0f;
                continue;
            }
            // The corners of a square gate go past 1: the stick's direction is kept and its length ends at 1.
            float scaled = (length - s_gamepadThumbDeadZone) / (1.0f - s_gamepadThumbDeadZone);
            float scale = (scaled > 1.0f ? 1.0f : scaled) / length;
            analog[0] = x * scale;
            analog[1] = y * scale;
        }
        for (int i = 0; i < GAMEPAD_THUMB_AXIS_COUNT; ++i) {
            if (!analogWasOn[i] && s_gamepadAnalogThumbs[port][i] != 0.0f) {
                LogHeadlessPad("%d analog thumb %d on (%.2f)", port, i, s_gamepadAnalogThumbs[port][i]);
            }
        }
#else
        for (int i = 0; i < GAMEPAD_THUMB_AXIS_COUNT; ++i) {
            float value = gamepad.thumbs[i] * (1.0f / 32767.0f);
            if (fabs((double)value) > s_gamepadThumbDeadZone) {
                if (value > 0.0f) {
                    value -= s_gamepadThumbDeadZone;
                } else {
                    value += s_gamepadThumbDeadZone;
                }
                value = value / (1.0f - s_gamepadThumbDeadZone);
            } else {
                value = 0.0f;
            }
            SetGamepadChannelState(gamepadIndex, GAMEPAD_CHANNEL_THUMBS + i, value);
        }
#endif
#ifdef PIRATES_MODERN
        // A channel that went on just now makes this pad the device in use.
        const GamepadInput& channels = g_gamepads.pads[gamepadIndex];
        bool pressed = false;
        for (int channel = 0; channel < GAMEPAD_CHANNEL_COUNT; ++channel) {
            if (channels.channels[channel].value != 0.0f
                && (unsigned int)channels.channels[channel].pressTimeMs == g_gamepadTimeMs) {
                LogHeadlessPad("%d channel %d on (%.2f)", port, channel, channels.channels[channel].value);
                pressed = true;
            }
        }
        if (pressed) {
            if (!s_bLastInputFromPad || s_lastInputPort != port) {
                LogHeadlessPad("%d is the device in use", port);
            } else if (s_bMousePointerInUse) {
                LogHeadlessPad("%d has the selection again", port);
            }
            s_bLastInputFromPad = true;
            s_bMousePointerInUse = false;
            s_lastInputPort = port;
        }
#endif
    }
}

// The reconnect screen's layout, in interface units: the flag picture and the texts of player 1 (player 2's are
// at s_reconnectPlayer2X); with one player the texts are centred.
static const int s_reconnectCaptureSize = 1024;
static const int s_reconnectFlagWidth = 320;
static const int s_reconnectFlagHeight = 240;
static const int s_reconnectFlagTexels = 128;
static const unsigned int s_reconnectShade = 0x80ffffff;
static const float s_reconnectModelScale = 100.0f;
static const int s_reconnectCentreX = 320;
static const int s_reconnectPlayer1X = 160;
static const int s_reconnectPlayer2X = 480;
static const float s_reconnectFlagOffsetY = 120.0f;
static const int s_reconnectTextY = 200;
static const int s_reconnectStartTextY = 220;
static const int s_reconnectTextSize = 150;
static const unsigned int s_reconnectWarningColour = 0xffff4040;
static const unsigned int s_reconnectTextColour = 0xff000000;
static const DWORD s_reconnectFrameSleepMs = 10;

// The "Player N, please reconnect the controller" screen, over a still of the scene: waits until every player's pad
// is in and Start (or A) has been pressed on it. It is reached only when a pad is pulled out, which the PC build never
// reports (GetGamepadChanges), so it never runs.
static void ShowGamepadReconnectScreen(DWORD* connectedPorts) {
    RenderTexture* capture = new RenderTexture;
    bool player1Connected = (*connectedPorts & (1 << (g_playerGamepadPorts[0] - 1))) != 0;
    bool player2Connected =
        g_playerGamepadPorts[1] != 0 && (*connectedPorts & (1 << (g_playerGamepadPorts[1] - 1))) != 0;
#ifdef PIRATES_BUGFIX
    // The original starts the player whose pad is out as answered and the one whose pad is in as missing.
    bool player1Missing = !player1Connected;
    bool player1Done = false;
    bool player2Missing = !player2Connected;
    bool player2Done = g_playerGamepadPorts[1] == 0;
#else
    bool player1Missing = player1Connected;
    bool player1Done = !player1Connected;
    bool player2Missing = player2Connected;
    bool player2Done = !player2Connected;
#endif
    SceneModel* flag = new SceneModel("flag_pir.dds", 0, g_spInterfaceRoot, 0, 0, s_reconnectFlagWidth,
                                      s_reconnectFlagHeight, 0xffffffff, 0, 0, s_reconnectFlagTexels,
                                      s_reconnectFlagTexels);
#ifdef PIRATES_MODERN
    // Widescreen: the still is a capture of the whole screen, so it covers the whole screen; over the 4:3 interface
    // only it was the wide view squeezed into the box. Vanilla's is 640 x 480 HUD units, the whole screen at 4:3.
    int screenX;
    int screenY;
    int screenWidth;
    int screenHeight;
    GetHudScreenRect(&screenX, &screenY, &screenWidth, &screenHeight);
    SceneModel* still = new SceneModel(NULL, 0, g_spInterfaceRoot, 0, 0, screenWidth, screenHeight, s_reconnectShade,
                                       0, 0, 0, 0);
#else
    SceneModel* still = new SceneModel(NULL, 0, g_spInterfaceRoot, 0, 0, g_interfaceWidth, g_interfaceHeight,
                                       s_reconnectShade, 0, 0, 0, 0);
#endif
    g_spBackdropRoot->Update(0.0f, true);
    g_spBackdropRoot->UpdateEffects();
    g_spBackdropRoot->UpdateProperties();
    capture->Create(DrawScene, s_reconnectCaptureSize, s_reconnectCaptureSize);
    SetQuadTexture(still, NiTexturePtr(capture->GetTexture()));
    for (;;) {
        capture->Render(0.0f);
        if (player1Done && player2Done) {
            break;
        }
        // PollGamepads' device pass, keeping track of the players' pads.
        DWORD insertions;
        DWORD removals;
        GetGamepadChanges(&insertions, &removals);
        for (int port = 0; port < GAMEPAD_PORT_COUNT; ++port) {
            GamepadPort& pad = s_gamepadPorts[port];
            if (removals & (1 << port)) {
                CloseGamepadDevice();
                pad.device = NULL;
                OutputGamepadRemarksF(1, "Closing GamePad[%d]", port);
                *connectedPorts &= ~removals;
                if (g_playerGamepadPorts[0] == port + 1) {
                    player1Missing = true;
                    player1Done = false;
                }
                if (g_playerGamepadPorts[1] == port + 1) {
                    player2Missing = true;
                    player2Done = false;
                }
            }
            if (insertions & (1 << port)) {
                pad.device = OpenGamepadDevice();
                OutputGamepadRemarksF(1, "Opening GamePad[%d] (0x%X)", port, pad.device);
                *connectedPorts |= insertions;
                if (g_playerGamepadPorts[0] == port + 1) {
                    player1Missing = false;
                }
                if (g_playerGamepadPorts[1] == port + 1) {
                    player2Missing = false;
                }
            }
            if (pad.device != NULL) {
#ifdef PIRATES_MODERN
                ReadGamepadState(port, &pad.state);
#else
                ReadGamepadState(&pad.state);
#endif
            }
        }
        int player1X = g_playerGamepadPorts[1] != 0 ? s_reconnectPlayer1X : s_reconnectCentreX;
        if (still != NULL) {
#ifdef PIRATES_MODERN
            DrawHudModel(still, (int)(screenX + still->m_width * 0.5f), (int)(screenY + still->m_height * 0.5f),
                         s_reconnectModelScale, 0.0f);
#else
            DrawHudModel(still, (int)(still->m_width * 0.5f), (int)(still->m_height * 0.5f), s_reconnectModelScale,
                         0.0f);
#endif
        }
        if (!player1Done) {
            if (player1Missing) {
                if (flag != NULL) {
                    DrawHudModel(flag, (int)(flag->m_width * 0.5f + (player1X - s_reconnectPlayer1X)),
                                 (int)(flag->m_height * 0.5f + s_reconnectFlagOffsetY), s_reconnectModelScale, 0.0f);
                }
                g_textFormatter.SetText("Player 1,\nPlease reconnect the\ncontroller to port @NUM.",
                                        g_playerGamepadPorts[0]);
                DrawHudText(NULL, g_strBuffer, player1X, s_reconnectTextY, s_reconnectTextSize,
                            s_reconnectWarningColour, HUD_ALIGN_CENTRED, -1, 0);
            } else {
                g_textFormatter.SetText("Player 1,\nPress Start to continue");
                DrawHudText(NULL, g_strBuffer, player1X, s_reconnectStartTextY, s_reconnectTextSize,
                            s_reconnectTextColour, HUD_ALIGN_CENTRED, -1, 0);
                UpdateGamepadChannels();
                GetRawInput(NULL);
                const GamepadInput& pressed = g_gamepads.pads[g_activeGamepadPort];
                if (WasPressed(pressed.channels[GPAD_START]) || WasPressed(pressed.channels[GPAD_A])) {
                    player1Done = true;
                }
            }
        }
        if (g_playerGamepadPorts[1] != 0 && !player2Done) {
            if (player2Missing) {
                if (flag != NULL) {
                    DrawHudModel(flag, (int)(flag->m_width * 0.5f + s_reconnectCentreX),
                                 (int)(flag->m_height * 0.5f + s_reconnectFlagOffsetY), s_reconnectModelScale, 0.0f);
                }
#ifdef PIRATES_BUGFIX
                // The original shows player 1's port in player 2's message.
                g_textFormatter.SetText("Player 2,\nPlease reconnect the\ncontroller to port @NUM.",
                                        g_playerGamepadPorts[1]);
#else
                g_textFormatter.SetText("Player 2,\nPlease reconnect the\ncontroller to port @NUM.",
                                        g_playerGamepadPorts[0]);
#endif
                DrawHudText(NULL, g_strBuffer, s_reconnectPlayer2X, s_reconnectTextY, s_reconnectTextSize,
                            s_reconnectWarningColour, HUD_ALIGN_CENTRED, -1, 0);
            } else {
                g_textFormatter.SetText("Player 2,\nPress Start to continue");
                DrawHudText(NULL, g_strBuffer, s_reconnectPlayer2X, s_reconnectStartTextY, s_reconnectTextSize,
                            s_reconnectTextColour, HUD_ALIGN_CENTRED, -1, 0);
                UpdateGamepadChannels();
                GetRawInput(NULL);
                const GamepadInput& pressed = g_gamepads.pads[g_activeGamepadPort];
                if (WasPressed(pressed.channels[GPAD_START]) || WasPressed(pressed.channels[GPAD_A])) {
                    player2Done = true;
                }
            }
        }
        RenderFrame(false, 0.0f, NULL);
        Sleep(s_reconnectFrameSleepMs);
    }
    delete capture;
    still->Unload();
    delete still;
    flag->Unload();
    delete flag;
    g_bGamepadReconnectActive = false;
}

bool SetGamepadRumble(int port, float left, float right) {
    if (left > 1.0f) {
        left = 1.0f;
    }
    if (right > 1.0f) {
        right = 1.0f;
    }
    GamepadPort& pad = s_gamepadPorts[port];
    DWORD result = ERROR_INVALID_HANDLE;
    if (pad.device != NULL) {
        if (left >= 0.0f) {
            pad.feedback.rumble.leftMotorSpeed = (WORD)(left * 65535.0f);
        }
        if (right >= 0.0f) {
            pad.feedback.rumble.rightMotorSpeed = (WORD)(right * 65535.0f);
        }
        result = ERROR_IO_PENDING;
#ifdef PIRATES_MODERN
        // The left motor is the Xbox's heavy one, SDL's low frequency. Off with Vibration off and in the background.
        if (s_sdlGamepads[port] != NULL) {
            int strength = g_gamepadRumbleStrength < 0                             ? 0
                           : g_gamepadRumbleStrength > GAMEPAD_RUMBLE_STRENGTH_MAX ? GAMEPAD_RUMBLE_STRENGTH_MAX
                                                                                   : g_gamepadRumbleStrength;
            if (!g_bGamepadVibration || !g_app.m_bActive) {
                strength = 0;
            }
            SDL_RumbleGamepad(
                s_sdlGamepads[port],
                (Uint16)(pad.feedback.rumble.leftMotorSpeed * strength / GAMEPAD_RUMBLE_STRENGTH_MAX),
                (Uint16)(pad.feedback.rumble.rightMotorSpeed * strength / GAMEPAD_RUMBLE_STRENGTH_MAX),
                s_gamepadRumbleMs);
        }
#endif
    }
    return result == ERROR_IO_PENDING;
}

#ifdef PIRATES_MODERN
bool IsLastInputGamepad() {
    return s_bLastInputFromPad && !s_bMousePointerInUse;
}

bool IsLastButtonInputGamepad() {
    return s_bLastInputFromPad;
}

void NoteKeyboardMouseInput() {
    if (s_bLastInputFromPad) {
        LogHeadlessPad("the keyboard and mouse are the device in use");
    }
    s_bLastInputFromPad = false;
    s_bMousePointerInUse = false;
}

void NoteMouseMoveInput(int x, int y) {
    if (abs(x - s_lastMouseInputX) + abs(y - s_lastMouseInputY) < s_mouseInputDistance) {
        return;
    }
    s_lastMouseInputX = x;
    s_lastMouseInputY = y;
    if (s_bLastInputFromPad && !s_bMousePointerInUse) {
        LogHeadlessPad("the mouse has the pointer; the prompts stay the pad's");
        s_bMousePointerInUse = true;
    }
}

float GetGamepadAnalogThumb(int pad, int channel) {
    int axis = channel - GAMEPAD_CHANNEL_THUMBS;
    if (axis < 0 || axis >= GAMEPAD_THUMB_AXIS_COUNT || pad < 0 || pad > GAMEPAD_PORT_COUNT) {
        return 0.0f;
    }
    // An input log played back sets the channels only.
    if (g_inputLoggingMode == ILM_LoadInput) {
        return g_gamepads.pads[pad].channels[channel].value;
    }
    if (pad != 0) {
        return s_gamepadAnalogThumbs[pad - 1][axis];
    }
    float sum = 0.0f;
    for (int port = 0; port < GAMEPAD_PORT_COUNT; ++port) {
        sum += s_gamepadAnalogThumbs[port][axis];
    }
    return sum > 1.0f ? 1.0f : sum < -1.0f ? -1.0f : sum;
}

bool WasGamepadExtraPressed(int button) {
    return button >= 0 && button < GAMEPAD_EXTRA_BUTTON_COUNT && s_gamepadExtraPressTimeMs[button] > g_gamepadPrevTimeMs;
}

// The pad in the port is of the Nintendo family and the face buttons are read by their labels.
static bool IsSdlGamepadReadByLabel(SDL_Gamepad* gamepad) {
    if (g_gamepadNintendoLayout == 0) {
        return false;
    }
    switch (SDL_GetGamepadType(gamepad)) {
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return true;
    default:
        return false;
    }
}

static int GetGlyphGamepadPort() {
    int port = s_lastInputPort;
    if (port < 0 || s_sdlGamepads[port] == NULL) {
        port = -1;
        for (int i = 0; i < GAMEPAD_PORT_COUNT && port < 0; ++i) {
            if (s_sdlGamepads[i] != NULL) {
                port = i;
            }
        }
    }
    return port;
}

bool IsGamepadReadByLabel() {
    int port = GetGlyphGamepadPort();
    return port >= 0 && IsSdlGamepadReadByLabel(s_sdlGamepads[port]);
}

// The pad's family, for its glyphs (docs/features/gamepad.md D54). A Steam pad is told three ways, the first that
// holds: SDL says so (the Deck's controls or a Steam Controller read directly, or through Steam Input when Steam's
// SteamVirtualGamepadInfo file gives the real pad's type); the USB ids are the Deck's own controls (the same file
// gives them, whatever it calls the type); or the game runs on a Deck (Steam sets SteamDeck=1 for what it starts
// there) and the pad is Steam Input's virtual one or the Xbox 360 pad that one passes for, which on a Deck is its own
// controls far more often than a real 360 pad. Any other type Steam's file names (a DualSense in a docked Deck) keeps
// its own family.
static int GetSdlGamepadFamily(SDL_Gamepad* gamepad) {
    const Uint16 valveVendor = 0x28de;
    const Uint16 steamDeckProduct = 0x1205;
    const Uint16 steamVirtualGamepadProduct = 0x11ff;
    SDL_GamepadType type = SDL_GetGamepadType(gamepad);
    Uint16 vendor = SDL_GetGamepadVendor(gamepad);
    Uint16 product = SDL_GetGamepadProduct(gamepad);
    if (type == SDL_GAMEPAD_TYPE_STEAM || (vendor == valveVendor && product == steamDeckProduct)) {
        return PAD_FAMILY_Steam;
    }
    const char* steamDeck = getenv("SteamDeck");
    if (steamDeck != NULL && strcmp(steamDeck, "1") == 0
        && ((vendor == valveVendor && product == steamVirtualGamepadProduct) || type == SDL_GAMEPAD_TYPE_XBOX360)) {
        return PAD_FAMILY_Steam;
    }
    switch (type) {
    case SDL_GAMEPAD_TYPE_XBOX360:
    case SDL_GAMEPAD_TYPE_XBOXONE:
        return PAD_FAMILY_Xbox;
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5:
        return PAD_FAMILY_PlayStation;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
    case SDL_GAMEPAD_TYPE_GAMECUBE:
        return PAD_FAMILY_Nintendo;
    default:
        return PAD_FAMILY_Generic;
    }
}

int GetActiveGamepadFamily() {
    int port = GetGlyphGamepadPort();
    if (port < 0) {
        return PAD_FAMILY_Xbox;
    }
    int family = GetSdlGamepadFamily(s_sdlGamepads[port]);
    // Said once for each pad that comes to be the one whose glyphs show, so the family can be checked on the device:
    // in the GamePad remarks, else in the debugger output (which PIRATES64_DEBUG=1 shows on Linux).
    static SDL_JoystickID s_familyRemarkedPad[GAMEPAD_PORT_COUNT];
    SDL_JoystickID id = SDL_GetGamepadID(s_sdlGamepads[port]);
    if (s_familyRemarkedPad[port] != id) {
        s_familyRemarkedPad[port] = id;
        static const char* const s_familyNames[] = {"Xbox", "PlayStation", "Nintendo", "generic", "Steam"};
        const char* steamDeck = getenv("SteamDeck");
        SDL_Gamepad* gamepad = s_sdlGamepads[port];
        char text[256];
        _snprintf(text, sizeof(text) - 1,
                  "GamePad[%d] glyphs: %s (%s, SDL type %s, real type %s, usb %04x:%04x, SteamDeck=%s)", port, s_familyNames[family], SDL_GetGamepadName(gamepad),
                  SDL_GetGamepadStringForType(SDL_GetGamepadType(gamepad)),
                  SDL_GetGamepadStringForType(SDL_GetRealGamepadType(gamepad)),
                  (unsigned int)SDL_GetGamepadVendor(gamepad), (unsigned int)SDL_GetGamepadProduct(gamepad),
                  steamDeck != NULL ? steamDeck : "(unset)");
        text[sizeof(text) - 1] = '\0';
        if (!OutputGamepadRemarksF(1, "%s", text)) {
            OutputDebugStringA(text);
            OutputDebugStringA("\n");
        }
        LogHeadlessPad("%d glyphs: %s", port, s_familyNames[family]);
    }
    return family;
}

void RunGamepadDisconnectPause() {
    if (!s_bDisconnectPending || s_bDisconnectPauseUp || g_bQuitting || g_spInterfaceRoot == NULL
        || g_pPauseMenu == NULL || g_bMovieHasMoreFrames) {
        return;
    }
    s_bDisconnectPending = false;
    s_bDisconnectPauseUp = true;
    // The box takes the text buffer and the click regions from whatever read the input; they are put back.
    static char s_savedText[sizeof(g_strBuffer)];
    static short s_savedRegions[5][CLICK_REGION_MAX];
    memcpy(s_savedText, g_strBuffer, sizeof(g_strBuffer));
    memcpy(s_savedRegions[0], g_clickRegionX0, sizeof(g_clickRegionX0));
    memcpy(s_savedRegions[1], g_clickRegionY0, sizeof(g_clickRegionY0));
    memcpy(s_savedRegions[2], g_clickRegionX1, sizeof(g_clickRegionX1));
    memcpy(s_savedRegions[3], g_clickRegionY1, sizeof(g_clickRegionY1));
    memcpy(s_savedRegions[4], g_clickRegionIds, sizeof(g_clickRegionIds));
    short regionCount = g_clickRegionCount;
    int textSize = g_hudTextSize;
    bool pauseMenuOpen = g_pPauseMenu->m_open;
    if (pauseMenuOpen) {
        SetPauseMenuWidgetsHidden(g_pPauseMenu, true);
    }
    g_textFormatter.SetText("The controller has been disconnected.\n\nReconnect it and press <A> to carry on with the "
                            "controller, or press Enter to carry on with the keyboard and mouse.\n");
    WordWrap(48, 0);
    g_hudTextSize = 100;
    g_clickRegionCount = 0;
    LogHeadlessPad("disconnect pause");
    ShowMessageBox(g_hudWidth / 4 + 16, g_hudHeight / 4 + 1, "snap", 0, MESSAGE_BOX_NO_TIMEOUT, NULL, NULL, -1, false,
                   false);
    LogHeadlessPad("disconnect pause closed");
    if (pauseMenuOpen) {
        SetPauseMenuWidgetsHidden(g_pPauseMenu, false);
    }
    memcpy(g_strBuffer, s_savedText, sizeof(g_strBuffer));
    memcpy(g_clickRegionX0, s_savedRegions[0], sizeof(g_clickRegionX0));
    memcpy(g_clickRegionY0, s_savedRegions[1], sizeof(g_clickRegionY0));
    memcpy(g_clickRegionX1, s_savedRegions[2], sizeof(g_clickRegionX1));
    memcpy(g_clickRegionY1, s_savedRegions[3], sizeof(g_clickRegionY1));
    memcpy(g_clickRegionIds, s_savedRegions[4], sizeof(g_clickRegionIds));
    g_clickRegionCount = regionCount;
    g_hudTextSize = textSize;
    s_bDisconnectPauseUp = false;
}

// SDL's stick axis (y down) as an Xbox thumb (y up), past the outer dead zone at full.
static SHORT SdlAxisToThumb(int value) {
    int thumb = (int)(value / s_gamepadThumbOuterZone);
    return (SHORT)(thumb > 32767 ? 32767 : thumb < -32767 ? -32767 : thumb);
}

// SDL's trigger (0..32767) as an Xbox analog button (0..255), 0 up to the threshold and the rest spread over the
// whole range; once held, it reads at least 1 until it falls to the release threshold.
static BYTE SdlTriggerToAnalog(int value, bool& held) {
    int analog = value * 255 / 32767;
    held = analog > (held ? s_gamepadTriggerReleaseThreshold : s_gamepadTriggerThreshold);
    if (!held) {
        return 0;
    }
    int scaled = (analog - s_gamepadTriggerThreshold) * 255 / (255 - s_gamepadTriggerThreshold);
    return (BYTE)(scaled < 1 ? 1 : scaled);
}

// The pad's buttons for this read, as SDL_GamepadButton bits: as the pad has them now, with the presses and releases
// that came and went since the last read (s_gamepadDownEdges) given their turn, so that a tap shorter than a frame is
// down for exactly one read, and a button let go and pressed again within a frame is up for one.
static unsigned int ReadGamepadButtons(int port, SDL_Gamepad* sdlGamepad) {
    unsigned int actual = 0;
    for (int button = 0; button < SDL_GAMEPAD_BUTTON_COUNT; ++button) {
        if (SDL_GetGamepadButton(sdlGamepad, (SDL_GamepadButton)button)) {
            actual |= 1u << button;
        }
    }
    unsigned int down = (unsigned int)SDL_SetAtomicInt(&s_gamepadDownEdges[port], 0);
    unsigned int up = (unsigned int)SDL_SetAtomicInt(&s_gamepadUpEdges[port], 0);
    unsigned int reported = s_gamepadButtonsReported[port];
    unsigned int wasActual = s_gamepadButtonsActual[port];
    unsigned int owed = s_gamepadButtonsOwed[port];
    // Up at the last read: down now, or down and up again since, or owed a press.
    unsigned int held = ~reported & (actual | down | owed);
    // Held at the last read and still: but let go and pressed again since, it is up for this read (the next one finds
    // it down, a new press).
    held |= reported & actual & ~(wasActual & up & down) & ~(~wasActual & down);
    // Given out as down at the last read though it was up again by then (a tap), and pressed once more since: up for
    // this read, the second press at the next (owed, if it too has ended).
    s_gamepadButtonsOwed[port] = reported & ~wasActual & down & ~actual;
    if (held & ~actual) {
        LogHeadlessPad("%d short press %x", port, held & ~actual);
    }
    s_gamepadButtonsReported[port] = held;
    s_gamepadButtonsActual[port] = actual;
    return held;
}

// The pad in the port as the Xbox's record; at rest while the window is in the background.
static bool ReadGamepadState(int port, GamepadState* state) {
    SDL_Gamepad* sdlGamepad = s_sdlGamepads[port];
    if (sdlGamepad == NULL) {
        return false;
    }
    memset(state, 0, sizeof(*state));
    unsigned int held = ReadGamepadButtons(port, sdlGamepad);
    if (!g_app.m_bActive) {
        s_gamepadTriggerHeld[port][0] = false;
        s_gamepadTriggerHeld[port][1] = false;
        s_gamepadButtonsReported[port] = 0;
        s_gamepadButtonsOwed[port] = 0;
        s_gamepadExtraHeld[port] = 0;
        return true;
    }
    Gamepad& gamepad = state->gamepad;
    gamepad.thumbs[GPT_LeftX] = SdlAxisToThumb(SDL_GetGamepadAxis(sdlGamepad, SDL_GAMEPAD_AXIS_LEFTX));
    gamepad.thumbs[GPT_LeftY] = SdlAxisToThumb(-SDL_GetGamepadAxis(sdlGamepad, SDL_GAMEPAD_AXIS_LEFTY));
    gamepad.thumbs[GPT_RightX] = SdlAxisToThumb(SDL_GetGamepadAxis(sdlGamepad, SDL_GAMEPAD_AXIS_RIGHTX));
    gamepad.thumbs[GPT_RightY] = SdlAxisToThumb(-SDL_GetGamepadAxis(sdlGamepad, SDL_GAMEPAD_AXIS_RIGHTY));
    gamepad.analogButtons[GPA_LeftTrigger] = SdlTriggerToAnalog(
        SDL_GetGamepadAxis(sdlGamepad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER), s_gamepadTriggerHeld[port][0]);
    gamepad.analogButtons[GPA_RightTrigger] = SdlTriggerToAnalog(
        SDL_GetGamepadAxis(sdlGamepad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER), s_gamepadTriggerHeld[port][1]);
    static const struct {
        SDL_GamepadButton button;
        int analog;
        int analogByLabel;  // on a Nintendo pad read by label (g_gamepadNintendoLayout): its A is the right button
    } s_analogButtons[] = {
        {SDL_GAMEPAD_BUTTON_SOUTH, GPA_A, GPA_B},
        {SDL_GAMEPAD_BUTTON_EAST, GPA_B, GPA_A},
        {SDL_GAMEPAD_BUTTON_WEST, GPA_X, GPA_Y},
        {SDL_GAMEPAD_BUTTON_NORTH, GPA_Y, GPA_X},
        {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, GPA_Black, GPA_Black},
        {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, GPA_White, GPA_White},
    };
    bool byLabel = IsSdlGamepadReadByLabel(sdlGamepad);
    for (const auto& entry : s_analogButtons) {
        if (held >> entry.button & 1) {
            gamepad.analogButtons[byLabel ? entry.analogByLabel : entry.analog] = 0xff;
        }
    }
    static const struct {
        SDL_GamepadButton button;
        WORD bit;
    } s_digitalButtons[] = {
        {SDL_GAMEPAD_BUTTON_DPAD_UP, GPB_DPadUp},
        {SDL_GAMEPAD_BUTTON_DPAD_DOWN, GPB_DPadDown},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, GPB_DPadLeft},
        {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, GPB_DPadRight},
        {SDL_GAMEPAD_BUTTON_START, GPB_Start},
        {SDL_GAMEPAD_BUTTON_BACK, GPB_Back},
        {SDL_GAMEPAD_BUTTON_LEFT_STICK, GPB_LeftThumb},
        {SDL_GAMEPAD_BUTTON_RIGHT_STICK, GPB_RightThumb},
    };
    for (const auto& entry : s_digitalButtons) {
        if (held >> entry.button & 1) {
            gamepad.buttons |= entry.bit;
        }
    }
    static const SDL_GamepadButton s_extraButtons[GAMEPAD_EXTRA_BUTTON_COUNT] = {
        SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2,
        SDL_GAMEPAD_BUTTON_LEFT_PADDLE2,  SDL_GAMEPAD_BUTTON_MISC1,        SDL_GAMEPAD_BUTTON_TOUCHPAD,
    };
    unsigned char extras = 0;
    for (int i = 0; i < GAMEPAD_EXTRA_BUTTON_COUNT; ++i) {
        if (held >> s_extraButtons[i] & 1) {
            extras |= 1 << i;
            if (!(s_gamepadExtraHeld[port] >> i & 1)) {
                s_gamepadExtraPressTimeMs[i] = g_gamepadTimeMs;
                LogHeadlessPad("%d extra %d on", port, i);
            }
        }
    }
    s_gamepadExtraHeld[port] = extras;
    return true;
}
#else
static SHORT JoystickAxisToThumb(DWORD position) {
    return position == 0xffff ? 0x7fff : (SHORT)(position - 0x7fff);
}

static bool ReadGamepadState(GamepadState* state) {
    JOYINFOEX info;
    memset(&info, 0, sizeof(info));
    info.dwSize = sizeof(info);
    info.dwFlags = JOY_RETURNALL | JOY_USEDEADZONE;
    if (s_gamepadJoystickStatus != JOYERR_NOERROR || joyGetPosEx(JOYSTICKID1, &info) != JOYERR_NOERROR) {
        return false;
    }
    memset(state, 0, sizeof(*state));
    Gamepad& gamepad = state->gamepad;
    gamepad.thumbs[GPT_LeftX] = JoystickAxisToThumb(info.dwXpos);
    gamepad.thumbs[GPT_LeftY] = -JoystickAxisToThumb(info.dwYpos);
    gamepad.thumbs[GPT_RightX] = JoystickAxisToThumb(info.dwVpos);
    gamepad.thumbs[GPT_RightY] = -JoystickAxisToThumb(info.dwUpos);
    gamepad.analogButtons[GPA_LeftTrigger] = (BYTE)(info.dwZpos >> 8);
    gamepad.analogButtons[GPA_RightTrigger] = (BYTE)(info.dwRpos >> 8);
    if (info.dwButtons & JOY_BUTTON1) {
        gamepad.analogButtons[GPA_A] = 0xff;
    }
    if (info.dwButtons & JOY_BUTTON2) {
        gamepad.analogButtons[GPA_B] = 0xff;
    }
    if (info.dwButtons & JOY_BUTTON3) {
        gamepad.analogButtons[GPA_X] = 0xff;
    }
    if (info.dwButtons & JOY_BUTTON4) {
        gamepad.analogButtons[GPA_Y] = 0xff;
    }
    if (info.dwButtons & JOY_BUTTON5) {
        gamepad.analogButtons[GPA_Black] = 0xff;
    }
    if (info.dwButtons & JOY_BUTTON6) {
        gamepad.analogButtons[GPA_White] = 0xff;
    }
    if (info.dwButtons & JOY_BUTTON7) {
        gamepad.buttons |= GPB_Start;
    }
    if (info.dwButtons & JOY_BUTTON8) {
        gamepad.buttons |= GPB_Back;
    }
    if (info.dwButtons & JOY_BUTTON9) {
        gamepad.buttons |= GPB_LeftThumb;
    }
    if (info.dwButtons & JOY_BUTTON10) {
        gamepad.buttons |= GPB_RightThumb;
    }
    if (info.dwPOV == JOY_POVFORWARD) {
        gamepad.buttons |= GPB_DPadUp;
    } else if (info.dwPOV == JOY_POVFORWARD + 4500) {
        gamepad.buttons |= GPB_DPadUp | GPB_DPadRight;
    } else if (info.dwPOV == JOY_POVRIGHT) {
        gamepad.buttons |= GPB_DPadRight;
    } else if (info.dwPOV == JOY_POVRIGHT + 4500) {
        gamepad.buttons |= GPB_DPadDown | GPB_DPadRight;
    } else if (info.dwPOV == JOY_POVBACKWARD) {
        gamepad.buttons |= GPB_DPadDown;
    } else if (info.dwPOV == JOY_POVBACKWARD + 4500) {
        gamepad.buttons |= GPB_DPadDown | GPB_DPadLeft;
    } else if (info.dwPOV == JOY_POVLEFT) {
        gamepad.buttons |= GPB_DPadLeft;
    } else if (info.dwPOV == JOY_POVLEFT + 4500) {
        gamepad.buttons |= GPB_DPadUp | GPB_DPadLeft;
    }
    return true;
}
#endif

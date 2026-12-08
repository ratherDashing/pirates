#ifndef PLATFORM_GAMEPAD_H
#define PLATFORM_GAMEPAD_H

#include "game/GameTypes.h"

// The Xbox controller interface, emulated over the WinMM joystick: the joystick stands in for the pad in port 0.

bool OpenGamepads();
void PollGamepads();
void UpdateGamepadChannels();
bool SetGamepadRumble(int port, float left, float right);

#ifdef PIRATES_MODERN
// The modern build reads the pads through SDL3's gamepad API (SDL3.dll beside the exe; docs/features/gamepad.md) in
// place of the WinMM joystick: up to the Xbox's four ports, filled in the order the pads come in, with hot-plugging.
// The Xbox's buttons are the pad's by position: A, B, X and Y the bottom, right, left and top face buttons, Black the
// right shoulder button and White the left one, Back and Start the pad's two middle buttons.

// Config.ini's [Modern] Gamepad (0: no pad is read, the original's) and Vibration.
extern bool g_bGamepadEnabled;
extern bool g_bGamepadVibration;
// Config.ini's [Modern] GamepadDeadZone: the thumbs' inner dead zone, a fraction of their travel (the original's
// 0.375), from 0 up to GAMEPAD_DEAD_ZONE_MAX.
const float GAMEPAD_DEAD_ZONE_MAX = 0.9f;
float GetGamepadDeadZone();
void SetGamepadDeadZone(float deadZone);
// Config.ini's [Modern] GamepadDeadZoneShape: the shape of the dead zone the analog reads of the sticks take (steering
// at sea and in a ship battle, walking on land and sneaking, the map's scroll; GetGamepadAnalogThumb). 0: the
// original's, each axis by itself (a cross: a stick pushed up a little short of the dead zone cannot steer at all);
// 1 (default): radial, the stick's distance from its centre, rescaled so that the edge of the dead zone reads 0.
// GamepadDeadZone's default follows the shape (GetGamepadDeadZoneDefault: 0.375 axial, 0.2 radial); Gamepad.cpp
// starts at the radial default. Loading: set the shape first; with no GamepadDeadZone key, or with no
// GamepadDeadZoneShape key and a GamepadDeadZone of 0.375 (written by a version before the shape existed, which
// always wrote the key), SetGamepadDeadZone(GetGamepadDeadZoneDefault(g_gamepadDeadZoneShape)).
enum eGamepadDeadZoneShape {
    GAMEPAD_DEAD_ZONE_AXIAL = 0,
    GAMEPAD_DEAD_ZONE_RADIAL = 1,
    GAMEPAD_DEAD_ZONE_SHAPE_COUNT = 2,
};
extern int g_gamepadDeadZoneShape;
const float GAMEPAD_DEAD_ZONE_AXIAL_DEFAULT = 0.375f;
const float GAMEPAD_DEAD_ZONE_RADIAL_DEFAULT = 0.2f;
inline float GetGamepadDeadZoneDefault(int shape) {
    return shape == GAMEPAD_DEAD_ZONE_RADIAL ? GAMEPAD_DEAD_ZONE_RADIAL_DEFAULT : GAMEPAD_DEAD_ZONE_AXIAL_DEFAULT;
}
// The digital reads of the sticks (the pad maps' channels GPAD_LEFT_X .. GPAD_RIGHT_Y: the menus' arrows, the duel's
// up and down, the land battle's octants, "a stick moved" making the pad the device in use) keep the original's
// per-axis dead zone whatever the shape: with the radial shape it is this fixed fraction of the travel (not in
// Config.ini), with the axial shape GamepadDeadZone as before. So a small analog dead zone does not make them twitchy.
const float GAMEPAD_DIGITAL_DEAD_ZONE = 0.375f;
// A stick axis for an analog read: channel is GPAD_LEFT_X .. GPAD_RIGHT_Y, pad 0 every port together (as
// g_gamepads.pads[0]) or a port 1..4; -1..1 with the dead zone of the shape taken out.
float GetGamepadAnalogThumb(int pad, int channel);
// Config.ini's [Modern] VibrationStrength: the rumble's strength in percent, 0..100, default 100 (0 is silent, as
// Vibration = 0, which stays the on/off switch).
const int GAMEPAD_RUMBLE_STRENGTH_MAX = 100;
extern int g_gamepadRumbleStrength;
// Config.ini's [Modern] GamepadNintendoLayout: 0 (default) the face buttons by position on every pad (the bottom
// button confirms, D8); 1 by label on a pad of the Nintendo family (the button labelled A confirms, B goes back, X
// and Y likewise swapped). Takes effect at the next read; other pads are not changed by it.
extern int g_gamepadNintendoLayout;
// The pad whose glyphs are shown (GetActiveGamepadFamily's) is a Nintendo one read by label: the glyph of the game's
// A is then the pad's A (the right face button), not the bottom button's B, and so on for B, X and Y.
bool IsGamepadReadByLabel();
// The pad's extra buttons, outside the Xbox's twenty channels: the back paddles (SDL's RIGHT_PADDLE1, LEFT_PADDLE1,
// RIGHT_PADDLE2, LEFT_PADDLE2: an Elite pad's P1, P3, P2, P4, the Steam Deck's R4, L4, R5, L5), MISC1 (Share,
// Capture, the microphone button) and the touchpad's click. Where a pad has them.
enum eGamepadExtraButton {
    GPX_RIGHT_PADDLE1 = 0,
    GPX_LEFT_PADDLE1 = 1,
    GPX_RIGHT_PADDLE2 = 2,
    GPX_LEFT_PADDLE2 = 3,
    GPX_MISC1 = 4,
    GPX_TOUCHPAD = 5,
    GAMEPAD_EXTRA_BUTTON_COUNT = 6,
};
// The extra button went down on any pad since the previous read (as input/Input.h's WasPressed for a channel).
bool WasGamepadExtraPressed(int button);
// Config.ini's [Modern] DuelChordTime: in a duel, how long a pad button waits for a direction, and how long a direction
// let go still counts with a button (input/Input.cpp's GetDuelGamepadKey), in ms up to DUEL_CHORD_MS_MAX; 0 is the
// original's (the direction held at the button's press only).
const int DUEL_CHORD_MS_DEFAULT = 70;
const int DUEL_CHORD_MS_MAX = 250;
extern int g_duelChordMs;
// Starts or stops reading the pads at once (the options page's row); the pads that are in come as insertions at the
// next poll, and stopping lets go of whatever they held.
void SetGamepadsEnabled(bool enabled);
// At shutdown.
void CloseGamepads();

// Which device the player used last, for the button prompts: a pad (a button pressed or a stick moved past its dead
// zone) or the keyboard and mouse (a key, a click, the wheel or the mouse moved). The keyboard's side is reported by
// input/Input.cpp's window message filter.
bool IsLastInputGamepad();
void NoteKeyboardMouseInput();
// A mouse move counts once it is a few pixels from where the last one that counted was (client pixels). It gives the
// mouse the pointer and the selection back (IsLastInputGamepad is false from then on) but not the prompts:
void NoteMouseMoveInput(int x, int y);
// Whether the prompts (the legend bar, the keypad's buttons, the texts' button names) are the pad's: a pad was used
// last, counting keys, clicks and the wheel but not mouse moves. A trackpad or a gyro mapped to the mouse sends moves
// while the pad is being played (Steam Input), which must not flip the prompts to the keyboard's and back; the
// pointer shows and the mouse's hover works meanwhile, and the next pad press hides the pointer again.
bool IsLastButtonInputGamepad();
inline bool ShowPadPrompts() {
    return g_bGamepadEnabled && IsLastButtonInputGamepad();
}
// The family of the pad used last (else the first pad in), for its button glyphs: PAD_FAMILY_Xbox with no pad.
enum eGamepadFamily {
    PAD_FAMILY_Xbox = 0,
    PAD_FAMILY_PlayStation = 1,
    PAD_FAMILY_Nintendo = 2,
    PAD_FAMILY_Generic = 3,
    // The Steam Deck's own controls and Valve's Steam Controllers: labelled A, B, X and Y as an Xbox pad is, with
    // L1/R1/L2/R2 and View/Menu (docs/features/gamepad.md D54 for how one is told).
    PAD_FAMILY_Steam = 4,
};
int GetActiveGamepadFamily();

// A pad pulled out while it was the device in use stops the game with a message box over a still of the screen,
// closed by the pad once it is back (or another) or by the keyboard and mouse. Shown by the next input read that has
// a frame to draw it on (GetRawInput): not during a movie or before the interface exists.
void RunGamepadDisconnectPause();
#endif

#endif

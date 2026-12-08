#ifndef INPUT_INPUT_H
#define INPUT_INPUT_H

#include <stdio.h>
#include <NiPoint3.h>
#include <NiTStringMap.h>

#include "game/GameGlobals.h"
#include "game/GameTypes.h"
#include "render/Widescreen.h"

class AdvancedLighting;
class NiCamera;
class NiStream;

// The input layer: the window's keyboard and mouse messages, the gamepad read through a key map per input type
// ("Shell", "Menu", "Map", "Duel", "Sail", "Sneak", "Dance", "Fight", "Battle"), the user's key bindings
// (KeyMap.ini), the click regions of the current screen, and the debug keys and debug text that ride on the input
// read.

// What GetRawInput returns, besides 0 for nothing: a typed character as it is, a gamepad channel 0x80 + the channel,
// a key 0x100 + its virtual key, a click on a click region 0x200 + the region's id.
const int INPUT_KEY_GAMEPAD = 0x80;
const int INPUT_KEY_VIRTUAL = 0x100;
const int INPUT_KEY_REGION = 0x200;
// GetInputAxis also reads two axes: the left stick's, or the arrow keys, or the on-screen keypad.
const int INPUT_AXIS_X = INPUT_KEY_VIRTUAL + 0x86;  // right is 1
const int INPUT_AXIS_Y = INPUT_KEY_VIRTUAL + 0x87;  // up is 1

// A gamepad's channels (g_gamepads): eight buttons, eight analog buttons, then the two sticks.
enum eGamepadChannel {
    GPAD_DPAD_UP = 0,
    GPAD_DPAD_DOWN = 1,
    GPAD_DPAD_LEFT = 2,
    GPAD_DPAD_RIGHT = 3,
    GPAD_START = 4,
    GPAD_BACK = 5,
    GPAD_LEFT_THUMB = 6,
    GPAD_RIGHT_THUMB = 7,
    GPAD_A = 8,
    GPAD_B = 9,
    GPAD_X = 10,
    GPAD_Y = 11,
    GPAD_BLACK = 12,
    GPAD_WHITE = 13,
    GPAD_LEFT_TRIGGER = 14,
    GPAD_RIGHT_TRIGGER = 15,
    GPAD_LEFT_X = 16,
    GPAD_LEFT_Y = 17,
    GPAD_RIGHT_X = 18,
    GPAD_RIGHT_Y = 19,
};

bool OutputMenuRemarksF(int level, const char* format, ...);

// The window procedure's input messages (keyboard and mouse); false for a message it does not take.
bool FilterInputMessage(UINT msg, WPARAM wParam, LPARAM lParam);

// GetElapsedTimeMs (milliseconds since the first call) is inline in game/GameGlobals.h.
// The next input (GetRawInput's codes), waiting at most timeoutMs for it; then throws away what else is waiting.
int WaitForKey(unsigned int timeoutMs);

// The click regions of the current screen: a region is [x0, x1) x [y0, y1) in the interface's 640 x 480 units, the
// units of g_cursorX / g_cursorY.
const int CLICK_REGION_MAX = 200;
extern short g_clickRegionY1[CLICK_REGION_MAX];
extern short g_clickRegionX1[CLICK_REGION_MAX];
extern short g_clickRegionY0[CLICK_REGION_MAX];
extern short g_clickRegionX0[CLICK_REGION_MAX];
extern short g_clickRegionIds[CLICK_REGION_MAX];
__forceinline void AddClickRegion(int id, int x0, int y0, int x1, int y1) {
    int i = g_clickRegionCount++;
    g_clickRegionIds[i] = (short)id;
#ifdef PIRATES_MODERN
    // HUD anchoring: the region moves with the group drawn in the same HudAnchorScope, so a click lands where the
    // group is drawn. Vanilla has no anchoring.
    g_clickRegionX0[i] = (short)(x0 + g_hudDrawShiftX);
    g_clickRegionY0[i] = (short)(y0 + g_hudDrawShiftY);
    g_clickRegionX1[i] = (short)(x1 + g_hudDrawShiftX);
    g_clickRegionY1[i] = (short)(y1 + g_hudDrawShiftY);
#else
    g_clickRegionX0[i] = (short)x0;
    g_clickRegionY0[i] = (short)y0;
    g_clickRegionX1[i] = (short)x1;
    g_clickRegionY1[i] = (short)y1;
#endif
}

void AddClickRegionSized(int id, int x, int y, int width, int height);
bool HasClickRegion(int id);
void RemoveClickRegion(int id);
// The id of the click region that holds (x, y), -1 for none.
int HitTestClickRegions(int x, int y);

// The mouse, in the interface's 640 x 480 units. The cursor follows every move; a click is latched by GetRawInput:
// where the last button went down, which button (an eMouseButton; 0 for no click in this read), the buttons held,
// and Shift / Ctrl at the time (0x80 when down).
enum eMouseButton {
    MOUSE_BUTTON_LEFT = 1,
    MOUSE_BUTTON_RIGHT = 2,
    MOUSE_BUTTON_MIDDLE = 4,
};
extern int g_cursorX;
extern int g_cursorY;
extern int g_clickX;
extern int g_clickY;
extern int g_clickButton;  // the click's button
extern int g_mouseButtons;
extern int g_clickShift;
extern int g_clickCtrl;
// The free camera the input read moves (the arrow keys and the mouse buttons): three angles, the full circle 2^32
// (render/SceneLighting turns them about y, z and x), and the position.
extern int g_freeCameraAngles[3];
extern NiPoint3 g_freeCameraPosition;
// Set: render/SceneLighting's PlaceCamera takes the free camera's angles and position instead of its arguments.
extern char g_bFreeCamera;
// The gamepad channel `channel` of pad `pad` (0: the active pad) went down since the last read, or is held and its
// repeat is due.
bool GamepadButtonFired(int pad, int channel);

// The value of an input as an axis: a key or gamepad channel (GetRawInput's codes) is 1 while down; the arrow keys
// follow INPUT_AXIS_X / INPUT_AXIS_Y; Shift is also either trigger. inputType selects the key bindings.
float GetInputAxis(int key, const char* inputType);
bool IsInputActive(int key, const char* inputType);

// Reads KeyMap.ini from the user's game directory, after writing it from the language's KeyMap_<LANG>.ini when there
// is none.
void LoadKeyMaps();

#ifdef PIRATES_MODERN
// Config.ini's ControlScheme: which key map LoadKeyMaps reads.
enum eControlScheme {
    CTRL_SCHEME_Numpad = 0,  // KeyMap.ini, the original's
    CTRL_SCHEME_Wasd = 1,    // KeyMap_WASD.ini
    CTRL_SCHEME_COUNT = 2,
};
extern int g_controlScheme;
// Throws the key maps away and loads them again, from the file g_controlScheme now selects.
void ReloadKeyMaps();
// The name a keypad hint shows for the key bound to gameKey for inputType (gameKey itself when none is): a character
// in upper case, "Space", "F1" .. "F12"; empty for a key without one (the number pad's and the arrows).
void GetBoundKeyLabel(int gameKey, const char* inputType, char* label, size_t labelSize);

// A screen whose only action is to leave it (the villain summary, the status page, ...) also leaves on the keys that
// close a message box (ui/MessageBox.cpp): Enter (the main one or the number pad's), Space, numpad 5, and the
// gamepad's A. The original's own keys for such a screen are only Escape or a click. Only a fresh press counts: not a
// held key's auto-repeat, and not a key pressed before the screen's first frame was shown, so an Enter held or
// pressed for the box before cannot close the screen unseen. The set is the same in both control schemes: the WASD
// map leaves the "Menu" group empty and binds neither Enter nor Space there. One object per showing of the screen,
// given every input the screen reads, in order (GetRawInput's codes, after the screen's key map, if any): the first
// read, which comes after the first frame, arms it.
class DismissKeys {
public:
    DismissKeys() : m_armedTimeMs(0), m_bArmed(false) {}
    bool Accepts(int key);

private:
    unsigned int m_armedTimeMs;  // the message clock (GetTickCount) at the first read
    bool m_bArmed;
};
#endif

// Pumps the window's messages and returns the next input, 0 for none. inputType selects the gamepad's key map (NULL:
// the gamepad's channels only).
int GetRawInput(const char* inputType);
#ifdef PIRATES_MODERN
// GetRawInput's last key came from a gamepad (its pad map).
bool WasRawInputFromGamepad();
// The scenes' pause is 'P', which KeyMap.ini binds as Shift+P (a capital is the key with Shift) and sailing takes
// unbound, so the plain P key paused nothing: in a scene's input a plain 'p' is 'P'. Other keys as they are.
int WithPlainPauseKey(const char* inputType, int key);
// While one is alive (a town visit: town/TownMenu.cpp's VisitTown, the sneak's governor and tavern), the pad's Start
// on any of the town's screens (the town menu, the governor, the tavern, trade, the shipwright) opens the pause menu
// on its Options page, as Start does in the scenes. The screens read their keys through the "Menu" map, which gives
// Start out as itself and which none of them takes.
struct PadTownMenuScope {
    PadTownMenuScope();
    ~PadTownMenuScope();
};
#endif
// GetRawInput, with the key passed through the user's key bindings for inputType.
inline int GetInput(const char* inputType) {
    int key = GetRawInput(inputType);
#ifdef PIRATES_MODERN
    // Not a pad's key: its maps give the game's own keys already, and the bindings are the keyboard's (the WASD map
    // binds 'a' to turning left, so the pad's attack, which is 'a', turned the ship instead).
    if (inputType != NULL && g_boundKeyToGameKey != NULL && !WasRawInputFromGamepad()) {
#else
    if (inputType != NULL && g_boundKeyToGameKey != NULL) {
#endif
        char name[256];
        sprintf(name, "%s_%03X", inputType, key);
        g_boundKeyToGameKey->GetAt(name, key);
#ifdef PIRATES_MODERN
        key = WithPlainPauseKey(inputType, key);
#endif
    }
    return key;
}

#ifdef PIRATES_MODERN
// GetGamepadKey gives out each press of a poll once (input/Input.cpp): a press it has given out does not count again
// until the next poll, and the press a map read last is noted, to be marked given out when the map makes a key of it.
bool IsGamepadPressTaken(const GamepadChannel& channel);
void NoteGamepadPress(const GamepadChannel& channel);
#endif

// The gamepad channel went down since the previous read (g_gamepadPrevTimeMs).
inline bool WasPressed(const GamepadChannel& channel) {
#ifdef PIRATES_MODERN
    if ((unsigned int)channel.pressTimeMs <= g_gamepadPrevTimeMs || IsGamepadPressTaken(channel)) {
        return false;
    }
    NoteGamepadPress(channel);
    return true;
#else
    return (unsigned int)channel.pressTimeMs > g_gamepadPrevTimeMs;
#endif
}

#ifdef PIRATES_MODERN
// FlushInput is running: GetRawInput leaves the pads alone meanwhile (input/Input.cpp, GetGamepadKey).
void SetInputFlushing(bool flushing);
#endif

// Throws away the input that is waiting.
inline void FlushInput() {
#ifdef PIRATES_MODERN
    SetInputFlushing(true);
#endif
    while (GetRawInput(NULL) != 0) {
    }
#ifdef PIRATES_MODERN
    SetInputFlushing(false);
#endif
    g_clickButton = 0;
    g_mouseButtons = 0;
}

void DrawDebugTextF(int x, int y, const char* format, ...);
// The statistics the debug keys switch on: build, frame rate, textures, sound voices, memory.
void DrawDebugStats();

// g_zoomLevel's range: the wheel and the sea battle's keys keep it in [ZOOM_LEVEL_MIN, ZOOM_LEVEL_MAX]; the sailing
// key map's triggers zoom out further.
const int ZOOM_LEVEL_MAX = 10;
const int ZOOM_LEVEL_MIN = -13;
const int ZOOM_LEVEL_MIN_GAMEPAD = -18;

// PlayMenuSound's sounds: the interface sounds (as audio/AudioControl.h's eUiSound, numbered differently).
enum eMenuSound {
    MNS_MoveCursor = 0,
    MNS_MoveCursor2 = 1,
    MNS_Select = 2,
    MNS_Back = 3,
    MNS_ButtonClick = 4,      // on g_menuSelectSound
    MNS_MouseOver = 5,        // on g_menuHighlightSound
    MNS_Continue = 6,
    MNS_CoinClick = 7,
    MNS_CoinMouseOver = 8,    // on g_menuHighlightSound
    MNS_ParchPopUp = 9,
    MNS_BoxPopUp = 10,
    MNS_CheckBoxClick = 11,
    MNS_Select2 = 12,
    MNS_CoinClickMany = 13,
    MNS_Error = 14,           // on g_menuRefusedSound
};
// Plays one of the interface sounds (an eMenuSound).
void PlayMenuSound(int sound);

// This unit's globals.
extern const char* g_menuRemarkGroup;  // "Menu"
extern int g_hudModelCount;
enum {
    BUILD_VERSION_CAPACITY = 800,
};
extern char g_buildVersion[BUILD_VERSION_CAPACITY];  // the exe's file time (WinMain), shown as a format by Ctrl+V
extern Sound2D* g_menuSelectSound;
extern Sound2D* g_menuRefusedSound;
extern Sound2D* g_menuHighlightSound;
extern int g_gamepadRepeatIntervalMs;  // after the first repeat (s_gamepadRepeatDelayMs)

#endif

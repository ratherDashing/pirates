#ifndef PLATFORM_MOVIEANDGAMEPAD_H
#define PLATFORM_MOVIEANDGAMEPAD_H

#include <NiCamera.h>
#include <NiTArray.h>

#include "core/String.h"
#include "game/GameTypes.h"
#ifdef PIRATES_LINUX
#include "platform/SdlHost.h"
#endif

class FFont;
class NiNode;

// ---------------------------------------------------------------------------------------------------------------
// The game clock. GetInputLogTime is the wall clock, or the recorded one when an input log is played back (/Si);
// UpdateInputLogTime advances the scaled game time from it once a frame.

double GetElapsedSeconds();
double GetInputLogTime();
void ResetInputLogTime(double currentScaledTimeSecs);
void UpdateInputLogTime(bool paused);

// ---------------------------------------------------------------------------------------------------------------
// Gamepad channels: g_gamepads.pads[0] is all pads together, pads[1..4] the ports. The ports are read by the device
// layer in core/FileStream (OpenGamepads, PollGamepads, UpdateGamepadChannels, SetGamepadRumble).

enum {
    GAMEPAD_CHANNEL_COUNT = 20,
    GAMEPAD_ALL = 0,  // the pads[] entry that sums the ports
    GAMEPAD_FIRST_PORT = 1,
    GAMEPAD_LAST_PORT = 4,
};

// A rumble that goes from one strength to another over a time, on the scaled game clock.
struct GamepadRumbleRamp {
    float fromLeft;
    float fromRight;
    float toLeft;
    float toRight;
#ifdef PIRATES_MODERN
    double startMs;  // exact (g_currentScaledInputLogTimeMs)
#else
    int startMs;
#endif
    unsigned int durationMs;
    bool active;
};

void SetGamepadChannelState(int gamepadIndex, int channelIndex, float value);
void UpdateGamepads(bool logInput);
void RumbleGamepads(int port, float left, float right);
void UpdateGamepadRumble();
#ifdef PIRATES_MODERN
// A short rumble for something that happens to the player in a scene (a blow in a duel, a volley, a shot that hits
// the ship): player 1's ramp (the ship battle's, which it replaces if one is running) from strength to nothing over
// durationMs, at most GAMEPAD_PULSE_MAX_MS. Nothing while a stronger ramp is running, so the ship battle's long
// rumbles are not cut short by a light one.
const unsigned int GAMEPAD_PULSE_MAX_MS = 300;
void PulseGamepadRumble(float strength, unsigned int durationMs);
#endif

// ---------------------------------------------------------------------------------------------------------------
// Bink movies, with optional subtitles from <movie>_<LANGUAGE>.txt.

// One subtitle line: "start, end, fade in, fade out, text", times in milliseconds from the start of the movie.
class Subtitle {
public:
    explicit Subtitle(const String& line);

    String m_text;
    unsigned int m_endMs;
    unsigned int m_fadeInMs;
    unsigned int m_fadeOutMs;
    unsigned int m_startMs;
};

enum eSubtitlePhase {
    SUB_None = 0,
    SUB_FadeIn = 1,
    SUB_FadeOut = 2,
};

class MovieSubtitles {
public:
    MovieSubtitles() {
        Clear();
    }
    ~MovieSubtitles() {
        Clear();
    }

    void Clear();
    void Load(String moviePath);
    void Start();
    void Next();
    void Update();
    void Draw(int alpha);

    bool m_bStarted;
    int m_phase;  // eSubtitlePhase
    NiTArray<Subtitle*> m_lines;
    FFont* m_font;  // NULL: the default font
    int m_current;  // index into m_lines, -1 after the last
    int m_textScale;
    unsigned int m_colour;
    unsigned int m_phaseEndMs;
    unsigned int m_startMs;
};

struct BINK;
struct IDirect3DSurface9;
struct IDirect3DTexture9;
struct IUnknown;

class BinkMovie {
public:
    BinkMovie()
        : m_bink(NULL), m_bStretch(false), m_bYuvSurface(false), m_surface(NULL), m_texture(NULL), m_pUnused10(NULL),
          m_pUnused14(NULL), m_bLinearFilter(true) {
    }
    ~BinkMovie() {
        Close();
    }

    static void UseDirectSound();
    bool Open(const char* path, float volume);
    bool ShowFrame();
    void Close();
#ifdef PIRATES_MODERN
    // The renderer's reset notification while a movie is open: the frame surface is in the default pool, which a
    // device Reset fails on unless it is released first; it is made again after the Reset.
    static bool OnDeviceReset(bool beforeReset, void* movie);
    // The frame surface again, as Open makes it (an offscreen surface, else a dynamic texture's) in the format Open
    // settled on. False with neither.
    bool CreateFrameSurface();
#endif

    BINK* m_bink;
    bool m_bStretch;       // the device can stretch the frame from a surface to the back buffer
    bool m_bYuvSurface;    // the frame surface is YUY2, else X8R8G8B8
    bool m_bLinearFilter;  // cleared when a filtered stretch fails
    IDirect3DSurface9* m_surface;
    IDirect3DTexture9* m_texture;
    // Released by Close and set by nothing.
    IUnknown* m_pUnused10;
    IUnknown* m_pUnused14;
    MovieSubtitles m_subtitles;
};

// Hides the cursor for its lifetime, however many ShowCursor(TRUE) calls are outstanding.
class CursorHider {
public:
    CursorHider() : m_hideCount(0) {
        Hide();
    }
    // One that does not hide the cursor until Hide (RenderFrame's, which hides it only in some states).
    enum Deferred { DEFERRED };
    explicit CursorHider(Deferred) : m_hideCount(0) {
    }
    ~CursorHider();

    void Hide() {
        do {
            ++m_hideCount;
#ifdef PIRATES_LINUX
        } while (SdlShowCursor(FALSE) >= 0);
#else
        } while (ShowCursor(FALSE) >= 0);
#endif
    }
    // Undoes every ShowCursor(FALSE) of Hide.
    void Show() {
        for (unsigned int i = 0; i < m_hideCount; i++) {
#ifdef PIRATES_LINUX
            SdlShowCursor(TRUE);
#else
            ShowCursor(TRUE);
#endif
        }
        m_hideCount = 0;
    }

    unsigned int m_hideCount;
};

// While a Bink movie has frames left to show (its last ShowFrame); the frame loop (RenderFrame) only sleeps
// meanwhile.
extern bool g_bMovieHasMoreFrames;
// Plays the movie to its end, or until "Menu" or the window losing focus (false then). Every caller passes 1 for
// volume, which is not read (the movie plays at GetMovieVolume).
bool PlayBikMovie(const char* path, float volume);

#endif

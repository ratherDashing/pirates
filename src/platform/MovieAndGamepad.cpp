#include "platform/MovieAndGamepad.h"

#include <NiCamera.h>
#include <NiNode.h>
#include <bink.h>
#include <d3d9.h>
#include <mmsystem.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "audio/AudioDriver.h"
#include "audio/AudioManager.h"
#include "audio/AudioSystem.h"
#include "core/AssetIndex.h"
#include "core/FileStream.h"
#include "core/MathUtil.h"
#include "core/Remarks.h"
#include "core/String.h"
#include "core/TextFile.h"
#include "core/TextFormat.h"
#include "game/GameGlobals.h"
#include "input/Input.h"
#include "platform/Gamepad.h"
#ifdef PIRATES_MODERN
#include "platform/CrashHandler.h"
#include "ui/PadLegend.h"
#endif
#include "platform/WinMain.h"
#include "render/FrameRender.h"
#include "render/HudDraw.h"
#include "render/Renderer.h"
#include "render/SceneModel.h"
#include "render/Widescreen.h"
#include "ui/FFont.h"
#ifdef PIRATES_LINUX
#include "platform/SdlHost.h"
#endif

// The longest frame the game clock advances by, in seconds.
static const double s_maxFrameSeconds = 0.2;

// After a channel goes on, the first repeat comes this long after the press.
static int s_gamepadRepeatDelayMs = 500;
static const char* s_gamepadChannelRemarksGroup = "GamePad";
// Registered when the program starts, as the original's static initialiser does (the id is not used).
static const char* s_gamepadChannelRemarksGroupId = RegisterRemarkGroup(s_gamepadChannelRemarksGroup);

// An input log is a sequence of frames: the frame's clock (a double), then a {channel, value} record for each
// channel of pad 1 that changed. Both kinds are 8 bytes and are read into g_elapsedSeconds; a clock whose low word
// is below GAMEPAD_CHANNEL_COUNT is written with that word raised, so that it cannot be taken for a channel.
static unsigned int* s_inputLogChannel = reinterpret_cast<unsigned int*>(&g_elapsedSeconds);
static float* s_inputLogValue = reinterpret_cast<float*>(&g_elapsedSeconds) + 1;

// The DirectSound object Bink plays the movie sound through: Miles' own.
static void* s_movieDirectSound;
bool g_bMovieHasMoreFrames;

static const float s_movieVolumeScale = 32768.0f;
static const int s_subtitleBaseY = 408;
static const int s_subtitleTextScale = 80;
static const unsigned int s_subtitleColour = 0xffffff;
static const int s_subtitleAlignCentred = 4;
static const int s_subtitleWrapWidth = 64;
static const unsigned int s_subtitleDefaultFadeMs = 750;
static const DWORD s_movieFrameSleepMs = 20;

double GetElapsedSeconds() {
    if (g_bInitializeQpCounter) {
        g_bInitializeQpCounter = false;
        QueryPerformanceFrequency(&g_qpFrequency);
        QueryPerformanceCounter(&g_qpCounter);
    }
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
#ifdef PIRATES_MODERN
    // In full: the frames' times come from the differences, which the 24-bit rounding made 0 or 2 ms after hours.
    return (double)(now.QuadPart - g_qpCounter.QuadPart) / (double)g_qpFrequency.QuadPart;
#else
    // X87Single: the original's double arithmetic runs at 24-bit precision (core/MathUtil.h); the game clock's
    // frame times jitter by its rounding, and every timed effect's age follows them.
    return X87Single((double)(now.QuadPart - g_qpCounter.QuadPart) / (double)g_qpFrequency.QuadPart);
#endif
}

void ResetInputLogTime(double currentScaledTimeSecs) {
    g_currentScaledInputLogTimeSecs = currentScaledTimeSecs;
    g_previousInputLogTimeSecs = 0.0;
    g_elapsedScaledInputLogTimeSecs = 0.0;
    g_elapsedInputLogTimeSecs = 0.0;
    g_inputLogTimeScale = 1.0;
#ifdef PIRATES_MODERN
    g_currentScaledInputLogTimeMs = currentScaledTimeSecs * 1000.0;
#else
    g_currentScaledInputLogTimeMs = (int)X87Single(currentScaledTimeSecs * 1000.0);
#endif
    g_elapsedScaledInputLogTimeMs = 0;
    g_inputLogTimerCounter = 0;
}

void UpdateInputLogTime(bool paused) {
    double now = GetInputLogTime();
#ifdef PIRATES_MODERN
    // Double precision throughout: rounded to 24 bits as the original's x87 did, the clock (which the original also
    // carried on from the save) advanced by 0 or 2 ms a frame past 4.5 hours and not at all past 9 at high frame
    // rates. The clock is not taken back to the save's on a load (SaveGame), so it counts this session only.
    g_elapsedInputLogTimeSecs = g_previousInputLogTimeSecs != 0.0 ? now - g_previousInputLogTimeSecs : 0.0;
    g_previousInputLogTimeSecs = now;
    if (paused) {
        g_elapsedScaledInputLogTimeSecs = 0.0;
    } else {
        g_elapsedScaledInputLogTimeSecs = g_inputLogTimeScale * g_elapsedInputLogTimeSecs;
        if (g_elapsedScaledInputLogTimeSecs > s_maxFrameSeconds) {
            g_elapsedScaledInputLogTimeSecs = s_maxFrameSeconds;
        }
    }
    g_currentScaledInputLogTimeSecs += g_elapsedScaledInputLogTimeSecs;
    // Exact milliseconds (GameGlobals.h): the frame's whole ones lost up to 1 ms a frame (a seventh of the time at
    // 144 frames a second) and were 0 for frames under 1 ms.
    g_currentScaledInputLogTimeMs = g_currentScaledInputLogTimeSecs * 1000.0;
    g_elapsedScaledInputLogTimeMs = g_elapsedScaledInputLogTimeSecs * 1000.0;
#else
    // Each double operation rounded as the original's 24-bit x87 rounds it (0xaafd0; core/MathUtil.h X87Single).
    g_elapsedInputLogTimeSecs = g_previousInputLogTimeSecs != 0.0 ? X87Single(now - g_previousInputLogTimeSecs) : 0.0;
    g_previousInputLogTimeSecs = now;
    if (paused) {
        g_elapsedScaledInputLogTimeSecs = 0.0;
    } else {
        g_elapsedScaledInputLogTimeSecs = X87Single(g_inputLogTimeScale * g_elapsedInputLogTimeSecs);
        if (g_elapsedScaledInputLogTimeSecs > s_maxFrameSeconds) {
            g_elapsedScaledInputLogTimeSecs = s_maxFrameSeconds;
        }
    }
    g_currentScaledInputLogTimeSecs = X87Single(g_currentScaledInputLogTimeSecs + g_elapsedScaledInputLogTimeSecs);
    g_currentScaledInputLogTimeMs = (int)X87Single(g_currentScaledInputLogTimeSecs * 1000.0);
    g_elapsedScaledInputLogTimeMs = (int)X87Single(g_elapsedScaledInputLogTimeSecs * 1000.0);
#endif
    ++g_gameFrameCount;
    g_inputLogTimeStamps[g_inputLogTimeStampIndex] = now;
    ++g_inputLogTimeStampIndex;
    ++g_inputLogTimerCounter;
    if (g_inputLogTimeStampIndex >= sizeof(g_inputLogTimeStamps) / sizeof(g_inputLogTimeStamps[0])) {
        g_inputLogTimeStampIndex = 0;
    }
}

// ---------------------------------------------------------------------------------------------------------------

void BinkMovie::UseDirectSound() {
    AudioDriver* driver = g_audioSystem.m_driver;
    if (driver != NULL) {
        s_movieDirectSound = driver->GetDirectSound(NULL);
        if (s_movieDirectSound == NULL) {
            driver->GetDirectSound(&s_movieDirectSound);
        }
#ifdef PIRATES_MODERN
        // Miles 9.x shares no DirectSound object: the driver hands out its digital driver, and Bink mixes into it.
        BinkSoundUseMiles(s_movieDirectSound);
#else
        BinkSoundUseDirectSound(s_movieDirectSound);
#endif
    }
}

// Plays the movie to its end, or until the menu key or losing the focus stops it; true when it ran to the end (or
// could not be played).
bool PlayBikMovie(const char* path, float volume) {
    if (g_bSkipMovie || g_bQuitting) {
        return false;
    }
    CursorHider cursorHider;
    FlushInput();
#ifdef PIRATES_MODERN
    // Any of the "Menu" map's buttons stops the movie, A among them.
    PadLegendScope legend("<A> Skip");
#endif
    bool finished = true;
    BinkMovie movie;
    BinkMovie::UseDirectSound();
    if (movie.Open(path, GetMovieVolume())) {
        if (movie.ShowFrame()) {
            do {
                if (!g_app.m_bActive || GetInput("Menu") != 0) {
                    finished = false;
                    break;
                }
                Sleep(s_movieFrameSleepMs);
            } while (movie.ShowFrame());
        }
        movie.Close();
    }
    return finished;
}

// Opens a loose movie file (not one inside an archive) and makes the surface its frames are copied to.
bool BinkMovie::Open(const char* path, float volume) {
    AssetEntry* entry = FindAsset(path, NULL);
    if (entry == NULL) {
        return false;
    }
    String* folder = entry->container;
    if (folder != NULL && folder->m_chars[folder->Length() - 1] != '\\') {
        return false;
    }
    if (folder == NULL) {
        folder = &g_emptyString;
    }
    String fullPath = folder->m_chars + entry->name;
    m_bink = BinkOpen(fullPath.m_chars, 0);
    if (m_bink == NULL) {
        OutputMainRemarksF(RL_Always, "Bink error: %s", BinkGetError());
        return false;
    }
    BinkSetVolume(m_bink, 0, (S32)(volume * s_movieVolumeScale));
    D3DCAPS9 caps;
    GetD3DDevice()->GetDeviceCaps(&caps);
    m_bStretch = (caps.DevCaps2 & D3DDEVCAPS2_CAN_STRETCHRECT_FROM_TEXTURES) != 0;
    bool opened;
    if (!m_bStretch) {
        opened = true;
    } else {
        HRESULT result = GetD3DDevice()->CreateOffscreenPlainSurface(m_bink->Width, m_bink->Height, D3DFMT_YUY2,
                                                                      D3DPOOL_DEFAULT, &m_surface, NULL);
        if (result == D3D_OK) {
            m_bYuvSurface = true;
        } else {
            result = GetD3DDevice()->CreateOffscreenPlainSurface(m_bink->Width, m_bink->Height, D3DFMT_X8R8G8B8,
                                                                 D3DPOOL_DEFAULT, &m_surface, NULL);
        }
        if (result != D3D_OK || m_surface == NULL) {
            result = GetD3DDevice()->CreateTexture(m_bink->Width, m_bink->Height, 1, D3DUSAGE_DYNAMIC,
                                                   m_bYuvSurface ? D3DFMT_YUY2 : D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT,
                                                   &m_texture, NULL);
            if (result != D3D_OK || (m_texture != NULL && (result = m_texture->GetSurfaceLevel(0, &m_surface)) != D3D_OK)
                || m_surface == NULL) {
                Close();
            }
        }
        opened = result == D3D_OK;
#ifdef PIRATES_MODERN
        if (opened) {
            g_spRenderer->AddResetNotificationFunc(OnDeviceReset, this);
        }
#endif
    }
    m_subtitles.Load(path);
    m_subtitles.m_textScale = s_subtitleTextScale;
    m_subtitles.m_colour = s_subtitleColour;
    m_subtitles.m_font = NULL;
    UpdateSceneModels();
    return opened;
}

// Shows the next frame when it is due; false once the movie has ended.
bool BinkMovie::ShowFrame() {
    if (m_bink == NULL || g_bQuitting) {
        return false;
    }
    if (BinkWait(m_bink) != 0) {
        return g_bMovieHasMoreFrames;
    }
    BinkDoFrame(m_bink);
#ifdef PIRATES_MODERN
    // A movie frame is a frame for the hang watchdog (platform/CrashHandler.cpp): the movie never goes through
    // RenderFrame, and the opening movies run far past the watchdog's 10 s.
    NoteFrameForHangWatchdog(g_app.m_hWnd);
    // The movie draws with the device directly, so nothing else gives the engine a chance to restore a lost device
    // while it plays: a clear through the renderer does (and OnDeviceReset makes the frame surface again). Frames
    // are skipped until the device is back.
    if (GetD3DDevice()->TestCooperativeLevel() != D3D_OK) {
        g_spRenderer->ClearBuffer(NULL, NiRenderer::CLEAR_BACKBUFFER);
        goto nextFrame;
    }
    if (m_bStretch && m_surface == NULL) {
        goto nextFrame;
    }
#endif
    if (m_bStretch) {
        IDirect3DSurface9* surface = m_surface;
        D3DLOCKED_RECT locked;
        if (surface->LockRect(&locked, NULL, 0) != D3D_OK) {
            goto nextFrame;
        }
        S32 copyFailed = BinkCopyToBuffer(m_bink, locked.pBits, locked.Pitch, m_bink->Height, 0, 0,
                                          BINKCOPYALL | (m_bYuvSurface ? BINKSURFACEYUY2 : BINKSURFACE32));
        surface->UnlockRect();
        if (copyFailed) {
            goto nextFrame;
        }
        IDirect3DSurface9* backBuffer = NULL;
        GetD3DDevice()->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &backBuffer);
#ifdef PIRATES_MODERN
        // Widescreen: the 4:3 movie into the centred 4:3 rectangle, black beside it; vanilla stretches it over the
        // whole back buffer. The same at 4:3.
        RECT movieRect;
        movieRect.left = GetInterfacePixelLeft();
        movieRect.top = GetInterfacePixelTop();
        movieRect.right = movieRect.left + GetInterfacePixelWidth();
        movieRect.bottom = movieRect.top + GetInterfacePixelHeight();
        if (!IsStandardAspectScreen()) {
            GetD3DDevice()->Clear(0, NULL, D3DCLEAR_TARGET, 0, 0.0f, 0);
        }
        if (GetD3DDevice()->StretchRect(surface, NULL, backBuffer, &movieRect,
                                        m_bLinearFilter ? D3DTEXF_LINEAR : D3DTEXF_NONE) != D3D_OK
            && m_bLinearFilter) {
            GetD3DDevice()->StretchRect(surface, NULL, backBuffer, &movieRect, D3DTEXF_NONE);
            m_bLinearFilter = false;
        }
#else
        if (GetD3DDevice()->StretchRect(surface, NULL, backBuffer, NULL,
                                        m_bLinearFilter ? D3DTEXF_LINEAR : D3DTEXF_NONE) != D3D_OK
            && m_bLinearFilter) {
            GetD3DDevice()->StretchRect(surface, NULL, backBuffer, NULL, D3DTEXF_NONE);
            m_bLinearFilter = false;
        }
#endif
        backBuffer->Release();
    } else {
        unsigned int x = (g_windowWidth - m_bink->Width) / 2;
        unsigned int y = (g_windowHeight - m_bink->Height) / 2;
        GetD3DDevice()->Clear(0, NULL, D3DCLEAR_TARGET, 0, 0.0f, 0);
        IDirect3DSurface9* backBuffer = NULL;
        GetD3DDevice()->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &backBuffer);
        D3DLOCKED_RECT locked;
        if (backBuffer->LockRect(&locked, NULL, 0) != D3D_OK) {
#ifdef PIRATES_BUGFIX
            // GetBackBuffer added a reference; the original leaks it on every failed lock (a lost device).
            backBuffer->Release();
#endif
            goto nextFrame;
        }
        S32 copyFailed = BinkCopyToBuffer(m_bink, locked.pBits, locked.Pitch, m_bink->Height, x, y,
                                          BINKCOPYALL | BINKSURFACE32);
        backBuffer->UnlockRect();
        backBuffer->Release();
        if (copyFailed) {
            goto nextFrame;
        }
    }
    m_subtitles.Update();
#ifdef PIRATES_MODERN
    // The pad's legend, which RenderFrame draws elsewhere: drawn over the frame as the subtitles are.
    if (IsPadLegendShown()) {
        DrawPadLegend();
        PurgeTextCache();
        g_spInterfaceRoot->Update(0.0f, true);
        // The button pictures are quads made this frame: they get their properties here, as RenderFrame gives
        // the HUD's (the subtitles' text has its own, so this path never needed it; without it the renderer read a
        // missing alpha property).
        g_spInterfaceRoot->UpdateProperties();
        g_spInterfaceRoot->UpdateEffects();
        g_spInterfaceCamera->Clear(6);
        g_spInterfaceCamera->Click();
        ClearHudNodes(false);
    }
#endif
    GetD3DDevice()->Present(NULL, NULL, NULL, NULL);
nextFrame:
    g_bMovieHasMoreFrames = m_bink->FrameNum < m_bink->Frames;
    if (g_bMovieHasMoreFrames) {
        BinkNextFrame(m_bink);
    }
    return g_bMovieHasMoreFrames;
}

void BinkMovie::Close() {
#ifdef PIRATES_MODERN
    if (g_spRenderer != NULL) {
        g_spRenderer->RemoveResetNotificationFunc(OnDeviceReset);
    }
#endif
    if (m_surface != NULL) {
        m_surface->Release();
        m_surface = NULL;
    }
    if (m_texture != NULL) {
        m_texture->Release();
        m_texture = NULL;
    }
    if (m_pUnused10 != NULL) {
        m_pUnused10->Release();
        m_pUnused10 = NULL;
    }
    if (m_pUnused14 != NULL) {
        m_pUnused14->Release();
        m_pUnused14 = NULL;
    }
    if (m_bink != NULL) {
        BinkClose(m_bink);
    }
    m_bink = NULL;
    g_bMovieHasMoreFrames = false;
    m_subtitles.Clear();
}

#ifdef PIRATES_MODERN
bool BinkMovie::OnDeviceReset(bool beforeReset, void* data) {
    BinkMovie* movie = static_cast<BinkMovie*>(data);
    if (beforeReset) {
        if (movie->m_surface != NULL) {
            movie->m_surface->Release();
            movie->m_surface = NULL;
        }
        if (movie->m_texture != NULL) {
            movie->m_texture->Release();
            movie->m_texture = NULL;
        }
    } else if (movie->m_bink != NULL) {
        // Without a surface ShowFrame skips the frames; the Reset itself has succeeded either way.
        movie->CreateFrameSurface();
    }
    return true;
}

bool BinkMovie::CreateFrameSurface() {
    D3DFORMAT format = m_bYuvSurface ? D3DFMT_YUY2 : D3DFMT_X8R8G8B8;
    if (GetD3DDevice()->CreateOffscreenPlainSurface(m_bink->Width, m_bink->Height, format, D3DPOOL_DEFAULT,
                                                    &m_surface, NULL) == D3D_OK) {
        return true;
    }
    m_surface = NULL;
    if (GetD3DDevice()->CreateTexture(m_bink->Width, m_bink->Height, 1, D3DUSAGE_DYNAMIC, format, D3DPOOL_DEFAULT,
                                      &m_texture, NULL) != D3D_OK) {
        m_texture = NULL;
        return false;
    }
    if (m_texture->GetSurfaceLevel(0, &m_surface) != D3D_OK) {
        m_texture->Release();
        m_texture = NULL;
        m_surface = NULL;
        return false;
    }
    return true;
}
#endif

CursorHider::~CursorHider() {
    if (m_hideCount > 0) {
        for (unsigned int i = 0; i < m_hideCount; ++i) {
#ifdef PIRATES_LINUX
            SdlShowCursor(TRUE);
#else
            ShowCursor(TRUE);
#endif
        }
        m_hideCount = 0;
    }
}

void MovieSubtitles::Clear() {
    m_bStarted = false;
    m_current = -1;
    m_phase = SUB_None;
    m_phaseEndMs = 0;
    m_startMs = 0;
    m_colour = 0;
    m_textScale = 100;
    m_font = NULL;
    for (unsigned int i = 0; i < m_lines.GetSize(); ++i) {
        delete m_lines.RemoveAt(i);
    }
    m_lines.RemoveAll();
}

void MovieSubtitles::Draw(int alpha) {
    int scale = m_textScale;
    g_hudTextSize = scale;
    int height = (int)GetHudTextHeight(m_font, NULL);
    DrawHudText(m_font, m_lines.GetAt(m_current)->m_text.m_chars, g_hudWidth / 2, s_subtitleBaseY - height, scale,
                (alpha << 24) | m_colour, s_subtitleAlignCentred, -1, 0);
    PurgeTextCache();
    g_spInterfaceRoot->Update(0.0f, true);
    g_spInterfaceCamera->Clear(6);
    g_spInterfaceCamera->Click();
    ClearHudNodes(false);
}

void MovieSubtitles::Update() {
    if (m_lines.GetSize() == 0) {
        return;
    }
    if (!m_bStarted) {
        Start();
    }
    if (m_current < 0) {
        return;
    }
#ifdef PIRATES_MODERN
    // Whole ms of wall-clock time: the subtitles' times and fades are whole ms.
    unsigned int now = (unsigned int)GetElapsedTimeMs() - m_startMs;
#else
    unsigned int now = GetElapsedTimeMs() - m_startMs;
#endif
    Subtitle* line = m_lines.GetAt(m_current);
    if (now < line->m_startMs) {
        return;
    }
    if (now >= line->m_endMs) {
        if (m_phase == SUB_None) {
            m_phase = SUB_FadeOut;
        }
        if (m_phase == SUB_FadeOut && m_phaseEndMs == 0) {
            m_phaseEndMs = line->m_fadeOutMs + now;
        }
        if (m_phaseEndMs < now) {
            Next();
            m_phase = SUB_FadeIn;
            m_phaseEndMs = 0;
            return;
        }
        Draw((int)((float)(m_phaseEndMs - now) / (float)line->m_fadeOutMs * 255.0f));
    } else {
        if (m_phase == SUB_None) {
            m_phase = SUB_FadeIn;
        }
        if (m_phase == SUB_FadeIn && m_phaseEndMs == 0) {
            m_phaseEndMs = line->m_fadeInMs + now;
        }
        if (m_phaseEndMs < now) {
            Draw(255);
            m_phase = SUB_FadeOut;
            m_phaseEndMs = 0;
            return;
        }
        Draw((int)((1.0f - (float)(m_phaseEndMs - now) / (float)line->m_fadeInMs) * 255.0f));
    }
}

// Reads <movie>_<LANGUAGE>.txt, if there is one: a subtitle a line; empty lines and lines starting with ';' are
// skipped.
void MovieSubtitles::Load(String moviePath) {
    NiTArray<String> lines;
    int dot = moviePath.ReverseFind('.');
    if (dot >= 0) {
        moviePath = moviePath.Left(dot);
    }
    moviePath += g_textFormatter.GetLanguageCode();
    moviePath += ".txt";
    const char* subtitlePath = moviePath.m_chars;
    if (AssetExists(subtitlePath)) {
        ReadTextAssetLines(&lines, subtitlePath, true);
        if (lines.GetEffectiveSize() != 0) {
            m_lines.SetSize(lines.GetSize());
            for (unsigned int i = 0; i < lines.GetSize(); ++i) {
                const String& text = lines.GetAt(i);
                if (text.Length() != 0 && text.m_chars[0] != ';') {
                    m_lines.Add(new Subtitle(text));
                }
            }
        }
    }
}

Subtitle::Subtitle(const String& line) {
    m_startMs = 0;
    m_endMs = 0;
    m_fadeInMs = s_subtitleDefaultFadeMs;
    m_fadeOutMs = s_subtitleDefaultFadeMs;
    m_text.WordWrap(s_subtitleWrapWidth);
    if (line.Length() != 0) {
        String field;
        int pos = 0;
        field = line.Tokenize(&pos, ',');
        field.TrimStart();
        field.TrimEnd();
        m_startMs = field.ParseInt(10);
        field = line.Tokenize(&pos, ',');
        field.TrimStart();
        field.TrimEnd();
        m_endMs = field.ParseInt(10);
        field = line.Tokenize(&pos, ',');
        field.TrimStart();
        field.TrimEnd();
        m_fadeInMs = field.ParseInt(10);
        field = line.Tokenize(&pos, ',');
        field.TrimStart();
        field.TrimEnd();
        m_fadeOutMs = field.ParseInt(10);
        m_text = line.Mid(pos, line.Length() - pos);
        m_text.TrimStart();
        m_text.TrimEnd();
        m_text.WordWrap(s_subtitleWrapWidth);
    }
}

void MovieSubtitles::Next() {
    if (m_bStarted) {
        if (m_current + 1 < (int)m_lines.GetSize()) {
            ++m_current;
        } else {
            m_current = -1;
        }
    }
}

void MovieSubtitles::Start() {
    m_bStarted = true;
#ifdef PIRATES_MODERN
    m_startMs = (unsigned int)GetElapsedTimeMs();  // whole ms, as Update takes them
#else
    m_startMs = GetElapsedTimeMs();
#endif
    Next();
}

// ---------------------------------------------------------------------------------------------------------------

bool OutputGamepadChannelRemarksF(int level, const char* format, ...) {
    if (!g_bOutputRemarks || (level != RL_Always && g_remarkLevels == 0)) {
        return false;
    }
    va_list args;
    va_start(args, format);
    return OutputRemarksVF(s_gamepadChannelRemarksGroup, level, format, args);
}

// value is clamped to -1..1. A channel going on records the press time and schedules the first repeat; going off
// records the release time.
void SetGamepadChannelState(int gamepadIndex, int channelIndex, float value) {
    GamepadChannel& channel = g_gamepads.pads[gamepadIndex].channels[channelIndex];
    if (value > 1.0f) {
        value = 1.0f;
    } else if (value < -1.0f) {
        value = -1.0f;
    }
    if (channel.value == 0.0f && value != 0.0f) {
        channel.pressTimeMs = g_gamepadTimeMs;
        channel.nextRepeatMs = g_gamepadTimeMs + s_gamepadRepeatDelayMs;
        OutputGamepadChannelRemarksF(RL_Warning, "GamePad[%d]:%d ON", gamepadIndex, channelIndex);
    }
    if (channel.value != 0.0f && value == 0.0f) {
        channel.releaseTimeMs = g_gamepadTimeMs;
        OutputGamepadChannelRemarksF(RL_Warning, "GamePad[%d]:%d OFF", gamepadIndex, channelIndex);
    }
    if (channel.value != value) {
        OutputGamepadChannelRemarksF(RL_Detail, "GamePad[%d]:%d = %f", gamepadIndex, channelIndex, value);
    }
    channel.value = value;
}

void LogGamepadInput();

// Once a frame: reads the pads (unless an input log is being played back), records or plays back the input log,
// sums the ports into pads[GAMEPAD_ALL] and keeps this frame's state as the previous one.
void UpdateGamepads(bool logInput) {
    unsigned int previousMs = g_gamepadTimeMs;
    g_activeGamepadPort = g_playerGamepadPorts[0];
    g_gamepadPrevTimeMs = previousMs;
    g_gamepadTimeMs = (unsigned int)(g_elapsedSeconds * 1000.0);
    if (g_gamepadTimeMs <= previousMs) {
        g_gamepadTimeMs = previousMs + 1;
    }
    if (!logInput || g_inputLoggingMode != ILM_LoadInput) {
        static bool s_bGamepadsOpened = OpenGamepads();
        if (!g_bGamepadReconnectActive) {
            PollGamepads();
            UpdateGamepadChannels();
        }
    }
    if (logInput) {
        LogGamepadInput();
    }
    for (int channel = 0; channel < GAMEPAD_CHANNEL_COUNT; ++channel) {
        SetGamepadChannelState(GAMEPAD_ALL, channel,
                               g_gamepads.pads[1].channels[channel].value + g_gamepads.pads[2].channels[channel].value
                                   + g_gamepads.pads[3].channels[channel].value
                                   + g_gamepads.pads[4].channels[channel].value);
    }
    g_previousGamepads = g_gamepads;
}

// The log file named after the command-line option, opened on drive D:. The option is three characters.
FILE* OpenInputLog(const char* option, const char* mode) {
    const char* found = strstr(GetCommandLineA(), option);
    if (found == NULL) {
        return (FILE*)g_pFile;
    }
    char arguments[256];
#ifdef PIRATES_BUGFIX
    // The rest of the command line can be longer than the buffer.
    strncpy(arguments, found, sizeof(arguments) - 1);
    arguments[sizeof(arguments) - 1] = '\0';
#else
    strcpy(arguments, found);
#endif
    char* name = strtok(arguments + 3, " ");
    if (name != NULL) {
        name -= 3;
        strncpy(name, "D:\\", 3);
        g_pFile = fopen(name, mode);
    }
    return (FILE*)g_pFile;
}

// Writes pad 1's changed channels to the input log (/So), or sets them from it (/Si).
void LogGamepadInput() {
    if (g_inputLoggingMode == ILM_NoLogging) {
        return;
    }
    if (g_inputLoggingMode == ILM_SaveInput) {
        if (*s_inputLogChannel < GAMEPAD_CHANNEL_COUNT) {
            *s_inputLogChannel = GAMEPAD_CHANNEL_COUNT;
        }
        fwrite(s_inputLogChannel, sizeof(double), 1, (FILE*)g_pFile);
        int channel = 0;
        do {
            float value = g_gamepads.pads[1].channels[channel].value;
            if (g_previousGamepads.pads[1].channels[channel].value != value) {
                fwrite(&channel, sizeof(channel), 1, (FILE*)g_pFile);
                fwrite(&value, sizeof(value), 1, (FILE*)g_pFile);
            }
            ++channel;
        } while (channel < GAMEPAD_CHANNEL_COUNT);
    } else if (g_inputLoggingMode == ILM_LoadInput) {
        fread(s_inputLogChannel, sizeof(double), 1, (FILE*)g_pFile);
        while (*s_inputLogChannel < GAMEPAD_CHANNEL_COUNT) {
            SetGamepadChannelState(1, *s_inputLogChannel, *s_inputLogValue);
            fread(s_inputLogChannel, sizeof(double), 1, (FILE*)g_pFile);
        }
        if (feof((FILE*)g_pFile)) {
            g_inputLoggingMode = ILM_NoLogging;
        }
    }
}

// The first call opens the input log: /Si<name> plays one back, /So<name> records one.
double GetInputLogTime() {
    if (g_inputLoggingMode == ILM_Uninitialized) {
        if (OpenInputLog("/Si", "rb") != NULL) {
            g_inputLoggingMode = ILM_LoadInput;
        } else {
            g_inputLoggingMode = OpenInputLog("/So", "wb") != NULL ? ILM_SaveInput : ILM_NoLogging;
        }
    }
    if (g_inputLoggingMode != ILM_LoadInput) {
        return g_elapsedSeconds = GetElapsedSeconds();
    }
    if (g_elapsedSeconds == 0.0) {
        fread(&g_elapsedSeconds, sizeof(g_elapsedSeconds), 1, (FILE*)g_pFile);
    }
    return g_elapsedSeconds;
}

// port is 1-based; 0 is the active player's port, and when that is 0 too, every port.
void RumbleGamepads(int port, float left, float right) {
    if (port == 0) {
        port = g_activeGamepadPort;
    }
    unsigned int first = 0;
    unsigned int last = GAMEPAD_LAST_PORT - GAMEPAD_FIRST_PORT;
    if (port != 0) {
        last = port - 1;
        first = last;
    }
    for (unsigned int i = first; i <= last; ++i) {
        SetGamepadRumble(i, left, right);
    }
}

#ifdef PIRATES_MODERN
void PulseGamepadRumble(float strength, unsigned int durationMs) {
    GamepadRumbleRamp& ramp = g_rumbleRamps[0];
    if (ramp.active) {
        double elapsed = g_currentScaledInputLogTimeMs - ramp.startMs;
        if (elapsed >= 0.0 && elapsed < ramp.durationMs) {
            float t = (float)(elapsed / ramp.durationMs);
            if ((ramp.toLeft - ramp.fromLeft) * t + ramp.fromLeft > strength) {
                return;
            }
        }
    }
    ramp.fromLeft = strength;
    ramp.fromRight = strength;
    ramp.toLeft = 0.0f;
    ramp.toRight = 0.0f;
    ramp.durationMs = durationMs > GAMEPAD_PULSE_MAX_MS ? GAMEPAD_PULSE_MAX_MS : durationMs;
    ramp.startMs = g_currentScaledInputLogTimeMs;
    ramp.active = true;
}

// The ramps run on the game's clock, which stands still while the game is paused or a box is up: one caught there
// would be sent again every frame, a rumble without end. Each is also given up once that clock has stood still this
// long on the wall clock. Not this long after it should have ended on the wall clock: below five frames a second the
// game's clock runs slower than the wall's (a frame counts at most s_maxFrameSeconds), and that cut ramps short.
static const double s_rumbleRampGraceMs = 500.0;
#endif

void UpdateGamepadRumble() {
#ifdef PIRATES_MODERN
    double now = g_currentScaledInputLogTimeMs;
    // Per ramp: its start and the game's clock as last seen, and the wall clock when either was last seen to change.
    static double s_rampSeenStartMs[sizeof(g_rumbleRamps) / sizeof(g_rumbleRamps[0])];
    static double s_rampSeenNowMs[sizeof(g_rumbleRamps) / sizeof(g_rumbleRamps[0])];
    static double s_rampWallStartMs[sizeof(g_rumbleRamps) / sizeof(g_rumbleRamps[0])];
    double wallNow = GetElapsedTimeMs();
#else
    int now = g_currentScaledInputLogTimeMs;
#endif
    for (int player = 0; player < sizeof(g_rumbleRamps) / sizeof(g_rumbleRamps[0]); ++player) {
        GamepadRumbleRamp& ramp = g_rumbleRamps[player];
        if (!ramp.active) {
            continue;
        }
#ifdef PIRATES_MODERN
        if (ramp.startMs != s_rampSeenStartMs[player] || now != s_rampSeenNowMs[player]) {
            s_rampSeenStartMs[player] = ramp.startMs;
            s_rampSeenNowMs[player] = now;
            s_rampWallStartMs[player] = wallNow;
        }
        double elapsed = now - ramp.startMs;
        // A start time in the future counts as past the end (the original's unsigned compare).
        if (elapsed < 0.0 || elapsed > ramp.durationMs
            || wallNow - s_rampWallStartMs[player] > s_rumbleRampGraceMs) {
#else
        int elapsed = now - ramp.startMs;
        // Compared unsigned: a start time in the future counts as past the end.
        if (elapsed > ramp.durationMs) {
#endif
            RumbleGamepads(g_playerGamepadPorts[player], 0.0f, 0.0f);
            ramp.active = false;
        } else {
            float t = (float)elapsed;
            float duration = (float)ramp.durationMs;
            RumbleGamepads(g_playerGamepadPorts[player], (ramp.toLeft - ramp.fromLeft) * t / duration + ramp.fromLeft,
                           (ramp.toRight - ramp.fromRight) * t / duration + ramp.fromRight);
        }
    }
}

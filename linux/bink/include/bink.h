// The part of the Bink video API the game calls, implemented on FFmpeg's Bink decoder, with the sound played
// through the Linux Miles mixer (linux/bink/bink.cpp). Names, signatures and the meaning of the fields follow RAD's bink.h so the game's source
// compiles unchanged; nothing here is laid out for binary compatibility with binkw64.dll.
#ifndef PIRATES_LINUX_BINK_H
#define PIRATES_LINUX_BINK_H

#include <stdint.h>

// Shared with the Linux mss.h, which defines the same set: whichever header comes first wins.
#ifndef RAD_BASE_TYPES_DEFINED
#define RAD_BASE_TYPES_DEFINED
typedef int8_t S8;
typedef uint8_t U8;
typedef int16_t S16;
typedef uint16_t U16;
typedef int32_t S32;
typedef uint32_t U32;
typedef int64_t S64;
typedef uint64_t U64;
typedef float F32;
#endif

#ifndef RADLINK
#define RADLINK
#endif
#ifndef RADEXPLINK
#define RADEXPLINK
#endif
#ifndef RADEXPFUNC
#ifdef __cplusplus
#define RADEXPFUNC extern "C"
#else
#define RADEXPFUNC
#endif
#endif

// The head of RAD's BINK, in its order. The movie's own state follows it in memory and is not part of the API.
typedef struct BINK {
    U32 Width;        // in pixels
    U32 Height;
    U32 Frames;       // number of frames in the movie
    U32 FrameNum;     // frame to be displayed, 1 based
    U32 LastFrameNum; // last frame decompressed, 1 based (0 before the first BinkDoFrame)
    U32 FrameRate;    // frames per second = FrameRate / FrameRateDiv
    U32 FrameRateDiv;
    U32 ReadError;    // non-zero once the file ended or failed before the movie's last frame
    U32 OpenFlags;    // the flags given to BinkOpen
    S32 NumTracks;    // sound tracks in the file
} BINK;
typedef struct BINK* HBINK;

// BinkOpen flags. None changes anything here: the game opens with 0.
#define BINKSNDTRACK 0x00004000
#define BINKNOSKIP 0x00080000

// BinkCopyToBuffer flags: a surface format, or'ed with copy flags.
#define BINKSURFACE32 3     // 4 bytes a pixel: blue, green, red, 255 (D3DFMT_X8R8G8B8)
#define BINKSURFACEYUY2 13  // 2 bytes a pixel: Y0 U Y1 V (D3DFMT_YUY2)
#define BINKSURFACEMASK 15
#define BINKCOPYALL 0x80000000  // copy every pixel, not only the changed ones (always the case here)

// -> the movie, on its first frame, or NULL (BinkGetError says why). The name is a Windows path.
RADEXPFUNC HBINK RADEXPLINK BinkOpen(const char* name, U32 flags);
RADEXPFUNC void RADEXPLINK BinkClose(HBINK bnk);
// -> why the last BinkOpen failed.
RADEXPFUNC char* RADEXPLINK BinkGetError(void);

// Playback is: while the movie runs { if (!BinkWait) { BinkDoFrame; BinkCopyToBuffer; BinkNextFrame; } }
// -> non-zero while it is too early to show frame FrameNum.
RADEXPFUNC S32 RADEXPLINK BinkWait(HBINK bnk);
// Decompresses frame FrameNum (and feeds its sound). -> 0
RADEXPFUNC S32 RADEXPLINK BinkDoFrame(HBINK bnk);
// Copies the decompressed frame to (destx, desty) of a buffer destheight rows high. -> 0, or non-zero when nothing
// was copied (no frame yet, a surface format other than the two above, or no row inside the buffer).
RADEXPFUNC S32 RADEXPLINK BinkCopyToBuffer(HBINK bnk, void* dest, S32 destpitch, U32 destheight, U32 destx,
                                           U32 desty, U32 flags);
// Moves on to the next frame; stays on the last one (the game stops there: movies do not loop).
RADEXPFUNC void RADEXPLINK BinkNextFrame(HBINK bnk);
// volume: 0 is silent, 32768 the movie's own level, up to 65536 for twice that. Only track 0 plays.
RADEXPFUNC void RADEXPLINK BinkSetVolume(HBINK bnk, U32 trackid, S32 volume);

// Sound goes through Miles only: after BinkSoundUseMiles(driver) the movies opened play their sound as a voice of
// that digital driver's mixer (linux/miles), for as long as it is the open driver. Without the call, with a NULL
// driver or after BinkSoundUseDirectSound they are silent; Bink never opens an audio device of its own.
struct BINKSND;
typedef S32 (RADLINK* BINKSNDOPEN)(struct BINKSND* snd, U32 freq, S32 bits, S32 chans, U32 flags, HBINK bink);
typedef BINKSNDOPEN (RADLINK* BINKSNDSYSOPEN)(uintptr_t param);
RADEXPFUNC S32 RADEXPLINK BinkSetSoundSystem(BINKSNDSYSOPEN open, uintptr_t param);
// (RAD's UINTa is spelled uintptr_t here so that the name is left to mss.h.)
RADEXPFUNC BINKSNDOPEN RADEXPLINK BinkOpenMiles(uintptr_t param);        // only as BinkSetSoundSystem's argument
RADEXPFUNC BINKSNDOPEN RADEXPLINK BinkOpenDirectSound(uintptr_t param);  // the same
#define BinkSoundUseMiles(hdigdriver) BinkSetSoundSystem(BinkOpenMiles, (uintptr_t)(hdigdriver))
#define BinkSoundUseDirectSound(lpDS) BinkSetSoundSystem(BinkOpenDirectSound, (uintptr_t)(lpDS))

#endif

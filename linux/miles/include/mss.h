// The part of the Miles Sound System 9.3 API the game calls, implemented as a software mixer on one SDL3 audio stream
// (linux/miles/src). Names, signatures and documented behaviour follow RAD's mss.h so the game's source compiles
// unchanged; the handles are opaque and nothing here is laid out for binary compatibility with mss64.dll.
#ifndef PIRATES_LINUX_MSS_H
#define PIRATES_LINUX_MSS_H

#include <stdint.h>

// Shared with the Linux bink.h, which defines the same sets: whichever header comes first wins.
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

#ifndef RAD_UINTA_DEFINED
#define RAD_UINTA_DEFINED
typedef uintptr_t UINTa;
#endif

#ifndef RAD_SINTA_DEFINED
#define RAD_SINTA_DEFINED
typedef intptr_t SINTa;
#endif

#ifndef RAD_C8_DEFINED
#define RAD_C8_DEFINED
typedef char C8;
#endif

#define AILCALL
#define AILCALLBACK
#ifdef __cplusplus
#define DXDEC extern "C"
#else
#define DXDEC extern
#endif

#define MSS_VERSION "9.3-linux"
#define MSS_MAJOR_VERSION 9

typedef struct _DIG_DRIVER* HDIGDRIVER;
typedef struct _SAMPLE* HSAMPLE;
typedef struct _STREAM* HSTREAM;
typedef UINTa HPROVIDER;

// There is no DirectSound object; the game hands the digital driver to Bink through this type, and linux/bink
// plays the movie's sound as a voice of that driver's mixer (src/miles_pcm.h).
typedef void* AILLPDIRECTSOUND;
typedef void* AILLPDIRECTSOUNDBUFFER;

typedef void (AILCALLBACK* AILSAMPLECB)(HSAMPLE sample);
typedef void (AILCALLBACK* AILSTREAMCB)(HSTREAM stream);
typedef void* (AILCALLBACK* AILMEMALLOCCB)(UINTa size);
typedef void (AILCALLBACK* AILMEMFREECB)(void* block);

typedef struct _MSSVECTOR3D {
    F32 x;
    F32 y;
    F32 z;
} MSSVECTOR3D;

// AIL_sample_status / AIL_stream_status.
#define SMP_FREE 0x0001     // not allocated
#define SMP_DONE 0x0002     // played to its end, ended, or initialised and never started
#define SMP_PLAYING 0x0004
#define SMP_STOPPED 0x0008  // stopped by AIL_stop_sample / AIL_pause_stream; resumes where it was
#define SMP_PLAYINGBUTRELEASED 0x0010

// AIL_init_sample formats.
#define DIG_F_16BITS_MASK 1
#define DIG_F_STEREO_MASK 2
#define DIG_F_ADPCM_MASK 4
#define DIG_F_MONO_8 0
#define DIG_F_MONO_16 (DIG_F_16BITS_MASK)
#define DIG_F_STEREO_8 (DIG_F_STEREO_MASK)
#define DIG_F_STEREO_16 (DIG_F_STEREO_MASK | DIG_F_16BITS_MASK)
#define DIG_F_ADPCM_MONO_16 (DIG_F_ADPCM_MASK | DIG_F_16BITS_MASK)
#define DIG_F_ADPCM_STEREO_16 (DIG_F_ADPCM_MASK | DIG_F_16BITS_MASK | DIG_F_STEREO_MASK)

// AIL_set_preference numbers. They are stored and returned; the mixer here reads none of them.
#define DIG_MIXER_CHANNELS 3
#define DIG_ENABLE_RESAMPLE_FILTER 4
#define DIG_RESAMPLING_TOLERANCE 5
#define DIG_DS_FRAGMENT_SIZE 6
#define DIG_DS_FRAGMENT_CNT 7
#define DIG_DS_MIX_FRAGMENT_CNT 8
#define DIG_LEVEL_RAMP_SAMPLES 9
#define DIG_MAX_PREDELAY_MS 10
#define DIG_3D_MUTE_AT_MAX 11

// AILSOUNDINFO::format.
#ifndef WAVE_FORMAT_PCM
#define WAVE_FORMAT_PCM 1
#endif

typedef struct _AILSOUNDINFO {
    S32 format;           // the .wav's format tag
    void const* data_ptr; // the sample data inside the image
    U32 data_len;         // bytes
    U32 rate;
    S32 bits;
    S32 channels;
    U32 channel_mask;
    U32 samples;          // sample frames
    U32 block_size;
    void const* initial_ptr;
} AILSOUNDINFO;

// Startup and settings.
DXDEC S32 AILCALL AIL_startup(void);
DXDEC void AILCALL AIL_shutdown(void);
DXDEC SINTa AILCALL AIL_set_preference(U32 number, SINTa value);
DXDEC char* AILCALL AIL_set_redist_directory(char const* dir);
DXDEC AILMEMALLOCCB AILCALL AIL_mem_use_malloc(AILMEMALLOCCB fn);
DXDEC AILMEMFREECB AILCALL AIL_mem_use_free(AILMEMFREECB fn);

// The digital driver: one output, always mixed in stereo at the given rate.
DXDEC HDIGDRIVER AILCALL AIL_open_digital_driver(U32 frequency, S32 bits, S32 channel, U32 flags);
DXDEC void AILCALL AIL_close_digital_driver(HDIGDRIVER dig);
DXDEC S32 AILCALL AIL_digital_latency(HDIGDRIVER dig);
DXDEC void AILCALL AIL_set_speaker_configuration(HDIGDRIVER dig, MSSVECTOR3D* array, S32 n_channels,
                                                 F32 falloff_power);

// Samples: voices that play a sound file image held in the caller's memory.
DXDEC HSAMPLE AILCALL AIL_allocate_sample_handle(HDIGDRIVER dig);
DXDEC void AILCALL AIL_release_sample_handle(HSAMPLE S);
DXDEC S32 AILCALL AIL_init_sample(HSAMPLE S, S32 format);
DXDEC S32 AILCALL AIL_set_sample_file(HSAMPLE S, void const* file_image, S32 block);
DXDEC S32 AILCALL AIL_set_named_sample_file(HSAMPLE S, C8 const* file_type_suffix, void const* file_image,
                                            U32 file_size, S32 block);
DXDEC void AILCALL AIL_start_sample(HSAMPLE S);
DXDEC void AILCALL AIL_stop_sample(HSAMPLE S);
DXDEC void AILCALL AIL_resume_sample(HSAMPLE S);
DXDEC void AILCALL AIL_end_sample(HSAMPLE S);
DXDEC U32 AILCALL AIL_sample_status(HSAMPLE S);
DXDEC void AILCALL AIL_set_sample_volume_pan(HSAMPLE S, F32 volume, F32 pan);
DXDEC void AILCALL AIL_sample_volume_pan(HSAMPLE S, F32* volume, F32* pan);
DXDEC void AILCALL AIL_set_sample_playback_rate(HSAMPLE S, S32 playback_rate);
DXDEC S32 AILCALL AIL_sample_playback_rate(HSAMPLE S);
DXDEC void AILCALL AIL_set_sample_loop_count(HSAMPLE S, S32 loop_count);
DXDEC S32 AILCALL AIL_sample_loop_count(HSAMPLE S);
DXDEC void AILCALL AIL_set_sample_position(HSAMPLE S, U32 pos);
DXDEC U32 AILCALL AIL_sample_position(HSAMPLE S);
DXDEC void AILCALL AIL_sample_ms_position(HSAMPLE S, S32* total_milliseconds, S32* current_milliseconds);
DXDEC AILSAMPLECB AILCALL AIL_register_EOS_callback(HSAMPLE S, AILSAMPLECB EOS);
DXDEC S32 AILCALL AIL_WAV_info(void const* WAV_image, AILSOUNDINFO* info);

// Streams: voices that play a sound file from disk, decoded as it plays.
DXDEC HSTREAM AILCALL AIL_open_stream(HDIGDRIVER dig, char const* filename, S32 stream_mem);
DXDEC void AILCALL AIL_close_stream(HSTREAM stream);
DXDEC HSAMPLE AILCALL AIL_stream_sample_handle(HSTREAM stream);
DXDEC S32 AILCALL AIL_service_stream(HSTREAM stream, S32 fillup);
DXDEC void AILCALL AIL_start_stream(HSTREAM stream);
DXDEC void AILCALL AIL_pause_stream(HSTREAM stream, S32 onoff);
DXDEC S32 AILCALL AIL_stream_status(HSTREAM stream);
DXDEC void AILCALL AIL_set_stream_loop_count(HSTREAM stream, S32 count);
DXDEC S32 AILCALL AIL_stream_loop_count(HSTREAM stream);
DXDEC void AILCALL AIL_set_stream_ms_position(HSTREAM S, S32 milliseconds);
DXDEC void AILCALL AIL_stream_ms_position(HSTREAM S, S32* total_milliseconds, S32* current_milliseconds);

// 3D: a sample becomes positional when it is given a position, and stays so until it is next initialised.
DXDEC void AILCALL AIL_set_3D_distance_factor(HDIGDRIVER dig, F32 factor);
DXDEC void AILCALL AIL_set_3D_rolloff_factor(HDIGDRIVER dig, F32 factor);
DXDEC void AILCALL AIL_set_3D_doppler_factor(HDIGDRIVER dig, F32 factor);
DXDEC void AILCALL AIL_set_listener_3D_position(HDIGDRIVER dig, F32 X, F32 Y, F32 Z);
DXDEC void AILCALL AIL_set_listener_3D_orientation(HDIGDRIVER dig, F32 X_face, F32 Y_face, F32 Z_face, F32 X_up,
                                                   F32 Y_up, F32 Z_up);
DXDEC void AILCALL AIL_set_sample_3D_position(HSAMPLE obj, F32 X, F32 Y, F32 Z);
DXDEC void AILCALL AIL_set_sample_3D_velocity_vector(HSAMPLE obj, F32 dX_per_ms, F32 dY_per_ms, F32 dZ_per_ms);
DXDEC void AILCALL AIL_set_sample_3D_orientation(HSAMPLE obj, F32 X_face, F32 Y_face, F32 Z_face, F32 X_up,
                                                 F32 Y_up, F32 Z_up);
DXDEC void AILCALL AIL_set_sample_3D_distances(HSAMPLE S, F32 max_dist, F32 min_dist, S32 auto_3D_wet_atten);
DXDEC void AILCALL AIL_set_sample_3D_cone(HSAMPLE S, F32 inner_angle, F32 outer_angle, F32 outer_volume_level);

#endif

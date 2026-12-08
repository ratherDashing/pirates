// A voice of the mixer fed with PCM from outside it: how linux/bink plays a movie's sound through the game's one
// audio stream (the Windows game's BinkSoundUseMiles). Not part of mss.h: the game never calls these.
//
// Plain C types only: linux/bink is compiled without the Windows compatibility headers and flags that linux/miles
// is compiled with.
//
// The caller decodes on its own thread and writes ahead of time; the mixer thread only copies out of the queue, so
// nothing slow ever runs under the mixer's lock. When the queue is empty the voice is silent until more is written.
#ifndef PIRATES_LINUX_MILES_PCM_H
#define PIRATES_LINUX_MILES_PCM_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MilesPcmVoice MilesPcmVoice;

// -> a voice of the digital driver (an HDIGDRIVER), or NULL when that is not the driver open at the moment.
// *rate is the mixer's: the frames written must be interleaved stereo floats at that rate.
// The voice only queues what is written until MilesPcmStart. If the driver is closed first the voice goes silent;
// it still has to be closed.
MilesPcmVoice* MilesPcmOpen(void* digitalDriver, int* rate);
void MilesPcmClose(MilesPcmVoice* voice);
// From now on the mixer plays what is queued.
void MilesPcmStart(MilesPcmVoice* voice);
// Adds frames to the end of the queue. The queue never holds more than maxQueuedFrames: the oldest are dropped,
// which is what brings the sound back when the mixer has fallen behind the writer's clock.
void MilesPcmWrite(MilesPcmVoice* voice, const float* stereoFrames, int frames, int maxQueuedFrames);
// Frames written and not yet mixed (nor dropped).
int MilesPcmQueuedFrames(MilesPcmVoice* voice);
// Linear: 1 is the level of the frames as written.
void MilesPcmSetGain(MilesPcmVoice* voice, float gain);

#ifdef __cplusplus
}
#endif

#endif

// For linux/bink/test only: what the API does not show.
#pragma once
#include "bink.h"

// The sound decoded so far for the movie: sample frames at the mixer's rate, and the largest absolute sample (1.0
// is full scale). -> false when the movie plays no sound (no track, or no Miles driver from BinkSetSoundSystem).
extern "C" bool BinkTestSoundStats(HBINK bnk, uint64_t* sampleFrames, float* peak);
// Where the movie is, in seconds: the sound the mixer has got to, how much is queued in the mixer after that, and
// the clock the picture follows. -> false when the movie plays no sound.
extern "C" bool BinkTestSoundClock(HBINK bnk, double* soundSeconds, double* queuedSeconds, double* clockSeconds);

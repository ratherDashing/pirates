// For linux/bink/test only: what the API does not show.
#pragma once
#include "bink.h"

// The sound decoded so far for the movie: sample frames, and the largest absolute sample (1.0 is full scale).
// -> false when the movie plays no sound (no track, no BinkSetSoundSystem, or no audio device).
extern "C" bool BinkTestSoundStats(HBINK bnk, uint64_t* sampleFrames, float* peak);

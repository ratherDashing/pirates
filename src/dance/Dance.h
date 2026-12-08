#ifndef DANCE_DANCE_H
#define DANCE_DANCE_H

#include "game/GameTypes.h"

// The dance with the governor's daughter in the ballroom of the city's nation (cityIndex), to music in three or four
// beats to the bar: she shows each step a beat ahead, the player dances it on the keypad. beauty is the daughter's
// (eBeauty). With bNotTrainer FALSE it is the developer's practice: menus ask for the difficulty (also used as the
// beauty) and the ballroom (used as the city index, whose nation it sets). Returns the score, -1 when the practice
// menu was cancelled; below DANCE_PASS_SCORE the dance failed.
int Dance(int beauty, BOOL bNotTrainer, int cityIndex);

#ifdef PIRATES_MODERN
// Config.ini's [Modern] DanceAudioOffset: with FIX_DanceHeardBeat, how much later than Miles's own mixing latency the
// music is heard (the Windows audio path, a TV, Bluetooth headphones), in ms; the dance judges that much later.
const int DANCE_AUDIO_OFFSET_MIN = -100;
const int DANCE_AUDIO_OFFSET_MAX = 500;
extern int g_danceAudioOffsetMs;
// Config.ini's [Modern] DanceLeniency (0..DANCE_LENIENCY_MAX; 0, the default, is the original's dance): more time for
// the keys, for a player whose picture or sound arrives late (a TV, Bluetooth). Each level judges the step a quarter
// of a beat later (the original judges it a beat into the bar: 1.25 and 1.5 beats) and widens the flourish's two
// windows round the downbeat by half (x1.5 and x2), a beat at most. The scoring, the music, the steps asked for and
// the daughter are the original's. Options-page label "Dance timing": "Original", "Relaxed", "Very relaxed".
enum {
    DANCE_LENIENCY_OFF = 0,
    DANCE_LENIENCY_RELAXED = 1,
    DANCE_LENIENCY_VERY_RELAXED = 2,
    DANCE_LENIENCY_MAX = DANCE_LENIENCY_VERY_RELAXED,
};
extern int g_danceLeniency;
#endif

#endif

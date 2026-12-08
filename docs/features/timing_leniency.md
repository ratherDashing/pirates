# Timing leniency for the dance and the duel (2026-12-08)

The owner plays on a Steam Deck, often on a TV or with Bluetooth sound: the picture and the sound arrive 100 to 150 ms
late, and the two minigames that are won on timing get harder for a reason that is not the player's. Two opt-in
settings, **off by default; off is the original's code path, value for value** (each site is
`window = original; if (level) window = scaled`, under `PIRATES_MODERN`).

| Global (int) | Config.ini `[Modern]` | 0 (default) | 1 | 2 |
| --- | --- | --- | --- | --- |
| `g_danceLeniency` (dance/Dance.h) | `DanceLeniency` | Original | Relaxed | Very relaxed |
| `g_duelLeniency` (duel/Duel.h) | `DuelLeniency` | Original | Relaxed | Very relaxed |

Out-of-range values are clamped where they are read. Neither is a `[Fixes]` key (they fix nothing) nor a
`[Challenge]` one (they make the game easier): they sit with `DanceAudioOffset` and `DuelChordTime`.

## The dance

How a step is judged (dance/Dance.cpp; times are in the step's animation, 2000 ms a bar in 3/4 and 2700 ms in 4/4,
so a beat is 666 / 675 of them whatever the music's tempo; the 12 tracks' beats are 356 to 536 ms of music):

- The last step key pressed is the player's answer. It is **cleared at the bar's third beat** and **judged one beat
  into the next bar**: the right key anywhere from a beat (3/4) or two (4/4) before the downbeat to a beat after it
  is a step made, anything else a miss (score cut by a quarter to a half, the daughter displeased).
- The right key within `(10 - difficulty) * 20` ms after the downbeat, or (FIX_DanceSymmetricFlourish; the original:
  `(5 - difficulty) * 20`) as close before it, is a **flourish**: double score, a heart, the streak. 200 ms at
  Apprentice down to 120 at Swashbuckler: 146 to 63 ms of music. This is the window latency eats.

So there is no perfect / good / miss ladder: there is flourish / step / miss, and the step's window is already two
beats wide. What a level changes:

- **The flourish's two windows are half as wide again a level** (x1.5, x2), capped at one beat so that the window
  after the downbeat still ends before the step is judged and the one before it starts after the key was cleared
  (the cap is never reached with the shipped numbers: 400 of 666 at most).
- **The step is judged a quarter of a beat later a level** (1.25 and 1.5 beats into the bar instead of 1), still
  ahead of the third beat where the key is cleared, so no key can count for two bars. The early side is left alone:
  it is a whole beat already and the daughter only cues the step a little after the beat before that.
- Not changed: the score for a step, a flourish and a miss, the streaks and hearts, the patterns, the music and its
  clock (`DanceAudioOffset` still moves the judging to the heard beat: set that first, it costs nothing), the
  daughter's cues and reactions (a miss is shown when it is judged, so up to half a beat later), the forgiveness of
  the dancing shoes and of a delighted daughter.

## The duel

What is timing in the duel (duel/Duel.cpp): the fighters' animations run at speeds set by their levels, the
difficulty (the opponent's level is his own plus the difficulty), age, items and weapons. A lunge is decided at its
moment of contact, against what the other fighter is doing then:

- **The answer must be under way**: jump against a slash, duck against a chop, parry against a thrust (on Apprentice
  a parry against anything), dodge or swing, counts only when its own animation is between a sixth and four fifths
  of its length. An answer pressed too late (less than a sixth in: 116 ms of the 699 ms parry, 140 ms of play at
  the usual speed) is a blow landed. Too early does not happen in practice: the duck and the jump slow to
  a third and the parry holds at a quarter while the lunge comes.
- Above Apprentice, a parry of a chop or slash is the block (driven back a step instead of hit) when it is further
  in than a random point of its first quarter; and a jump or duck that starts before a random point of the lunge's
  first third turns into the riposte.

The choice was between slowing the opponent's lunges (what the easiest level does through his level) and widening
the input tests. Slowing changes how the duel looks and how often he attacks, at every moment; the input tests
change nothing unless an answer was late. So a level changes only the tests of the player's answer to the opponent's
lunge:

- **The sixth is halved on level 1 and dropped on level 2** (the parry counts from 58 ms in, then as soon as it is
  under way, instead of from 116). The parry runs about 26 ms of animation a 31.25 ms tick, so that is about 70 and
  140 ms more to react: level 2 is what a 100 to 150 ms display delay takes away.
- The block's random point gets the same (halved, dropped: on level 2 a parry under way always blocks), and the
  riposte's random point is half as far again a level (x1.5, x2 of the lunge's first third).
- Not changed: every speed, the opponent's choices and his own answers to the player's lunges (still a sixth), what
  a blow does to the front and the advantage, the four-fifths end of the window, `DuelChordTime`.

## Remarks

`/R1:Dance` logs each step key (its time in the bar, the flourish windows in force) and each step as it is judged;
`/R1:Duel` each move as it starts and each contact (the other fighter's animation time, the answer window in force,
the outcome). On Linux the `/R` switches are only read from Config.ini's `Remarks` key (the command line is not set
yet when the groups register).

#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

typedef enum { GB_WAKE_TOUCH=0, GB_WAKE_HI=1, GB_WAKE_XIAOZHI=2, GB_WAKE_LOCAL=4 } gb_wake_t;

bool gb_apply_wake(gb_wake_t *wake, const char *mode, const char *name, unsigned loaded);
void gb_stereo(int16_t *out, const int16_t *in, size_t count);
// Start at zero for each generation. Feed every listening and playback frame.
// Only a new speech onset during playback can interrupt it, once per utterance.
bool gb_barge_in(unsigned *streak, bool playing, bool vad_speech);
const uint8_t *gb_srmodels(const uint8_t *partition, size_t size);

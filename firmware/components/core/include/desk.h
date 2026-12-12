#pragma once
#include "controls.h"

// The two volume buttons also select local desk functions; the Boot button
// stays independent so a chord cannot initiate a call.
typedef struct {
    uint32_t boot_at, key_at;
    bool boot, chord;
    unsigned keys;
} gb_keys_t;
gb_gesture_t gb_buttons(gb_keys_t *k, uint32_t now, bool boot, bool plus, bool minus, bool *setup);
int gb_volume_step(int volume, int direction);
int16_t gb_mic_sample(int32_t sample);
int32_t gb_speaker_sample(int16_t sample, int volume);
unsigned gb_desk_level(int requested);

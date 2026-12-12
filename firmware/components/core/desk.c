#include "desk.h"
#include <limits.h>

gb_gesture_t gb_buttons(gb_keys_t *k, uint32_t now, bool boot, bool plus, bool minus, bool *setup)
{
    if (boot && !k->boot) k->boot_at = now;
    uint32_t boot_ms = now - k->boot_at;
    *setup = boot && boot_ms >= 3500;
    bool toggle = k->boot && !boot && boot_ms >= 40 && boot_ms < 3500;
    k->boot = boot;
    unsigned keys = (unsigned)plus | ((unsigned)minus << 1);
    if (boot || toggle) {
        k->keys = 0;
        k->chord = false;
        return toggle ? GB_TOGGLE_CHAT : GB_IGNORE;
    }
    if (keys == 3 && !k->chord) {
        k->key_at = now;
        k->chord = true;
    }
    if (keys) {
        if (!k->keys) k->key_at = now;
        if (!k->chord || keys == 3) k->keys = keys;
        return GB_IGNORE;
    }
    unsigned held = k->keys;
    uint32_t ms = now - k->key_at;
    k->keys = 0;
    k->chord = false;
    if (held == 3) return ms >= 5000 ? GB_FORGET : ms >= 1500 ? GB_LEARN : GB_IGNORE;
    if (!held || ms < 40) return GB_IGNORE;
    if (ms >= 1200) return held == 1 ? GB_NEXT_SKIN : GB_TOGGLE_INFO;
    return held == 1 ? GB_LOUDER : GB_QUIETER;
}

int gb_volume_step(int volume, int direction)
{
    volume += direction > 0 ? 10 : -10;
    return volume < 0 ? 0 : volume > 100 ? 100 : volume;
}

int16_t gb_mic_sample(int32_t sample)
{
    int32_t pcm = sample / 4096;
    return pcm > INT16_MAX ? INT16_MAX : pcm < INT16_MIN ? INT16_MIN : (int16_t)pcm;
}

int32_t gb_speaker_sample(int16_t sample, int volume)
{
    if (volume < 1 || volume > 100) return 0;
    int32_t q16 = (int32_t)((int64_t)volume * volume * 65536 / 10000);
    return sample * q16;
}

// A desk clock stays readable even when the remote brightness tool requests zero.
unsigned gb_desk_level(int requested)
{
    return requested < 5 ? 5 : requested > 100 ? 100 : (unsigned)requested;
}

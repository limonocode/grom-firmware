#include "voice.h"
#include <string.h>

bool gb_apply_wake(gb_wake_t *wake, const char *mode, const char *name, unsigned loaded)
{
    if (!mode) return false;
    if (!strcmp(mode, "touch_only")) {
        *wake = GB_WAKE_TOUCH;
        return true;
    }
    if (strcmp(mode, "preset") || !name) return false;
    gb_wake_t requested;
    if (!strcmp(name, "wn9_hiesp")) requested = GB_WAKE_HI;
    else if (!strcmp(name, "wn9_nihaoxiaozhi_tts")) requested = GB_WAKE_XIAOZHI;
    else if (!strcmp(name, "local_template_v1")) requested = GB_WAKE_LOCAL;
    else return false;
    if (!(loaded & requested)) return false;
    *wake = requested;
    return true;
}

void gb_stereo(int16_t *out, const int16_t *in, size_t count)
{
    for (size_t i = 0; i < count; ++i) out[2*i] = out[2*i+1] = in[i];
}

bool gb_barge_in(unsigned *streak, bool playing, bool vad_speech)
{
    enum { ARMED, ONSET, WAIT_FOR_SILENCE };
    if (!vad_speech) *streak = ARMED;
    else if (!playing) *streak = WAIT_FOR_SILENCE;
    else if (*streak == ARMED) *streak = ONSET;
    else if (*streak == ONSET) {
        *streak = WAIT_FOR_SILENCE;
        return true;
    }
    return false;
}

static uint32_t le32(const uint8_t *p)
{
    return p[0] | p[1]<<8 | p[2]<<16 | (uint32_t)p[3]<<24;
}

// Validate the variable-length model table before passing its pointer to
// ESP-SR, whose srmodel_load() does not take a length.
static bool valid_models(const uint8_t *m, size_t size)
{
    if (size < 4) return false;
    uint32_t count = le32(m);
    if (!count || count > 32) return false;
    size_t cursor = 4;
    for (uint32_t i=0; i<count; ++i) {
        if (size-cursor < 36 || !memchr(m+cursor, 0, 32)) return false;
        uint32_t files = le32(m+cursor+32);
        if (!files || files > 128) return false;
        cursor += 36;
        for (uint32_t j=0; j<files; ++j) {
            if (size-cursor < 40 || !memchr(m+cursor, 0, 32)) return false;
            uint32_t offset = le32(m+cursor+32), len = le32(m+cursor+36);
            if (offset > size || len > size-offset) return false;
            cursor += 40;
        }
    }
    return true;
}

const uint8_t *gb_srmodels(const uint8_t *p, size_t size)
{
    if (!p || size < 12) return NULL;
    uint32_t count = le32(p), sum = le32(p+4), bytes = le32(p+8);
    if (bytes > size-12 || count > bytes/44) return NULL;
    uint16_t check = 0;
    for (size_t i = 0; i < bytes; ++i) check += p[12+i];
    if (check != sum) return NULL;
    size_t base = 12 + count*44;
    for (uint32_t i = 0; i < count; ++i) {
        const uint8_t *item = p+12+i*44;
        if (memcmp(item, "srmodels.bin", 13)) continue;
        size_t len = le32(item+32), off = le32(item+36);
        size_t remaining = bytes - count*44;
        if (off > remaining || remaining-off < 2 || len > remaining-off-2) return NULL;
        const uint8_t *data = p+base+off;
        if (memcmp(data, "ZZ", 2) || !valid_models(data+2, len)) return NULL;
        return data+2;
    }
    return NULL;
}

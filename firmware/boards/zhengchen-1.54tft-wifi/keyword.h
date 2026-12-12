#pragma once
#include <stdbool.h>
#include <stdint.h>

// 20 ms of signed 16 kHz audio per analysis frame. Persist only compact
// spectral contours, never microphone PCM. This is not speaker verification.
enum { KW_BLOCK=320, KW_BANDS=12, KW_STEPS=24, KW_LIMIT=80 };
typedef struct {
    uint8_t frames;
    int8_t contour[KW_STEPS][KW_BANDS];
} kw_pattern_t;
typedef struct {
    unsigned used, trailing, voiced, refractory;
    float floor;
    int8_t bands[KW_LIMIT][KW_BANDS];
} kw_stream_t;
typedef struct { kw_pattern_t example[2]; } kw_pair_t;

bool kw_feed(kw_stream_t *stream, const int16_t *pcm, kw_pattern_t *out);
bool kw_valid(const kw_pattern_t *pattern);
int kw_distance(const kw_pattern_t *a, const kw_pattern_t *b);
bool kw_matches(const kw_pair_t *pair, const kw_pattern_t *pattern);

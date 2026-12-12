#pragma once
#include <stdbool.h>
#include <stdint.h>

#define GB_CAPTION_BYTES 1024
#define GB_HOLD_MS 5000

typedef struct {
    char user[GB_CAPTION_BYTES+1];
    char assistant[GB_CAPTION_BYTES+1];
    uint32_t turn, stopped;
    bool holding, closed;
} gb_captions_t;

typedef struct {
    char row[3][16*4+1];
    int count;
} gb_lines_t;

// A full revision replaces one role's text. A new turn clears both roles.
bool gb_caption(gb_captions_t *text,uint32_t turn,bool assistant,const char *revision);
void gb_caption_clear(gb_captions_t *text);
void gb_caption_stop(gb_captions_t *text,uint32_t now);
bool gb_caption_tick(gb_captions_t *text,uint32_t now);
void gb_wrap(gb_lines_t *lines,const char *text,bool bottom);

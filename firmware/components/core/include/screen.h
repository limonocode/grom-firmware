#pragma once
#include "captions.h"

typedef enum { GB_SKY, GB_WEB2000, GB_WEB3010, GB_SKIN_COUNT } gb_skin_t;
typedef enum { GB_STATUS, GB_RESTING, GB_LISTENING_FACE, GB_SPEAKING_FACE, GB_CONNECTING_FACE, GB_DESK } gb_face_t;
typedef struct {
    char title[48];
    char detail[128];
    int emotion;
    int battery;
    bool charging;
    gb_skin_t skin;
    gb_face_t face;
    uint8_t frame;
    struct {
        unsigned hour, minute, day, month, volume, uptime;
        bool info, pulse;
    } desk;
    gb_captions_t captions;
} gb_screen_t;

const char *gb_skin_name(gb_skin_t skin);
bool gb_skin_parse(const char *name, gb_skin_t *out);
void gb_draw(uint16_t *pixels, const gb_screen_t *screen);

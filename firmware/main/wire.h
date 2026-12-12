#pragma once
#include "voice.h"
#include "ui.h"
#include "screen.h"

#define GB_HELLO "{\"type\":\"hello\",\"version\":1,\"transport\":\"websocket\"," \
    "\"features\":{\"settings\":true,\"skin\":true,\"mcp\":true,\"captions\":true,\"status\":true}," \
    "\"audio_params\":{\"format\":\"opus\",\"sample_rate\":16000,\"channels\":1,\"frame_duration\":60}}"
#define GB_LISTEN_MSG "{\"type\":\"listen\",\"state\":\"start\",\"mode\":\"realtime\"}"
#define GB_STOP "{\"type\":\"listen\",\"state\":\"stop\"}"
#define GB_ABORT "{\"type\":\"abort\",\"reason\":\"user\"}"

typedef struct {
    char token[512];
    char url[256];
    char code[7];
    int zone_minutes;
} gb_access_t;

typedef struct {
    gb_screen_t screen;
    unsigned models;
    gb_wake_t wake;
    int brightness;
    int volume;
    bool (*set_volume)(int volume);
} gb_device_t;

typedef enum { GB_REJECT, GB_BIND, GB_REUSE, GB_READY } gb_activation_t;
typedef enum { GB_NONE, GB_HELLO_OK, GB_TTS_START, GB_TTS_STOP, GB_DISPLAY, GB_CHANGED } gb_event_t;
bool gb_same_origin(const char *ota, const char *ws);
bool gb_ota_url(const char *url);
gb_activation_t gb_access_parse(gb_access_t *out, const char *json);
gb_event_t gb_message(gb_device_t *dev, const char *json, char *reply, size_t capacity);

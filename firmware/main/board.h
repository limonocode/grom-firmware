#pragma once
#include "esp_err.h"
#include "wire.h"
#include "controls.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

uint32_t now_ms(void);
esp_err_t panel_init(void);
void panel_draw(const gb_screen_t *screen);
void panel_brightness(int percent);
gb_gesture_t read_controls(bool *boot_held);
void power_tick(void);
void power_playback_block(void);
void manual_standby(bool audio_live);

typedef enum { MIC_PACKET, MIC_WAKE, MIC_SPEECH, MIC_INTERRUPT } mic_kind_t;
typedef struct {
    mic_kind_t kind;
    uint32_t generation;
    size_t size;
    uint8_t bytes[1280];
} mic_event_t;

QueueHandle_t audio_queue(StaticQueue_t *queue);
esp_err_t audio_init(gb_device_t *dev, QueueHandle_t events);
void audio_update(const gb_call_t *call, gb_wake_t wake);
bool audio_volume(int volume);
void audio_play(const uint8_t *bytes, size_t count, uint32_t generation);

typedef struct {
    char ssid[33];
    char password[65];
    char ota[192];
} gb_network_t;
esp_err_t wifi_setup(gb_network_t *net, bool reset);
bool wifi_up(void);
bool request_access(const gb_network_t *net, gb_access_t *access, gb_screen_t *screen, void (*pair_tick)(void));
extern char gb_device_id[18], gb_client_id[33];
bool ensure_wifi(void (*tick)(void));
const char *wifi_status(void);
const char *server_status(void);
void request_setup(void);
bool save_preferences(gb_wake_t wake, gb_skin_t skin);
void restore_preferences(gb_device_t *dev, bool audio_ready);

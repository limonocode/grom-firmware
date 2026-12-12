#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool first;
    uint32_t last;
} gb_touch_t;
typedef enum { GB_IGNORE, GB_WAKE_SCREEN, GB_TOGGLE_CHAT, GB_NEXT_SKIN, GB_STANDBY,
               GB_LEARN, GB_FORGET, GB_TOGGLE_INFO, GB_LOUDER, GB_QUIETER } gb_gesture_t;
gb_gesture_t gb_tap(gb_touch_t *touch, uint32_t now_ms);
gb_gesture_t gb_release(gb_touch_t *touch, uint32_t now_ms, uint32_t duration_ms);
int gb_charge(int adc);

typedef enum { GB_IDLE, GB_LISTEN, GB_PLAY } gb_phase_t;
typedef struct {
    gb_phase_t phase;
    uint32_t generation;
} gb_call_t;
typedef enum { GB_OPEN, GB_CLOSE, GB_INTERRUPT } gb_intent_t;
gb_intent_t gb_toggle(gb_call_t *call);
void gb_disconnect(gb_call_t *call);
bool gb_speaking(gb_call_t *call);
bool gb_accept_audio(const gb_call_t *call, uint32_t generation);
void gb_end_delivery(gb_call_t *call);

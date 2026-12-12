#include "controls.h"

gb_gesture_t gb_tap(gb_touch_t *touch, uint32_t now)
{
    uint32_t gap = now - touch->last;
    if (touch->first && gap < 45) return GB_IGNORE;
    touch->last = now;
    touch->first = !touch->first || gap > 400;
    return touch->first ? GB_WAKE_SCREEN : GB_TOGGLE_CHAT;
}

gb_gesture_t gb_release(gb_touch_t *touch, uint32_t now, uint32_t duration)
{
    if (duration<=500) return gb_tap(touch,now);
    touch->first=false;
    if (duration>=5000) return GB_STANDBY;
    return duration>=1200 ? GB_NEXT_SKIN : GB_IGNORE;
}

int gb_charge(int adc)
{
    // Provisional raw ADC curve from the SpotPear 1.28 BOX profile.
    static const int points[] = {1980, 2081, 2163, 2250, 2340, 2480};
    if (adc < 0 || adc > 4095) return -1;
    if (adc <= points[0]) return 0;
    for (int i = 0; i < 5; i++) {
        if (adc < points[i+1]) {
            return 20*i + 20*(adc-points[i])/(points[i+1]-points[i]);
        }
    }
    return 100;
}

void gb_disconnect(gb_call_t *call)
{
    call->generation++;
    call->phase = GB_IDLE;
}

gb_intent_t gb_toggle(gb_call_t *call)
{
    gb_phase_t before = call->phase;
    call->generation++;
    call->phase = before == GB_LISTEN ? GB_IDLE : GB_LISTEN;
    if (before == GB_PLAY) return GB_INTERRUPT;
    return before == GB_LISTEN ? GB_CLOSE : GB_OPEN;
}

bool gb_speaking(gb_call_t *call)
{
    if (call->phase == GB_IDLE) return false;
    call->phase = GB_PLAY;
    return true;
}

bool gb_accept_audio(const gb_call_t *call, uint32_t generation)
{
    return call->phase != GB_IDLE && generation == call->generation;
}

void gb_end_delivery(gb_call_t *call)
{
    if (call->phase == GB_PLAY) call->phase = GB_LISTEN;
}

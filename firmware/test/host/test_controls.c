#include "check.h"
#include "controls.h"

int main(void)
{
    gb_touch_t pad = {0};
    CHECK(gb_tap(&pad, 0) == GB_WAKE_SCREEN);
    CHECK(gb_tap(&pad, 22) == GB_IGNORE);
    CHECK(gb_tap(&pad, 400) == GB_TOGGLE_CHAT);
    CHECK(gb_tap(&pad, 650) == GB_WAKE_SCREEN);
    CHECK(gb_tap(&pad, 1051) == GB_WAKE_SCREEN);
    CHECK(gb_tap(&pad, UINT32_MAX-45) == GB_WAKE_SCREEN);
    CHECK(gb_tap(&pad, 70) == GB_TOGGLE_CHAT);
    CHECK(gb_release(&pad,2300,1199) == GB_IGNORE);
    CHECK(gb_release(&pad,4700,1200) == GB_NEXT_SKIN);
    CHECK(gb_release(&pad,4820,55) == GB_WAKE_SCREEN);
    CHECK(gb_release(&pad,4970,55) == GB_TOGGLE_CHAT);
    CHECK(gb_release(&pad,15000,4999) == GB_NEXT_SKIN);
    CHECK(gb_release(&pad,22000,5000) == GB_STANDBY);
    CHECK(gb_release(&pad,22550,80) == GB_WAKE_SCREEN);
    CHECK(gb_charge(-1) == -1);
    CHECK(gb_charge(1900) == 0);
    CHECK(gb_charge(2081) == 20);
    CHECK(gb_charge(2410) == 90);
    CHECK(gb_charge(2700) == 100);
    for (int i = 1; i < 4096; i++) CHECK(gb_charge(i) >= gb_charge(i-1));

    gb_call_t call = {0};
    CHECK(gb_toggle(&call) == GB_OPEN);
    CHECK(gb_toggle(&call) == GB_CLOSE);
    CHECK(!gb_speaking(&call));
    CHECK(gb_toggle(&call) == GB_OPEN);
    CHECK(gb_speaking(&call));
    uint32_t playing = call.generation;
    CHECK(gb_accept_audio(&call, playing));
    CHECK(gb_toggle(&call) == GB_INTERRUPT);
    CHECK(!gb_accept_audio(&call, playing));
    CHECK(gb_speaking(&call));
    CHECK(!gb_accept_audio(&call, playing));
    CHECK(gb_accept_audio(&call, call.generation));
    gb_end_delivery(&call);
    CHECK(gb_accept_audio(&call, call.generation)); // buffered tail
    gb_disconnect(&call);
    CHECK(!gb_accept_audio(&call, call.generation));
    DONE();
}

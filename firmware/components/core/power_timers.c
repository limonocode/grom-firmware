#include "power_timers.h"

gb_power_state_t gb_power_state(unsigned idle_s, bool on_usb, unsigned dim_s, unsigned sleep_s)
{
    if (on_usb) return GB_POWER_ACTIVE;
    if (idle_s >= sleep_s) return GB_POWER_SLEEP;
    if (idle_s >= dim_s) return GB_POWER_DIM;
    return GB_POWER_ACTIVE;
}

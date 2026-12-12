#include "power_timers.h"

gb_power_state_t gb_power_state(unsigned idle_s, bool on_usb, unsigned dim_s, unsigned sleep_s)
{
    if (on_usb) return GB_POWER_ACTIVE;
    if (idle_s >= sleep_s) return GB_POWER_SLEEP;
    if (idle_s >= dim_s) return GB_POWER_DIM;
    return GB_POWER_ACTIVE;
}

// On this revision there is no verified USB-present signal. Only dim the display
// automatically. Leave the recovery controls, the Wi-Fi portal and pairing usable.
unsigned gb_display_level(unsigned requested, unsigned idle_s, gb_usage_t usage)
{
    if (requested > 100) requested = 100;
    if (usage == GB_CODE_SCREEN || idle_s < 60) return requested;
    unsigned cap = usage == GB_CONNECTION_SCREEN ? 12 : 5;
    return requested < cap ? requested : cap;
}

unsigned gb_retry_seconds(unsigned failures)
{
    return failures >= 3 ? 30 : (6U << failures);
}

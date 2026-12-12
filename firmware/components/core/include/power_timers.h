#pragma once
#include <stdbool.h>
typedef enum { GB_POWER_ACTIVE, GB_POWER_DIM, GB_POWER_SLEEP } gb_power_state_t;
/* On battery: dim after dim_s, deep sleep after sleep_s of inactivity. On USB power: always active. */
gb_power_state_t gb_power_state(unsigned idle_s, bool on_usb, unsigned dim_s, unsigned sleep_s);

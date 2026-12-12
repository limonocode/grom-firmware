#pragma once
#include <stdbool.h>
typedef enum { GB_POWER_ACTIVE, GB_POWER_DIM, GB_POWER_SLEEP } gb_power_state_t;
/* On battery: dim after dim_s, deep sleep after sleep_s of inactivity. On USB power: always active. */
gb_power_state_t gb_power_state(unsigned idle_s, bool on_usb, unsigned dim_s, unsigned sleep_s);

#define GB_DEFAULT_BRIGHTNESS 40
#define GB_DEFAULT_VOLUME 100
#define GB_TONE_VOLUME 55
#define GB_PWM_DUTY(percent) (1023U * (100U - (percent)) / 100U)

typedef enum { GB_CHAT_SCREEN, GB_CONNECTION_SCREEN, GB_CODE_SCREEN } gb_usage_t;
unsigned gb_display_level(unsigned requested, unsigned idle_s, gb_usage_t usage);
unsigned gb_retry_seconds(unsigned failures);

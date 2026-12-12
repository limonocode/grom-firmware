#include "check.h"
#include "power_timers.h"

int main(void)
{
    CHECK(gb_power_state(10, false, 60, 290) == GB_POWER_ACTIVE);
    CHECK(gb_power_state(60, false, 60, 290) == GB_POWER_DIM);
    CHECK(gb_power_state(290, false, 60, 290) == GB_POWER_SLEEP);
    CHECK(gb_power_state(1000, true, 60, 290) == GB_POWER_ACTIVE);
    CHECK(GB_DEFAULT_BRIGHTNESS == 40 && GB_DEFAULT_VOLUME == 100);
    CHECK(GB_TONE_VOLUME == 55);
    CHECK(GB_PWM_DUTY(40) == 613 && GB_PWM_DUTY(0) == 1023);
    CHECK(gb_display_level(40,59,GB_CHAT_SCREEN)==40);
    CHECK(gb_display_level(40,60,GB_CHAT_SCREEN)==5);
    CHECK(gb_display_level(40,290,GB_CHAT_SCREEN)==5);
    CHECK(gb_display_level(40,60,GB_CONNECTION_SCREEN)==12);
    CHECK(gb_display_level(40,3600,GB_CONNECTION_SCREEN)==12);
    CHECK(gb_display_level(40,3600,GB_CODE_SCREEN)==40);
    CHECK(gb_display_level(1,3600,GB_CHAT_SCREEN)==1);
    CHECK(gb_display_level(40,0,GB_CHAT_SCREEN)==40);
    CHECK(gb_retry_seconds(0)==6 && gb_retry_seconds(1)==12);
    CHECK(gb_retry_seconds(2)==24 && gb_retry_seconds(3)==30);
    CHECK(gb_retry_seconds(1000)==30);
    DONE();
}

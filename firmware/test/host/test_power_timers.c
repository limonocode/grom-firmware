#include "check.h"
#include "power_timers.h"

int main(void)
{
    CHECK(gb_power_state(10, false, 60, 290) == GB_POWER_ACTIVE);
    CHECK(gb_power_state(60, false, 60, 290) == GB_POWER_DIM);
    CHECK(gb_power_state(290, false, 60, 290) == GB_POWER_SLEEP);
    CHECK(gb_power_state(1000, true, 60, 290) == GB_POWER_ACTIVE);
    DONE();
}

#include "check.h"
#include "silence_guard.h"

int main(void)
{
    gb_silence_guard_t g;
    gb_silence_guard_init(&g, 90000, 0);
    CHECK(!gb_silence_guard_expired(&g, 89999));
    CHECK(gb_silence_guard_expired(&g, 90000));
    gb_silence_guard_voice(&g, 100000);
    CHECK(!gb_silence_guard_expired(&g, 150000));
    gb_silence_guard_init(&g, 1000, 0xFFFFFF00u); /* timer wrap */
    CHECK(!gb_silence_guard_expired(&g, 0x00000100u));
    CHECK(gb_silence_guard_expired(&g, 0x00000300u));
    DONE();
}

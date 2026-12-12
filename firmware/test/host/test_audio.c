#include "check.h"
#include "voice.h"
#include <string.h>

static void check_barge_in(void)
{
    unsigned streak=0;
    // Speech that started during listening can span the start of playback.
    CHECK(!gb_barge_in(&streak, false, true));
    CHECK(!gb_barge_in(&streak, false, true));
    for (int i=0; i<3; ++i) CHECK(!gb_barge_in(&streak, true, true));
    CHECK(!gb_barge_in(&streak, true, false));
    CHECK(!gb_barge_in(&streak, true, true));
    CHECK(gb_barge_in(&streak, true, true));

    // A held voice triggers once. Silence allows another interruption.
    for (int i=0; i<10; ++i) CHECK(!gb_barge_in(&streak, true, true));
    CHECK(!gb_barge_in(&streak, true, false));
    CHECK(!gb_barge_in(&streak, true, true));
    CHECK(gb_barge_in(&streak, true, true));

    // Playback that follows silence accepts two new consecutive speech frames.
    CHECK(!gb_barge_in(&streak, false, true));
    CHECK(!gb_barge_in(&streak, false, false));
    CHECK(!gb_barge_in(&streak, true, true));
    CHECK(gb_barge_in(&streak, true, true));

    // A fresh generation may already be playing. A single spike is ignored.
    streak=0;
    CHECK(!gb_barge_in(&streak, true, true));
    CHECK(gb_barge_in(&streak, true, true));
    for (int i=0; i<10; ++i) CHECK(!gb_barge_in(&streak, true, false));
    CHECK(!gb_barge_in(&streak, true, true));
    CHECK(!gb_barge_in(&streak, true, false));
    CHECK(!gb_barge_in(&streak, true, true));
    CHECK(gb_barge_in(&streak, true, true));
}

int main(void)
{
    gb_wake_t wake = GB_WAKE_TOUCH;
    CHECK(gb_apply_wake(&wake, "preset", "wn9_nihaoxiaozhi_tts", GB_WAKE_XIAOZHI));
    CHECK(wake == GB_WAKE_XIAOZHI);
    CHECK(!gb_apply_wake(&wake, "preset", "wn9_hiesp", GB_WAKE_XIAOZHI));
    CHECK(!gb_apply_wake(&wake, "custom", "mn7_en", GB_WAKE_XIAOZHI));
    CHECK(wake == GB_WAKE_XIAOZHI);
    CHECK(gb_apply_wake(&wake, "touch_only", NULL, 0));
    CHECK(!wake);

    int16_t mono[] = {7, -192, 32767};
    int16_t stereo[6];
    gb_stereo(stereo, mono, 3);
    CHECK(stereo[2] == -192 && stereo[3] == -192 && stereo[5] == 32767);
    check_barge_in();

    uint8_t assets[144] = {1};
    assets[8] = sizeof(assets)-12;
    memcpy(assets+12, "srmodels.bin", 13);
    assets[44]=86;
    memcpy(assets+56, "ZZ", 2);
    uint8_t *m = assets+58;
    m[0]=1;
    memcpy(m+4, "wn9_hiesp", 10);
    m[36]=1;
    memcpy(m+40, "data", 5);
    m[72]=80;
    m[76]=6;
    unsigned checksum=0;
    for (int i=12; i<144; i++) checksum+=assets[i];
    assets[4]=checksum; assets[5]=checksum>>8;
    CHECK(gb_srmodels(assets, sizeof(assets)) == m);
    CHECK(!gb_srmodels(assets, 126));
    m[76]=7;
    assets[4]++;
    CHECK(!gb_srmodels(assets, 144));
    DONE();
}

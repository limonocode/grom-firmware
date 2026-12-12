#include <string.h>
#include "check.h"
#include "screen.h"
#include "ui.h"
#include "emotion_map.h"

static uint16_t frame[240*240];
static uint32_t snapshot(gb_screen_t s)
{
    gb_draw(frame, &s);
    uint32_t hash = 2166136261U;
    for (unsigned i = 0; i < 240*240; ++i) {
        int x = i%240 - 120, y = i/240 - 120;
        if (x*x+y*y >= 120*120) CHECK(frame[i] == 0);
        hash = (hash ^ frame[i]) * 16777619U;
    }
    return hash;
}

int main(void)
{
    gb_screen_t ui = {.title = "hidden status", .battery = 62, .face=GB_LISTENING_FACE};
    uint32_t first_skin[GB_SKIN_COUNT];
    uint32_t images[GB_EMOTION_COUNT];
    CHECK(strstr(gb_setup_page,"lang='" GB_LANGUAGE "'") && strstr(gb_setup_page,GB_PORTAL_TITLE));
    for (int k=0;k<GB_SKIN_COUNT;k++) {
        ui.skin=(gb_skin_t)k;
        for (int i=0;i<GB_EMOTION_COUNT;i++) {
            ui.emotion=i;
            images[i]=snapshot(ui);
            for (int j=0;j<i;j++) CHECK(images[i]!=images[j]);
        }
        first_skin[k]=images[0];
        for (int j=0;j<k;j++) CHECK(first_skin[k]!=first_skin[j]);
        gb_screen_t link = {.skin=ui.skin, .face=GB_CONNECTING_FACE};
        uint32_t waiting=snapshot(link);
        CHECK(waiting!=first_skin[k]);
        strcpy(link.captions.user,"old question");
        strcpy(link.captions.assistant,"old reply");
        CHECK(snapshot(link)==waiting);
        link.face=GB_RESTING;
        CHECK(snapshot(link)!=waiting);
        ui.face=GB_SPEAKING_FACE;
        uint32_t voice=snapshot(ui);
        ui.frame++;
        CHECK(snapshot(ui)!=voice);
        ui.face=GB_LISTENING_FACE;
    }
    ui = (gb_screen_t){.title="BIND", .detail="000123", .battery=60};
    uint32_t first = snapshot(ui);
    strcpy(ui.detail, "000124");
    CHECK(snapshot(ui) != first);
    ui=(gb_screen_t){.face=GB_RESTING,.battery=42,.title="07:45",.detail="hidden"};
    first=snapshot(ui);
    ui.battery=88;
    ui.charging=true;
    strcpy(ui.title,"07:46");
    strcpy(ui.captions.user,"hidden user");
    strcpy(ui.captions.assistant,"hidden assistant");
    CHECK(snapshot(ui)==first);
    for (int y=0;y<240;y++) for (int x=0;x<240;x++)
        if (x<50 || x>190 || y<80 || y>160) CHECK(frame[y*240+x]==0);
    ui=(gb_screen_t){.face=GB_SPEAKING_FACE};
    first=snapshot(ui);
    strcpy(ui.captions.user,"The first speaker");
    uint32_t partial=snapshot(ui);
    CHECK(first!=partial);
    strcpy(ui.captions.assistant,"The other speaker");
    CHECK(snapshot(ui)!=partial);
    ui=(gb_screen_t){.title=GB_PAIR};
#if defined(GB_CUSTOM_UI) && __has_include("glyph_tests.h")
#include "glyph_tests.h"
#endif
    DONE();
}

#include "check.h"
#include "board_config.h"
#include "desk.h"
#include "keyword.h"
#include "screen.h"
#include <math.h>
#include <string.h>

static void keys(void) {
    gb_keys_t k={0};
    bool setup=false;
    CHECK(gb_buttons(&k,10,true,false,false,&setup)==GB_IGNORE);
    CHECK(gb_buttons(&k,31,false,false,false,&setup)==GB_IGNORE);
    CHECK(gb_buttons(&k,60,true,false,false,&setup)==GB_IGNORE);
    CHECK(gb_buttons(&k,130,false,false,false,&setup)==GB_TOGGLE_CHAT);
    gb_buttons(&k,500,true,false,false,&setup);
    gb_buttons(&k,4050,true,false,false,&setup);
    CHECK(setup);
    CHECK(gb_buttons(&k,4100,false,false,false,&setup)==GB_IGNORE && !setup);
    gb_buttons(&k,4500,false,true,false,&setup);
    CHECK(gb_buttons(&k,4650,false,false,false,&setup)==GB_LOUDER);
    gb_buttons(&k,5000,false,false,true,&setup);
    CHECK(gb_buttons(&k,5200,false,false,false,&setup)==GB_QUIETER);
    gb_buttons(&k,5500,false,false,true,&setup);
    CHECK(gb_buttons(&k,6800,false,false,false,&setup)==GB_TOGGLE_INFO);
    gb_buttons(&k,7000,false,true,false,&setup);
    CHECK(gb_buttons(&k,8300,false,false,false,&setup)==GB_NEXT_SKIN);
    gb_buttons(&k,9000,false,true,true,&setup);
    CHECK(gb_buttons(&k,10800,false,false,true,&setup)==GB_IGNORE);
    CHECK(gb_buttons(&k,10900,false,false,false,&setup)==GB_LEARN);
    gb_buttons(&k,UINT32_MAX-4000,false,true,true,&setup);
    CHECK(gb_buttons(&k,1050,false,false,false,&setup)==GB_FORGET);
    CHECK(gb_volume_step(93,1)==100 && gb_volume_step(4,-1)==0);
    CHECK(gb_volume_step(55,-1)==45 && gb_desk_level(0)==5 && gb_desk_level(40)==40);
}

static int pattern(int shift, bool reverse, int noise, kw_pattern_t *out) {
    uint32_t seed=7351;
    kw_stream_t stream={0};
    int16_t pcm[KW_BLOCK]={0};
    int count=0;
    for (int i=0;i<60;i++) {
        int step=i/10;
        int freq=reverse ? 2250-600*step : 450+600*step;
        for (int j=0;j<KW_BLOCK;j++) {
            seed=1664525u*seed+1013904223u;
            int hiss=((int)(seed>>16)-32768)*noise/32768;
            int speech=i>=40 ? 0 : (int)(4000*sin((freq+shift)*j*6.2831853/16000));
            pcm[j]=(int16_t)(speech+hiss);
        }
        count+=kw_feed(&stream,pcm,out);
    }
    return count;
}

static void wake(void) {
    kw_pair_t pair={0};
    kw_pattern_t sample={0};
    CHECK(pattern(0,false,0,&pair.example[0])==1);
    CHECK(pattern(3,false,0,&pair.example[1])==1);
    CHECK(pattern(2,false,0,&sample)==1 && kw_matches(&pair,&sample));
    CHECK(pattern(0,true,0,&sample)==1 && !kw_matches(&pair,&sample));
    // A continuous noise floor above the absolute trigger used to turn
    // both the phrase and its trailing pause into one endless utterance.
    CHECK(pattern(0,false,420,&sample)==1 && kw_matches(&pair,&sample));
    CHECK(pattern(0,true,420,&sample)==1 && !kw_matches(&pair,&sample));
    // Low-level variation alone is insufficient even if it is repeatable.
    sample.frames=30;
    for (int t=0;t<KW_STEPS;t++) for (int b=0;b<KW_BANDS;b++)
        sample.contour[t][b]=b==0 ? 0 : t%2 ? -40 : -20;
    CHECK(!kw_valid(&sample));
    kw_stream_t stream={0};
    int16_t frame[KW_BLOCK]={0};
    for (int i=0;i<200;i++) CHECK(!kw_feed(&stream,frame,&sample));
    for (int i=0;i<KW_BLOCK;i++) frame[i]=32000;
    for (int i=0;i<100;i++) CHECK(!kw_feed(&stream,frame,&sample));
    sample.frames=255;
    CHECK(!kw_valid(&sample));
    sample=pair.example[0];
    sample.contour[5][6]=127;
    CHECK(!kw_valid(&sample));
}

int main(void) {
    CHECK(GB_SLOT_ADDRESS==0x700000 && GB_SLOT_SIZE==0x600000);
    int pins[]={PIN_LCD_SCLK,PIN_LCD_MOSI,PIN_LCD_RST,PIN_LCD_DC,PIN_LCD_CS,PIN_LCD_BACKLIGHT,
        PIN_BOOT_BUTTON,PIN_PLUS,PIN_MINUS,PIN_POWER,PIN_CHARGING,PIN_BATTERY_ADC,PIN_MIC_WS,
        PIN_MIC_BCLK,PIN_MIC_DATA,PIN_SPK_DATA,PIN_SPK_BCLK,PIN_SPK_WS};
    for (unsigned i=0;i<sizeof(pins)/sizeof(*pins);i++) for(unsigned j=0;j<i;j++) CHECK(pins[i]!=pins[j]);
    CHECK(PIN_POWER==2 && PIN_CHARGING==9 && PIN_LCD_MOSI==41);
    CHECK(gb_mic_sample(INT32_MIN)==INT16_MIN && gb_mic_sample(INT32_MAX)==INT16_MAX);
    CHECK(gb_mic_sample(4096)==1 && gb_speaker_sample(-32768,100)==INT32_MIN);
    CHECK(gb_speaker_sample(32767,0)==0 && gb_speaker_sample(1000,50)==16384000);
    keys();
    wake();
    static uint16_t a[240*240],b[240*240];
    gb_screen_t s={.face=GB_DESK,.title="GROM",.desk={.hour=23,.minute=59}};
    gb_draw(a,&s);
    s.desk.pulse=true;
    gb_draw(b,&s);
    CHECK(memcmp(a,b,sizeof(a))!=0);
    s.desk.info=true;
    gb_draw(b,&s);
    CHECK(memcmp(a,b,sizeof(a))!=0);
    s.face=GB_SPEAKING_FACE;
    gb_draw(a,&s);
    s.desk.info=s.desk.pulse=false;
    gb_draw(b,&s);
    CHECK(memcmp(a,b,sizeof(a))==0);
    DONE();
}

#include "simplex.h"
#include "board_config.h"
#include "desk.h"
#include "keyword.h"
#include "driver/i2s_std.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "nvs.h"
#include <stdatomic.h>
#include <string.h>

static i2s_chan_handle_t rx, tx;
static atomic_int gain, command, status;
static nvs_handle_t config;
static kw_stream_t stream;
static kw_pair_t saved, candidate;
static bool enrolled;
static int64_t deadline;
static const char *TAG="simplex";

static esp_err_t channel(i2s_chan_handle_t *ch, bool output)
{
    i2s_chan_config_t bus=I2S_CHANNEL_DEFAULT_CONFIG(output ? I2S_NUM_0 : I2S_NUM_1, I2S_ROLE_MASTER);
    bus.dma_desc_num=4;
    bus.dma_frame_num=output ? 240 : 160;
    bus.auto_clear=true;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&bus,output ? ch : NULL,output ? NULL : ch),TAG,"new channel");
    i2s_std_config_t fmt={
        .clk_cfg=I2S_STD_CLK_DEFAULT_CONFIG((output ? AUDIO_SAMPLE_RATE_OUT : AUDIO_SAMPLE_RATE_IN)),
        .slot_cfg=I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT,I2S_SLOT_MODE_MONO),
        .gpio_cfg={.mclk=I2S_GPIO_UNUSED,.bclk=output ? PIN_SPK_BCLK : PIN_MIC_BCLK,
            .ws=output ? PIN_SPK_WS : PIN_MIC_WS, .dout=output ? PIN_SPK_DATA : I2S_GPIO_UNUSED,
            .din=output ? I2S_GPIO_UNUSED : PIN_MIC_DATA}
    };
    fmt.slot_cfg.slot_mask=I2S_STD_SLOT_LEFT;
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(*ch,&fmt),TAG,"format");
    return i2s_channel_enable(*ch);
}

esp_err_t simplex_init(void)
{
    ESP_RETURN_ON_ERROR(channel(&rx,false),TAG,"microphone");
    ESP_RETURN_ON_ERROR(channel(&tx,true),TAG,"speaker");
    ESP_RETURN_ON_ERROR(nvs_open("grom",NVS_READWRITE,&config),TAG,"preferences");
    size_t n=sizeof(saved);
    enrolled=nvs_get_blob(config,"phrase_v1",&saved,&n)==ESP_OK && n==sizeof(saved) &&
        kw_distance(&saved.example[0],&saved.example[1])<=70;
    status=enrolled ? KW_ARMED : KW_UNSET;
    ESP_LOGI(TAG,"I2S RX 16 kHz, TX 24 kHz, local template=%d",enrolled);
    return ESP_OK;
}

bool simplex_read(int16_t *pcm, size_t count)
{
    int32_t block[160];
    for (size_t i=0;i<count;) {
        size_t n=count-i<160 ? count-i : 160, bytes=0;
        if (i2s_channel_read(rx,block,n*4,&bytes,250)!=ESP_OK || bytes!=n*4) return false;
        for (size_t j=0;j<n;j++) pcm[i+j]=gb_mic_sample(block[j]);
        i+=n;
    }
    return true;
}

bool simplex_gain(int volume)
{
    if (volume<0 || volume>100) return false;
    gain=volume;
    return true;
}

esp_err_t simplex_write(const int16_t *pcm, size_t count)
{
    int32_t block[240];
    if (!count || count>240) return ESP_ERR_INVALID_SIZE;
    int v=gain;
    for (size_t i=0;i<count;i++) block[i]=gb_speaker_sample(pcm[i],v);
    size_t written=0;
    esp_err_t rc=i2s_channel_write(tx,block,count*4,&written,250);
    return rc!=ESP_OK ? rc : written==count*4 ? ESP_OK : ESP_ERR_TIMEOUT;
}

void keyword_command(bool forget) { command=forget ? 2 : 1; }
int keyword_state(void) { return status; }

static void finish(bool ok, int64_t now)
{
    memset(&candidate,0,sizeof(candidate));
    status=ok ? KW_SAVED : KW_FAILED;
    deadline=now+1800000;
}

// Only the audio consumer mutates the matcher. There is no socket or encoder
// in the enrollment path. A failed second example leaves the old pair intact.
bool keyword_feed(const int16_t *pcm, size_t count, bool idle, bool enabled)
{
    static int16_t frame[KW_BLOCK];
    static size_t used;
    int request=atomic_exchange(&command,0);
    int64_t now=esp_timer_get_time();
    if (!idle || !enabled || request) {
        used=0;
        stream=(kw_stream_t){.refractory=20};
        candidate=(kw_pair_t){0};
        status=!enabled ? KW_OFF : enrolled ? KW_ARMED : KW_UNSET;
        if (request==2) {
            esp_err_t rc=nvs_erase_key(config,"phrase_v1");
            if ((rc==ESP_OK || rc==ESP_ERR_NVS_NOT_FOUND) && nvs_commit(config)==ESP_OK) {
                saved=(kw_pair_t){0};
                enrolled=false;
                status=KW_UNSET;
            } else finish(false,now);
        } else if (request==1 && idle && enabled) {
            status=KW_FIRST;
            deadline=now+10000000;
        }
        return false;
    }
    if (status==KW_OFF) status=enrolled ? KW_ARMED : KW_UNSET;
    if (status==KW_SAVED || status==KW_FAILED) {
        if (now<deadline) return false;
        status=enrolled ? KW_ARMED : KW_UNSET;
    }
    if (status==KW_UNSET) return false;
    if (status!=KW_ARMED && now>deadline) {
        finish(false,now);
        stream=(kw_stream_t){0};
        used=0;
        return false;
    }
    for (size_t i=0;i<count;i++) {
        frame[used++]=pcm[i];
        if (used<KW_BLOCK) continue;
        used=0;
        kw_pattern_t sample;
        if (!kw_feed(&stream,frame,&sample) || !kw_valid(&sample)) continue;
        if (status==KW_FIRST) {
            candidate.example[0]=sample;
            status=KW_SECOND;
            deadline=now+10000000;
            stream.refractory=18;
        } else if (status==KW_SECOND) {
            candidate.example[1]=sample;
            bool ok=kw_distance(&candidate.example[0],&sample)<=70 &&
                nvs_set_blob(config,"phrase_v1",&candidate,sizeof(candidate))==ESP_OK &&
                nvs_commit(config)==ESP_OK;
            if (ok) { saved=candidate; enrolled=true; }
            finish(ok,now);
            return false;
        } else if (enrolled && kw_matches(&saved,&sample)) {
            stream.refractory=75;
            return true;
        }
    }
    return false;
}

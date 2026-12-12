#include "board.h"
#include "board_config.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "esp_afe_sr_models.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_partition.h"
#include "esp_opus_enc.h"
#include "esp_opus_dec.h"
#include "model_path.h"
#include "power_timers.h"
#ifdef GB_ZHENGCHEN
#include "simplex.h"
#endif
#include <stdatomic.h>
#include <string.h>

static const char *TAG = "audio";
// ESP-IDF counts FreeRTOS stack sizes in bytes. Budget for Opus' temporary
// working buffers as well as the persistent codec allocations on the heap.
enum {
    SPEECH_STACK_BYTES = 40 * 1024,
    PLAYBACK_STACK_BYTES = 20 * 1024,
};

static void report_stack(const char *task, unsigned *frames)
{
    // Sample after codec work, not while the codec owns its scratch space.
    // FreeRTOS reports the minimum free space seen since task creation.
    if (*frames >= 512) return;
    ++*frames;
    if (*frames == 1 || *frames == 32 || *frames == 512) {
        ESP_LOGI(TAG, "%s frames=%u stack_min=%u internal_max=%u",
                 task, *frames, (unsigned)uxTaskGetStackHighWaterMark(NULL),
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    }
}
#ifndef GB_ZHENGCHEN
static esp_codec_dev_handle_t codec;
#endif
static const esp_afe_sr_iface_t *afe;
static esp_afe_sr_data_t *pipeline;
static void *encoder, *decoder;
static QueueHandle_t mic, speaker;
static atomic_uint epoch, phase, selected;
#ifndef GB_ZHENGCHEN
static gb_wake_t model_order[2];
#else
static atomic_uint last_output;
#endif
static int16_t *input;

#ifndef GB_ZHENGCHEN
static esp_err_t hardware(void)
{
    i2c_master_bus_handle_t bus;
    i2c_master_bus_config_t bus_cfg = {.i2c_port=0, .sda_io_num=PIN_CODEC_I2C_SDA,
        .scl_io_num=PIN_CODEC_I2C_SCL, .clk_source=I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt=7, .flags.enable_internal_pullup=true};
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_cfg, &bus), TAG, "I2C");
    i2s_chan_handle_t rx, tx;
    i2s_chan_config_t i2s = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    i2s.dma_desc_num = 4;
    i2s.dma_frame_num = 160;
    i2s.auto_clear = true;
    ESP_RETURN_ON_ERROR(i2s_new_channel(&i2s, &tx, &rx), TAG, "I2S");
    i2s_std_config_t fmt = {
        .clk_cfg=I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_SAMPLE_RATE_IN),
        .slot_cfg=I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg={.mclk=PIN_I2S_MCLK, .bclk=PIN_I2S_BCLK, .ws=PIN_I2S_WS, .dout=PIN_I2S_DOUT, .din=PIN_I2S_DIN}
    };
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(tx, &fmt), TAG, "TX");
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(rx, &fmt), TAG, "RX");
    ESP_RETURN_ON_ERROR(i2s_channel_enable(tx), TAG, "TX enable");
    ESP_RETURN_ON_ERROR(i2s_channel_enable(rx), TAG, "RX enable");

    audio_codec_i2s_cfg_t streams = {.port=0, .rx_handle=rx, .tx_handle=tx};
    audio_codec_i2c_cfg_t ctrl = {.port=0, .addr=ES8311_CODEC_DEFAULT_ADDR, .bus_handle=bus};
    // ES8311 places ADC (microphone) on the left and DAC reference on the right.
    es8311_codec_cfg_t cfg = {
        .codec_mode=ESP_CODEC_DEV_WORK_MODE_BOTH, .use_mclk=true, .no_dac_ref=false,
        .ctrl_if=audio_codec_new_i2c_ctrl(&ctrl), .gpio_if=audio_codec_new_gpio(),
        .pa_pin=PIN_CODEC_PA, .hw_gain={.pa_voltage=5.0, .codec_dac_voltage=3.3}
    };
    if (!cfg.ctrl_if || !cfg.gpio_if) return ESP_FAIL;
    // Reset the digital blocks before reinitializing a still-powered ES8311.
    uint8_t reset = 0x1f;
    ESP_RETURN_ON_ERROR(cfg.ctrl_if->write_reg(cfg.ctrl_if,0,1,&reset,1), TAG, "ES8311 reset");
    vTaskDelay(pdMS_TO_TICKS(5)+1);
    esp_codec_dev_cfg_t dev = {.dev_type=ESP_CODEC_DEV_TYPE_IN_OUT,
        .codec_if=es8311_codec_new(&cfg), .data_if=audio_codec_new_i2s_data(&streams)};
    if (!dev.codec_if || !dev.data_if || !(codec=esp_codec_dev_new(&dev))) return ESP_FAIL;
    esp_codec_dev_sample_info_t rate = {.channel=2, .sample_rate=AUDIO_SAMPLE_RATE_IN, .bits_per_sample=16};
    ESP_RETURN_ON_ERROR(esp_codec_dev_open(codec, &rate), TAG, "ES8311 open");
    return esp_codec_dev_set_in_gain(codec, 24.0f);
}

static srmodel_list_t *load_wake(void)
{
    const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "assets");
    static esp_partition_mmap_handle_t mapping;
    const void *buf;
    if (!p || esp_partition_mmap(p, 0, p->size, ESP_PARTITION_MMAP_DATA, &buf, &mapping) != ESP_OK)
        return NULL;
    const uint8_t *models = gb_srmodels(buf, p->size);
    if (models) return srmodel_load(models);
    esp_partition_munmap(mapping);
    return NULL;
}

#else
static esp_err_t hardware(void) { return simplex_init(); }
#endif

static esp_err_t front_end(gb_device_t *dev)
{
#ifdef GB_ZHENGCHEN
    // Separate I2S clocks have no hardware echo reference. Keep one mic
    // channel and suppress playback locally instead of feeding a fake one.
    afe_config_t *cfg=afe_config_init("M",NULL,AFE_TYPE_SR,AFE_MODE_LOW_COST);
    if (!cfg) return ESP_ERR_NO_MEM;
    cfg->memory_alloc_mode=AFE_MEMORY_ALLOC_MORE_PSRAM;
    cfg->aec_init=cfg->wakenet_init=false;
    cfg->vad_init=cfg->ns_init=true;
    cfg->afe_ns_mode=AFE_NS_MODE_WEBRTC;
    dev->models=GB_WAKE_LOCAL;
    dev->wake=GB_WAKE_LOCAL;
    const int channels=1;
#else
    const int channels=2;
    srmodel_list_t *models = load_wake();
    afe_config_t *cfg = afe_config_init("MR", models, AFE_TYPE_SR, AFE_MODE_LOW_COST);
    if (!cfg) return ESP_ERR_NO_MEM;
    cfg->memory_alloc_mode = AFE_MEMORY_ALLOC_MORE_PSRAM;
    cfg->aec_init = cfg->vad_init = cfg->ns_init = true;
    cfg->afe_ns_mode = AFE_NS_MODE_WEBRTC;
    cfg->wakenet_model_name = cfg->wakenet_model_name_2 = NULL;
    unsigned n = 0;
    for (int i=0; models && i<models->num && n<2; ++i) {
        char *name = models->model_name[i];
        gb_wake_t kind;
        if (!gb_apply_wake(&kind, "preset", name, GB_WAKE_HI|GB_WAKE_XIAOZHI)) continue;
        dev->models |= kind;
        if (n==0) cfg->wakenet_model_name = name;
        else cfg->wakenet_model_name_2 = name;
        model_order[n++] = kind;
    }
    cfg->wakenet_init = n>0;
    dev->wake = model_order[0];
#endif
    selected = dev->wake;
    afe = esp_afe_handle_from_config(cfg);
    if (afe) pipeline = afe->create_from_config(cfg);
    afe_config_free(cfg);
    if (!pipeline || afe->get_feed_channel_num(pipeline)!=channels) return ESP_FAIL;
    input = calloc(afe->get_feed_chunksize(pipeline)*channels, sizeof(int16_t));
    return input ? ESP_OK : ESP_ERR_NO_MEM;
}

static void capture(void *arg)
{
#ifdef GB_ZHENGCHEN
    const int samples=afe->get_feed_chunksize(pipeline);
    for (;;) {
        if (simplex_read(input,samples)) afe->feed(pipeline,input);
        else vTaskDelay(pdMS_TO_TICKS(40));
    }
#else
    const int bytes = afe->get_feed_chunksize(pipeline)*4;
    for (;;) {
        if (esp_codec_dev_read(codec, input, bytes)==ESP_OK) afe->feed(pipeline, input);
        else vTaskDelay(pdMS_TO_TICKS(40));
    }
#endif
}

static void push(mic_event_t *event, mic_kind_t kind)
{
    event->kind = kind;
    xQueueSend(mic, event, 0);
}

static void process(void *arg)
{
    static int16_t pcm[960];
    static mic_event_t event;
    unsigned have=0, frames=0;
    bool paused=false;
    for (;;) {
        afe_fetch_result_t *r = afe->fetch(pipeline);
        if (!r || r->ret_value == ESP_FAIL || r->data_size<=0) continue;
        uint32_t generation = atomic_load(&epoch);
        if (event.generation != generation) {
            event.generation = generation;
            have = 0;
            paused = false;
            esp_opus_enc_reset(encoder);
        }
        unsigned mode = atomic_load(&phase);
#ifdef GB_ZHENGCHEN
        unsigned last=atomic_load(&last_output);
        bool tail=last && now_ms()-last<140;
        if (keyword_feed(r->data,r->data_size/2,mode==GB_IDLE && !tail,
                         selected==GB_WAKE_LOCAL)) push(&event,MIC_WAKE);
        if (mode==GB_IDLE) continue;
        if (tail) mode=GB_PLAY;
#else
        if (mode == GB_IDLE) {
            int k = r->wakenet_model_index;
            if (r->wakeup_state == WAKENET_DETECTED && k>=1 && k<=2 && selected &&
                model_order[k-1] == selected) push(&event, MIC_WAKE);
            continue;
        }
#endif
        // Keep draining the AFE for echo cancellation. Never feed speaker audio
        // into Opus or generate a voice interrupt while playing a response.
        if (mode == GB_PLAY) {
            have = 0;
            paused = true;
            continue;
        }
        if (paused) {
            esp_opus_enc_reset(encoder);
            paused = false;
        }
        if (r->vad_state == VAD_SPEECH) push(&event, MIC_SPEECH);
        for (int i=0; i<r->data_size/2; ++i) {
            pcm[have++] = r->data[i];
            if (have < 960) continue;
            esp_audio_enc_in_frame_t in = {.buffer=(uint8_t*)pcm,.len=sizeof(pcm)};
            esp_audio_enc_out_frame_t out = {.buffer=event.bytes,.len=sizeof(event.bytes)};
            if (esp_opus_enc_process(encoder, &in, &out)==ESP_AUDIO_ERR_OK && out.encoded_bytes) {
                event.size = out.encoded_bytes;
                push(&event, MIC_PACKET);
                report_stack("speech", &frames);
            }
            // Let the idle task run when the AFE has a backlog of 60 ms frames.
            vTaskDelay(1);
            have = 0;
        }
    }
}

static int output_block(const int16_t *mono, size_t count)
{
#ifdef GB_ZHENGCHEN
    int rc=simplex_write(mono,count);
    if (rc==ESP_OK) atomic_store(&last_output,now_ms());
    return rc;
#else
    int16_t stereo[320];
    if (!count || count > 160) return ESP_ERR_INVALID_SIZE;
    gb_stereo(stereo,mono,count);
    return esp_codec_dev_write(codec,stereo,count*4);
#endif
}

static int startup_tone(void)
{
    // One 1 kHz period at 16 kHz. Fade over the first and last 10 ms.
    static const int16_t wave[16] = {
        0,1567,2896,3784,4096,3784,2896,1567,
        0,-1567,-2896,-3784,-4096,-3784,-2896,-1567
    };
    int16_t samples[160];
    for (int block=0;block<20;++block) {
        for (int i=0;i<160;++i) {
            int scale=block==0 ? i : block==15 ? 159-i : block<16 ? 160 : 0;
            samples[i]=wave[i%16]*scale/160;
        }
        int rc=output_block(samples,160);
        if (rc!=ESP_OK) return rc;
    }
    return ESP_OK;
}

// esp_codec_dev may report success even if the ES8311 register write failed.
// With the pinned driver's default curve and the 5 V / 3.3 V gain configured
// above, each nonzero step is 0.5 dB. Zero uses -96 dB and a hardware mute.
static bool set_speaker(int volume, int *mute, int *gain)
{
    if (volume<0 || volume>100) return false;
#ifdef GB_ZHENGCHEN
    *mute=volume==0;
    *gain=volume;
    return simplex_gain(volume);
#else
    const int expected=volume ? 98+volume : 6;
    if (esp_codec_dev_set_out_vol(codec,volume)!=ESP_OK ||
        esp_codec_dev_read_reg(codec,0x32,gain)!=ESP_OK || *gain!=expected)
        return false;
    if (esp_codec_dev_set_out_mute(codec,volume==0)!=ESP_OK ||
        esp_codec_dev_read_reg(codec,0x31,mute)!=ESP_OK) return false;
    *mute&=0x60;
    return *mute==(volume ? 0 : 0x60);
#endif
}

bool audio_volume(int volume)
{
    int mute=-1, gain=-1;
    if (set_speaker(volume,&mute,&gain)) return true;
    ESP_LOGW(TAG,"speaker setting failed volume=%d mute=%d gain=%d",volume,mute,gain);
    return false;
}

static esp_err_t start_speaker(int volume)
{
    int tone=ESP_FAIL;
    // Never play a test tone until its low output level is verified.
    if (audio_volume(GB_TONE_VOLUME)) {
        tone=startup_tone();
        // Even a failed write can leave up to four 10 ms blocks in TX DMA.
        vTaskDelay(pdMS_TO_TICKS(50)+1);
    }
    int mute=-1, gain=-1;
    bool ok=set_speaker(volume,&mute,&gain);
    ESP_LOGI(TAG,"speaker tone=%d volume=%d mute=%d gain=%d",tone,volume,mute,gain);
    return ok ? ESP_OK : ESP_FAIL;
}

static void playback(void *arg)
{
    static mic_event_t packet;
    static int16_t pcm[1920];
    uint32_t previous=0;
    unsigned frames=0, writes=0, errors=0, peak=0;
    for (;;) {
        if (!xQueueReceive(speaker,&packet,portMAX_DELAY) || packet.generation != epoch) continue;
        if (previous != packet.generation) {
            esp_opus_dec_reset(decoder);
            previous = packet.generation;
        }
        esp_audio_dec_in_raw_t raw = {.buffer=packet.bytes, .len=packet.size};
        esp_audio_dec_out_frame_t frame = {.buffer=(uint8_t*)pcm, .len=sizeof(pcm)};
        esp_audio_dec_info_t info = {0};
        int rc=esp_opus_dec_decode(decoder,&raw,&frame,&info);
        if (rc!=ESP_AUDIO_ERR_OK || !frame.decoded_size || frame.decoded_size>sizeof(pcm)) {
            if (errors++<3) ESP_LOGW(TAG,"decode rc=%d bytes=%u",rc,(unsigned)frame.decoded_size);
            continue;
        }
        report_stack("playback", &frames);
        for (unsigned i=0; i<frame.decoded_size/2 && packet.generation==epoch; i+=160) {
            unsigned n = frame.decoded_size/2 - i;
            if (n>160) n=160;
            for (unsigned j=0;j<n;++j) {
                int sample=pcm[i+j];
                unsigned level=sample<0 ? -sample : sample;
                if (level>peak) peak=level;
            }
            rc=output_block(pcm+i,n);
            if (rc!=ESP_OK) {
                if (errors++<3) ESP_LOGW(TAG,"output rc=%d blocks=%u",rc,writes);
                break;
            }
            ++writes;
            power_playback_block();
            if (writes==1 || writes==12 || writes==60 || writes==192 || writes==1024)
                ESP_LOGI(TAG,"output blocks=%u peak=%u",writes,peak);
        }
    }
}

void audio_update(const gb_call_t *call, gb_wake_t wake)
{
    if (epoch != call->generation) {
        epoch = call->generation;
        xQueueReset(speaker);
    }
    phase = call->phase;
    selected = wake;
}

void audio_play(const uint8_t *bytes, size_t count, uint32_t generation)
{
    mic_event_t packet = {.generation=generation, .size=count};
    if (!count || count > sizeof(packet.bytes)) return;
    memcpy(packet.bytes, bytes, count);
    if (!xQueueSend(speaker,&packet,0)) ESP_LOGW(TAG,"speaker backlog");
}

QueueHandle_t audio_queue(StaticQueue_t *queue)
{
    // Keep queue metadata internal and move the two 12-packet buffers to PSRAM.
    uint8_t *storage=heap_caps_calloc(12,sizeof(mic_event_t),MALLOC_CAP_8BIT|MALLOC_CAP_SPIRAM);
    return storage ? xQueueCreateStatic(12,sizeof(mic_event_t),storage,queue) : NULL;
}

esp_err_t audio_init(gb_device_t *dev, QueueHandle_t events)
{
    mic = events;
    static StaticQueue_t playback_queue;
    speaker = audio_queue(&playback_queue);
    if (!speaker || !mic) return ESP_ERR_NO_MEM;
    ESP_RETURN_ON_ERROR(hardware(), TAG, "codec");
    ESP_RETURN_ON_ERROR(start_speaker(dev->volume), TAG, "speaker level");
    dev->set_volume=audio_volume;
    ESP_RETURN_ON_ERROR(front_end(dev), TAG, "AFE");
    esp_opus_enc_config_t enc = ESP_OPUS_ENC_CONFIG_DEFAULT();
    enc.sample_rate = AUDIO_SAMPLE_RATE_IN;
    enc.channel = 1;
    enc.bitrate = 24000;
    enc.complexity = 0;
    enc.frame_duration = ESP_OPUS_ENC_FRAME_DURATION_60_MS;
    // Opus can decode the server's 24 kHz packets at the duplex codec's 16 kHz.
    esp_opus_dec_cfg_t dec = ESP_OPUS_DEC_CONFIG_DEFAULT();
#ifdef GB_ZHENGCHEN
    dec.sample_rate = AUDIO_SAMPLE_RATE_OUT;
#else
    dec.sample_rate = AUDIO_SAMPLE_RATE_IN;
#endif
    dec.channel = 1;
    dec.frame_duration = ESP_OPUS_DEC_FRAME_DURATION_60_MS;
    if (esp_opus_enc_open(&enc,sizeof(enc),&encoder)!=ESP_AUDIO_ERR_OK ||
        esp_opus_dec_open(&dec,sizeof(dec),&decoder)!=ESP_AUDIO_ERR_OK) return ESP_FAIL;
    if (xTaskCreate(process, "speech", SPEECH_STACK_BYTES, NULL, 6,NULL) != pdPASS ||
        xTaskCreate(playback, "playback", PLAYBACK_STACK_BYTES, NULL, 7,NULL) != pdPASS ||
        xTaskCreate(capture, "capture", 4096, NULL, 7,NULL) != pdPASS) return ESP_ERR_NO_MEM;
    return ESP_OK;
}

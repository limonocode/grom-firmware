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
#include <stdatomic.h>
#include <string.h>

static const char *TAG = "audio";
static esp_codec_dev_handle_t codec;
static const esp_afe_sr_iface_t *afe;
static esp_afe_sr_data_t *pipeline;
static void *encoder, *decoder;
static QueueHandle_t mic, speaker;
static atomic_uint epoch, phase, selected;
static gb_wake_t model_order[2];
static int16_t *input;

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

static esp_err_t front_end(gb_device_t *dev)
{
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
    selected = dev->wake;
    afe = esp_afe_handle_from_config(cfg);
    if (afe) pipeline = afe->create_from_config(cfg);
    afe_config_free(cfg);
    if (!pipeline || afe->get_feed_channel_num(pipeline)!=2) return ESP_FAIL;
    input = calloc(afe->get_feed_chunksize(pipeline)*2, sizeof(int16_t));
    return input ? ESP_OK : ESP_ERR_NO_MEM;
}

static void capture(void *arg)
{
    const int bytes = afe->get_feed_chunksize(pipeline)*4;
    for (;;) {
        if (esp_codec_dev_read(codec, input, bytes)==ESP_OK) afe->feed(pipeline, input);
        else vTaskDelay(pdMS_TO_TICKS(40));
    }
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
    unsigned have=0, streak=0;
    for (;;) {
        afe_fetch_result_t *r = afe->fetch(pipeline);
        if (!r || r->ret_value == ESP_FAIL || r->data_size<=0) continue;
        uint32_t generation = atomic_load(&epoch);
        if (event.generation != generation) {
            event.generation = generation;
            have = streak = 0;
            esp_opus_enc_reset(encoder);
        }
        unsigned mode = atomic_load(&phase);
        if (mode == GB_IDLE) {
            int k = r->wakenet_model_index;
            if (r->wakeup_state == WAKENET_DETECTED && k>=1 && k<=2 && selected &&
                model_order[k-1] == selected) push(&event, MIC_WAKE);
            continue;
        }
        bool speech = r->vad_state == VAD_SPEECH;
        if (gb_barge_in(&streak, mode == GB_PLAY, speech)) push(&event, MIC_INTERRUPT);
        else if (speech) push(&event, MIC_SPEECH);
        for (int i=0; i<r->data_size/2; ++i) {
            pcm[have++] = r->data[i];
            if (have < 960) continue;
            esp_audio_enc_in_frame_t in = {.buffer=(uint8_t*)pcm,.len=sizeof(pcm)};
            esp_audio_enc_out_frame_t out = {.buffer=event.bytes,.len=sizeof(event.bytes)};
            if (esp_opus_enc_process(encoder, &in, &out)==ESP_AUDIO_ERR_OK && out.encoded_bytes) {
                event.size = out.encoded_bytes;
                push(&event, MIC_PACKET);
            }
            have = 0;
        }
    }
}

static void playback(void *arg)
{
    static mic_event_t packet;
    static int16_t pcm[1920], two_channels[320];
    uint32_t previous=0;
    for (;;) {
        if (!xQueueReceive(speaker,&packet,portMAX_DELAY) || packet.generation != epoch) continue;
        if (previous != packet.generation) {
            esp_opus_dec_reset(decoder);
            previous = packet.generation;
        }
        esp_audio_dec_in_raw_t raw = {.buffer=packet.bytes, .len=packet.size};
        esp_audio_dec_out_frame_t frame = {.buffer=(uint8_t*)pcm, .len=sizeof(pcm)};
        esp_audio_dec_info_t info = {0};
        if (esp_opus_dec_decode(decoder,&raw,&frame,&info) != ESP_AUDIO_ERR_OK) continue;
        for (unsigned i=0; i<frame.decoded_size/2 && packet.generation==epoch; i+=160) {
            unsigned n = frame.decoded_size/2 - i;
            if (n>160) n=160;
            gb_stereo(two_channels, pcm+i, n);
            if (esp_codec_dev_write(codec,two_channels,n*4)!=ESP_OK) break;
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

void audio_volume(int volume) { esp_codec_dev_set_out_vol(codec, volume); }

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
    audio_volume(dev->volume);
    ESP_RETURN_ON_ERROR(front_end(dev), TAG, "AFE");
    esp_opus_enc_config_t enc = ESP_OPUS_ENC_CONFIG_DEFAULT();
    enc.sample_rate = AUDIO_SAMPLE_RATE_IN;
    enc.channel = 1;
    enc.bitrate = 24000;
    enc.complexity = 2;
    enc.frame_duration = ESP_OPUS_ENC_FRAME_DURATION_60_MS;
    // Opus can decode the server's 24 kHz packets at the duplex codec's 16 kHz.
    esp_opus_dec_cfg_t dec = ESP_OPUS_DEC_CONFIG_DEFAULT();
    dec.sample_rate = AUDIO_SAMPLE_RATE_IN;
    dec.channel = 1;
    dec.frame_duration = ESP_OPUS_DEC_FRAME_DURATION_60_MS;
    if (esp_opus_enc_open(&enc,sizeof(enc),&encoder)!=ESP_AUDIO_ERR_OK ||
        esp_opus_dec_open(&dec,sizeof(dec),&decoder)!=ESP_AUDIO_ERR_OK) return ESP_FAIL;
    if (xTaskCreate(capture, "capture", 4096, NULL, 7,NULL) != pdPASS ||
        xTaskCreate(process, "speech", 20480, NULL, 6,NULL) != pdPASS ||
        xTaskCreate(playback, "playback", 16384, NULL, 6,NULL) != pdPASS) return ESP_ERR_NO_MEM;
    return ESP_OK;
}

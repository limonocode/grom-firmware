#include "board.h"
#include "board_config.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#ifdef GB_ZHENGCHEN
#include "desk.h"
#include "esp_lcd_panel_st7789.h"
#define BATTERY_CHANNEL ADC_CHANNEL_7
#else
#include "esp_lcd_gc9a01.h"
#define BATTERY_CHANNEL ADC_CHANNEL_0
#endif
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "power_timers.h"
#include "esp_timer.h"
#include "freertos/semphr.h"
#include <stdatomic.h>

static const char *TAG = "panel";
static esp_lcd_panel_handle_t panel;
static SemaphoreHandle_t ready;
static uint16_t *pixels;
#ifndef GB_ZHENGCHEN
static i2c_master_dev_handle_t touch;
#endif
static void power_monitor_init(void);

uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static bool frame_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *evt, void *ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(ready, &woken);
    return woken == pdTRUE;
}

void panel_draw(const gb_screen_t *screen)
{
    if (!xSemaphoreTake(ready, pdMS_TO_TICKS(250))) return;
    gb_draw(pixels,screen);
    // Bound the SPI driver's DMA bounce buffer for PSRAM-backed pixels.
    for (int y=0;y<240;y+=20) {
        if (y && !xSemaphoreTake(ready, pdMS_TO_TICKS(200))) return;
        if (esp_lcd_panel_draw_bitmap(panel, 0, y, 240, y+20, pixels+240*y) != ESP_OK) {
            xSemaphoreGive(ready);
            break;
        }
    }
}

void panel_brightness(int percent)
{
#ifdef GB_ZHENGCHEN
    unsigned duty = 1023U * gb_desk_level(percent) / 100U;
#else
    unsigned duty = GB_PWM_DUTY(percent);
#endif
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

#ifndef GB_ZHENGCHEN
static void touch_init(void)
{
    gpio_set_direction(PIN_TP_RST, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_TP_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(PIN_TP_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(100));
    i2c_master_bus_handle_t bus;
    i2c_master_bus_config_t cfg = {.i2c_port=1, .sda_io_num=PIN_TP_SDA, .scl_io_num=PIN_TP_SCL,
        .clk_source=I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt=7, .flags.enable_internal_pullup=true};
    if (i2c_new_master_bus(&cfg, &bus) != ESP_OK || i2c_master_probe(bus, 0x15, 50) != ESP_OK) return;
    i2c_device_config_t dev = {.dev_addr_length=I2C_ADDR_BIT_LEN_7,.device_address=0x15,.scl_speed_hz=100000};
    if (i2c_master_bus_add_device(bus, &dev, &touch) != ESP_OK) touch = NULL;
}

#endif

// Match this BOX's previous 2.4.2 boot configuration. Preload HIGH before
// enabling output so the transition does not request power-off. GPIO41 is
// not a verified charge indicator. No persistent pin hold across a reboot.
static esp_err_t box_power_init(void)
{
#ifdef GB_ZHENGCHEN
    ESP_RETURN_ON_ERROR(rtc_gpio_init(PIN_POWER), TAG, "RTC2");
    ESP_RETURN_ON_ERROR(rtc_gpio_set_level(PIN_POWER, 1), TAG, "RTC2 high");
    return rtc_gpio_set_direction(PIN_POWER, RTC_GPIO_MODE_OUTPUT_ONLY);
#else
    ESP_RETURN_ON_ERROR(rtc_gpio_init(GPIO_NUM_3), TAG, "RTC3");
    ESP_RETURN_ON_ERROR(rtc_gpio_set_level(GPIO_NUM_3, 1), TAG, "RTC3 high");
    ESP_RETURN_ON_ERROR(rtc_gpio_set_direction(GPIO_NUM_3, RTC_GPIO_MODE_OUTPUT_ONLY), TAG, "RTC3 out");
    return ESP_OK;
#endif
}

esp_err_t panel_init(void)
{
    ESP_RETURN_ON_ERROR(box_power_init(), TAG, "BOX power");
#ifdef GB_ZHENGCHEN
    ESP_LOGI(TAG,"Zhengchen RTC2 configured high, reset=%d",(int)esp_reset_reason());
    gpio_config_t input = {
        .pin_bit_mask=(1ULL<<PIN_BOOT_BUTTON)|(1ULL<<PIN_PLUS)|(1ULL<<PIN_MINUS),
        .mode=GPIO_MODE_INPUT, .pull_up_en=GPIO_PULLUP_ENABLE
    };
    ESP_RETURN_ON_ERROR(gpio_config(&input), TAG, "buttons");
#else
    ESP_LOGI(TAG, "BOX RTC3 configured high, reset=%d", (int)esp_reset_reason());
    gpio_config_t input = {.pin_bit_mask=1ULL<<PIN_BOOT_BUTTON, .mode=GPIO_MODE_INPUT, .pull_up_en=1};
    ESP_RETURN_ON_ERROR(gpio_config(&input), TAG, "button");
    input.pin_bit_mask = 1ULL<<PIN_TP_INT;
    ESP_RETURN_ON_ERROR(gpio_config(&input), TAG, "touch interrupt");
#endif
    power_monitor_init();
    ready = xSemaphoreCreateBinary();
    pixels = heap_caps_malloc(240*240*2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!ready || !pixels) return ESP_ERR_NO_MEM;
    xSemaphoreGive(ready);
#ifdef GB_ZHENGCHEN
    spi_bus_config_t bus = {
        .mosi_io_num=PIN_LCD_MOSI, .miso_io_num=-1, .sclk_io_num=PIN_LCD_SCLK,
        .quadwp_io_num=-1, .quadhd_io_num=-1, .max_transfer_sz=240*20*2
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "SPI3");
    esp_lcd_panel_io_handle_t io;
    esp_lcd_panel_io_spi_config_t cfg = {
        .cs_gpio_num=PIN_LCD_CS, .dc_gpio_num=PIN_LCD_DC, .spi_mode=3, .pclk_hz=40000000,
        .trans_queue_depth=1, .lcd_cmd_bits=8, .lcd_param_bits=8, .on_color_trans_done=frame_done
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi(SPI3_HOST, &cfg, &io), TAG, "LCD SPI");
    esp_lcd_panel_dev_config_t lcd = {
        .reset_gpio_num=PIN_LCD_RST, .rgb_ele_order=LCD_RGB_ELEMENT_ORDER_RGB, .bits_per_pixel=16
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7789(io, &lcd, &panel), TAG, "ST7789");
#else
    spi_bus_config_t bus = GC9A01_PANEL_BUS_SPI_CONFIG(PIN_LCD_SCLK, PIN_LCD_MOSI, 240*20*2);
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "SPI");
    esp_lcd_panel_io_handle_t io;
    esp_lcd_panel_io_spi_config_t cfg = GC9A01_PANEL_IO_SPI_CONFIG(PIN_LCD_CS, PIN_LCD_DC, frame_done, NULL);
    cfg.pclk_hz = 40000000;
    cfg.trans_queue_depth = 1;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi(SPI2_HOST, &cfg, &io), TAG, "LCD SPI");
    esp_lcd_panel_dev_config_t lcd = {.reset_gpio_num=PIN_LCD_RST, .rgb_ele_order=LCD_RGB_ELEMENT_ORDER_BGR, .bits_per_pixel=16};
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_gc9a01(io, &lcd, &panel), TAG, "LCD panel");
#endif
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), TAG, "LCD reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel), TAG, "LCD init");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_invert_color(panel, true), TAG, "LCD color");
#ifdef GB_ZHENGCHEN
    ESP_RETURN_ON_ERROR(esp_lcd_panel_swap_xy(panel, false), TAG, "LCD axes");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_mirror(panel, false, false), TAG, "LCD mirror");
#else
    ESP_RETURN_ON_ERROR(esp_lcd_panel_mirror(panel, true, false), TAG, "LCD mirror");
#endif
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(panel, true), TAG, "LCD on");
    ledc_timer_config_t timer = {.speed_mode=LEDC_LOW_SPEED_MODE,.timer_num=LEDC_TIMER_0,
        .duty_resolution=LEDC_TIMER_10_BIT,.freq_hz=5000,.clk_cfg=LEDC_AUTO_CLK};
    ledc_channel_config_t light = {.speed_mode=LEDC_LOW_SPEED_MODE,.channel=LEDC_CHANNEL_0,
        .timer_sel=LEDC_TIMER_0,.gpio_num=PIN_LCD_BACKLIGHT,
#ifdef GB_ZHENGCHEN
        .duty=1023U*GB_DEFAULT_BRIGHTNESS/100U
#else
        .duty=GB_PWM_DUTY(GB_DEFAULT_BRIGHTNESS)
#endif
    };
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "backlight timer");
    ESP_RETURN_ON_ERROR(ledc_channel_config(&light), TAG, "backlight");
#ifndef GB_ZHENGCHEN
    touch_init();
#endif
    return ESP_OK;
}

static adc_oneshot_unit_handle_t meter;
static adc_cali_handle_t calibration;
static bool meter_ready, pin_ready;
static uint32_t periodic_ms;
static atomic_uint output_ms;

static int mean_raw(void)
{
    if (!meter_ready) return -1;
    enum { SAMPLES=8 };
    int sum=0;
    for (int i=0; i<SAMPLES; i++) {
        int raw;
        if (adc_oneshot_read(meter, BATTERY_CHANNEL, &raw) != ESP_OK) return -1;
        sum += raw;
    }
    return (sum + SAMPLES/2) / SAMPLES;
}

// pin_mv is measured at the ADC input. The divider ratio and the polarity of
// the charge input are unknown. -1 means unavailable, including
// missing calibration. No part of the power policy depends on these values.
static void power_sample(const char *phase)
{
    int raw=mean_raw(), mv=-1;
    if (raw>=0 && calibration && adc_cali_raw_to_voltage(calibration,raw,&mv)!=ESP_OK)
        mv=-1;
    int pin=pin_ready ? gpio_get_level(PIN_CHARGING) : -1;
#ifdef GB_ZHENGCHEN
    ESP_LOGI(TAG, "VBAT ADC raw=%d pin_mv=%d gpio9=%d phase=%s",raw,mv,pin,phase);
#else
    ESP_LOGI(TAG, "VBAT ADC raw=%d pin_mv=%d gpio41=%d phase=%s",raw,mv,pin,phase);
#endif
}

static void power_monitor_init(void)
{
    gpio_config_t input = {
        .pin_bit_mask=1ULL<<PIN_CHARGING, .mode=GPIO_MODE_INPUT,
        .pull_up_en=GPIO_PULLUP_DISABLE, .pull_down_en=GPIO_PULLDOWN_DISABLE
    };
    pin_ready=gpio_config(&input)==ESP_OK;
    adc_oneshot_unit_init_cfg_t unit = {.unit_id=ADC_UNIT_1};
    adc_oneshot_chan_cfg_t channel = {.atten=ADC_ATTEN_DB_12, .bitwidth=ADC_BITWIDTH_12};
    meter_ready=adc_oneshot_new_unit(&unit,&meter)==ESP_OK &&
        adc_oneshot_config_channel(meter,BATTERY_CHANNEL,&channel)==ESP_OK;
    if (meter_ready) {
        adc_cali_curve_fitting_config_t cfg = {
            .unit_id=unit.unit_id, .chan=BATTERY_CHANNEL,
            .atten=channel.atten, .bitwidth=channel.bitwidth
        };
        if (adc_cali_create_scheme_curve_fitting(&cfg,&calibration)!=ESP_OK) calibration=NULL;
    }
    periodic_ms=now_ms();
    power_sample("boot");
}

// The audio task only publishes a timestamp after a successful speaker write.
void power_playback_block(void)
{
    atomic_store(&output_ms,now_ms());
}

// Called only by the app task. Allow for the initial four 10 ms DMA buffers,
// then sample once per utterance. Keep the 30 s schedule during long replies.
void power_tick(void)
{
    static uint32_t first_ms, last_ms;
    static bool playing, sampled;
    uint32_t block=atomic_exchange(&output_ms,0);
    uint32_t now=now_ms();
    bool fresh=block && now-block<=40;
    if (playing && now-last_ms>=500) playing=false;
    if (fresh) {
        if (!playing) {
            playing=true;
            sampled=false;
            first_ms=block;
        }
        last_ms=block;
    }
    bool due=now-periodic_ms>=30000;
    if (due) periodic_ms=now;
    if (fresh && block-first_ms>=50 && (!sampled || due)) {
        sampled=true;
        power_sample("play");
    } else if (due) {
        power_sample("periodic");
    }
}

gb_gesture_t read_controls(bool *held)
{
#ifdef GB_ZHENGCHEN
    static gb_keys_t keys;
    return gb_buttons(&keys,now_ms(),!gpio_get_level(PIN_BOOT_BUTTON),
                      !gpio_get_level(PIN_PLUS),!gpio_get_level(PIN_MINUS),held);
#else
    static gb_touch_t taps;
    static bool down, pressed;
    static uint32_t at, button_at;
    uint32_t now = now_ms();
    bool boot = !gpio_get_level(PIN_BOOT_BUTTON);
    if (!pressed && boot) button_at = now;
    *held = boot && now-button_at >= 3500;
    bool released = pressed && !boot;
    pressed = boot;
    if (released && now-button_at >= 40) return GB_TOGGLE_CHAT;
    uint8_t reg=2, fingers=0;
    if (touch && i2c_master_transmit_receive(touch, &reg, 1, &fingers, 1, 15) == ESP_OK) {
        bool contact = (fingers & 15) != 0;
        if (contact && !down) at = now;
        bool tap = down && !contact;
        down = contact;
        if (tap) return gb_release(&taps,now,now-at);
    }
    return GB_IGNORE;
#endif
}

// gb_release() runs only after the finger is lifted. Reject a stuck or missing
// touch input. BOOT remains a separate physical wake source.
void manual_standby(bool audio_live)
{
#ifdef GB_ZHENGCHEN
    // No touch controller, no deep-sleep gesture on the desk profile.
    (void)audio_live;
#else
    if (!touch) return;
    vTaskDelay(pdMS_TO_TICKS(150));
    if (!gpio_get_level(PIN_BOOT_BUTTON) || !gpio_get_level(PIN_TP_INT)) return;
    if (esp_sleep_enable_ext0_wakeup(PIN_BOOT_BUTTON, 0) != ESP_OK ||
        esp_sleep_enable_ext1_wakeup_io(1ULL<<PIN_TP_INT, ESP_EXT1_WAKEUP_ANY_LOW) != ESP_OK ||
        esp_sleep_enable_timer_wakeup(8ULL*60*60*1000000) != ESP_OK ||
        !gpio_get_level(PIN_BOOT_BUTTON) || !gpio_get_level(PIN_TP_INT) ||
        esp_wifi_stop() != ESP_OK) {
        esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
        return;
    }
    // Stop PA only if the codec is initialized. The boot-time join has no audio.
    if (audio_live) gpio_set_level(PIN_CODEC_PA, 0);
    panel_brightness(0);
    esp_lcd_panel_disp_on_off(panel, false);
    esp_err_t result=esp_light_sleep_start();
    if (result!=ESP_OK) ESP_LOGW(TAG,"manual sleep rejected");
    // Never reuse stale station, TLS or audio state after the radio was stopped.
    esp_restart();
#endif
}

#include "board.h"
#include "board_config.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_gc9a01.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "freertos/semphr.h"

static const char *TAG = "panel";
static esp_lcd_panel_handle_t panel;
static SemaphoreHandle_t ready;
static uint16_t *pixels;
static i2c_master_dev_handle_t touch;
static adc_oneshot_unit_handle_t meter;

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
    unsigned duty = 1023 * (100-percent)/100;
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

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

esp_err_t panel_init(void)
{
    gpio_config_t input = {.pin_bit_mask=1ULL<<PIN_BOOT_BUTTON, .mode=GPIO_MODE_INPUT, .pull_up_en=1};
    ESP_RETURN_ON_ERROR(gpio_config(&input), TAG, "button");
    input.pin_bit_mask = 1ULL<<PIN_CHARGING;
    input.pull_up_en = 0;
    ESP_RETURN_ON_ERROR(gpio_config(&input), TAG, "charge");
    adc_oneshot_unit_init_cfg_t unit = {.unit_id=ADC_UNIT_1};
    adc_oneshot_chan_cfg_t channel = {.atten=ADC_ATTEN_DB_12, .bitwidth=ADC_BITWIDTH_12};
    ESP_RETURN_ON_ERROR(adc_oneshot_new_unit(&unit, &meter), TAG, "ADC");
    ESP_RETURN_ON_ERROR(adc_oneshot_config_channel(meter, ADC_CHANNEL_0, &channel), TAG, "ADC channel");
    ready = xSemaphoreCreateBinary();
    pixels = heap_caps_malloc(240*240*2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!ready || !pixels) return ESP_ERR_NO_MEM;
    xSemaphoreGive(ready);
    spi_bus_config_t bus = GC9A01_PANEL_BUS_SPI_CONFIG(PIN_LCD_SCLK, PIN_LCD_MOSI, 240*20*2);
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "SPI");
    esp_lcd_panel_io_handle_t io;
    esp_lcd_panel_io_spi_config_t cfg = GC9A01_PANEL_IO_SPI_CONFIG(PIN_LCD_CS, PIN_LCD_DC, frame_done, NULL);
    cfg.pclk_hz = 40000000;
    cfg.trans_queue_depth = 1;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi(SPI2_HOST, &cfg, &io), TAG, "LCD SPI");
    esp_lcd_panel_dev_config_t lcd = {.reset_gpio_num=PIN_LCD_RST, .rgb_ele_order=LCD_RGB_ELEMENT_ORDER_BGR, .bits_per_pixel=16};
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_gc9a01(io, &lcd, &panel), TAG, "LCD panel");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), TAG, "LCD reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel), TAG, "LCD init");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_invert_color(panel, true), TAG, "LCD color");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_mirror(panel, true, false), TAG, "LCD mirror");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(panel, true), TAG, "LCD on");
    ledc_timer_config_t timer = {.speed_mode=LEDC_LOW_SPEED_MODE,.timer_num=LEDC_TIMER_0,
        .duty_resolution=LEDC_TIMER_10_BIT,.freq_hz=5000,.clk_cfg=LEDC_AUTO_CLK};
    ledc_channel_config_t light = {.speed_mode=LEDC_LOW_SPEED_MODE,.channel=LEDC_CHANNEL_0,
        .timer_sel=LEDC_TIMER_0,.gpio_num=PIN_LCD_BACKLIGHT,.duty=410};
    ESP_RETURN_ON_ERROR(ledc_timer_config(&timer), TAG, "backlight timer");
    ESP_RETURN_ON_ERROR(ledc_channel_config(&light), TAG, "backlight");
    touch_init();
    return ESP_OK;
}

int battery(bool *charging)
{
    int sum=0;
    *charging = gpio_get_level(PIN_CHARGING) != 0;
    for (int i=0; i<3; i++) {
        int raw;
        if (adc_oneshot_read(meter, ADC_CHANNEL_0, &raw) != ESP_OK) return -1;
        sum += raw;
    }
    return gb_charge(sum/3);
}

gb_gesture_t read_controls(bool *held)
{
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
}

void sleep_on_battery(void)
{
    if (gpio_get_level(PIN_CHARGING)) return;
    if (esp_sleep_enable_ext0_wakeup(PIN_BOOT_BUTTON, 0) != ESP_OK) return;
    if (esp_sleep_enable_ext1_wakeup_io(1ULL<<PIN_TP_INT, ESP_EXT1_WAKEUP_ANY_LOW) != ESP_OK) return;
    gpio_set_level(PIN_CODEC_PA, 0);
    panel_brightness(0);
    esp_lcd_panel_disp_on_off(panel, false);
    esp_deep_sleep_start();
}

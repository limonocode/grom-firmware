"""Exercise the actual board diagnostics with deterministic ADC, GPIO and clock stubs."""
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
FW = HERE.parents[1]
board = (FW / "main/board.c").read_text()
assert "gb_charge(" not in board and "esp_deep_sleep_start" not in board
assert 'BOX RTC3 configured high, reset=%d' in board and 'esp_reset_reason()' in board
assert board.count("PIN_CHARGING") == 2
assert board.index("box_power_init(), TAG") < board.index("power_monitor_init();")
monitor = "#define BATTERY_CHANNEL ADC_CHANNEL_0\n" + board[board.index("static adc_oneshot_unit_handle_t meter;"):board.index("gb_gesture_t read_controls(")]

stubs = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "board_config.h"
enum { ESP_OK=0, GPIO_MODE_INPUT=3, GPIO_PULLUP_DISABLE=0, GPIO_PULLDOWN_DISABLE=0,
       ADC_UNIT_1=1, ADC_CHANNEL_0=0, ADC_BITWIDTH_12=12, ADC_ATTEN_DB_12=7 };
typedef struct { uint64_t pin_bit_mask; int mode, pull_up_en, pull_down_en; } gpio_config_t;
typedef void *adc_oneshot_unit_handle_t, *adc_cali_handle_t;
typedef struct { int unit_id; } adc_oneshot_unit_init_cfg_t;
typedef struct { int atten, bitwidth; } adc_oneshot_chan_cfg_t;
typedef struct { int unit_id, chan, atten, bitwidth; } adc_cali_curve_fitting_config_t;
static int fail, level, reads, calibrated, records, pin_reads;
static int last_raw, last_mv, last_gpio;
static uint32_t now;
static const char *last_phase;
static uint32_t now_ms(void) { return now; }
static int gpio_config(const gpio_config_t *cfg) {
    assert(PIN_CHARGING==41 && cfg->pin_bit_mask==(1ULL<<41));
    assert(cfg->mode==GPIO_MODE_INPUT && !cfg->pull_up_en && !cfg->pull_down_en);
    return fail==1;
}
static int gpio_get_level(int pin) {
    assert(pin==41 && fail!=1);
    ++pin_reads;
    return level;
}
static int adc_oneshot_new_unit(const adc_oneshot_unit_init_cfg_t *unit, void **meter) {
    assert(unit->unit_id==ADC_UNIT_1 && PIN_BATTERY_ADC==1);
    if (fail==2) return -1;
    *meter=&reads;
    return ESP_OK;
}
static int adc_oneshot_config_channel(void *meter, int channel, const adc_oneshot_chan_cfg_t *cfg) {
    assert(meter==&reads && channel==ADC_CHANNEL_0);
    assert(cfg->atten==ADC_ATTEN_DB_12 && cfg->bitwidth==ADC_BITWIDTH_12);
    return fail==3;
}
static int adc_cali_create_scheme_curve_fitting(const adc_cali_curve_fitting_config_t *cfg, void **cali) {
    assert(cfg->unit_id==ADC_UNIT_1 && cfg->chan==ADC_CHANNEL_0);
    assert(cfg->atten==ADC_ATTEN_DB_12 && cfg->bitwidth==ADC_BITWIDTH_12);
    if (fail==4) return -1;
    *cali=&calibrated;
    return ESP_OK;
}
static int adc_oneshot_read(void *meter, int channel, int *out) {
    assert(meter==&reads && channel==ADC_CHANNEL_0 && fail!=2 && fail!=3);
    *out=fail==7 ? 4095 : fail==8 ? 0 : (level ? 1900 : 2000)+reads%8;
    ++reads;
    return fail==5 && reads==3;
}
static int adc_cali_raw_to_voltage(void *cali, int raw, int *out) {
    assert(cali==&calibrated && fail!=4 && raw>=0 && raw<=4095);
    ++calibrated;
    *out=raw/2;
    return fail==6;
}
static void capture(const char *fmt, int raw, int mv, int gpio, const char *phase) {
    assert(!strcmp(fmt,"VBAT ADC raw=%d pin_mv=%d gpio41=%d phase=%s"));
    ++records;
    last_raw=raw; last_mv=mv; last_gpio=gpio; last_phase=phase;
}
#define ESP_LOGI(tag,...) capture(__VA_ARGS__)
"""

tests = r"""
int main(int argc, char **argv) {
    assert(argc==2);
    fail=atoi(argv[1]);
    now=UINT32_MAX-400;
    power_monitor_init();
    assert(records==1 && !strcmp(last_phase,"boot"));
    assert(pin_reads==(fail!=1) && last_gpio==(fail==1?-1:0));
    int raw=fail==2 || fail==3 || fail==5 ? -1 : fail==7 ? 4095 : fail==8 ? 0 : 2004;
    assert(last_raw==raw);
    assert(last_mv==(raw<0 || fail==4 || fail==6 ? -1 : raw/2));
    assert(calibrated==(raw>=0 && fail!=4));
    if (fail) {
        now+=30000;
        power_tick();
        assert(records==2 && !strcmp(last_phase,"periodic"));
        if (fail==5) assert(last_raw==2004 && last_mv==1002);
        return 0;
    }
    assert(reads==8);
    level=1;
    for (int i=0;i<200;++i) {
        now+=10;
        power_playback_block();
        assert(reads==(records*8));  // Audio task never touches the ADC.
        power_tick();
        if (i<4) assert(records==1);
    }
    assert(records==2 && !strcmp(last_phase,"play"));
    assert(last_raw==1904 && last_mv==952 && last_gpio==1);
    level=0;
    now+=27999;
    power_tick();
    assert(records==2);
    ++now;
    power_tick();
    assert(records==3 && !strcmp(last_phase,"periodic") && last_gpio==0);
    power_playback_block();
    now+=500;  // A stale marker is not a new output episode.
    power_tick();
    assert(records==3);
    for (int i=0;i<20;++i) { now+=10; power_playback_block(); power_tick(); }
    assert(records==4 && !strcmp(last_phase,"play"));
    now+=29300;
    power_tick();
    assert(records==5 && !strcmp(last_phase,"periodic"));
    for (int i=0;i<3000;++i) {
        now+=10;
        power_playback_block();
        power_tick();
    }
    assert(records==7 && !strcmp(last_phase,"play") && reads==records*8);
    return 0;
}
"""
with tempfile.TemporaryDirectory() as folder:
    binary = Path(folder) / "power"
    subprocess.run(["cc", "-Wall", "-Wextra", "-Werror", "-std=c11",
                    "-I", FW / "boards/sp-esp32-s3-1.28-box", "-x", "c", "-", "-o", binary],
                   input=stubs + monitor + tests, text=True, check=True)
    for scenario in range(9):
        subprocess.run([binary, str(scenario)], cwd=folder, check=True)
print("PASS simulated ADC1 channel 0, 8-sample mean, calibrated pin mV, GPIO41 input without pulls")
print("PASS boot, 30 s intervals across clock wrap, short and long playback, stale marker ignored")
print("PASS input, ADC setup/read and calibration failures, recovery, zero and full scale")

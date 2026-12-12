"""Compile the real standby and RTC3 functions with fake GPIO and sleep APIs."""
from pathlib import Path
import subprocess as sp
import tempfile

here = Path(__file__).resolve().parent
firmware = here.parents[1]
board = (firmware / "main/board.c").read_text()
sleep = board[board.index("void manual_standby("):]
init = board[board.index("static esp_err_t box_power_init("):board.index("esp_err_t panel_init(")]
assert board.index("box_power_init(), TAG") < board.index("adc_oneshot_new_unit(")
source = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdatomic.h>
#include "ui.h"
enum { ESP_OK, PIN_BOOT_BUTTON, PIN_TP_INT, PIN_CODEC_PA, ESP_EXT1_WAKEUP_ANY_LOW,
 ESP_SLEEP_WAKEUP_ALL, WIFI_REASON_NO_AP_FOUND, WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD,
 WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY, WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD,
 WIFI_REASON_AUTH_FAIL, WIFI_REASON_HANDSHAKE_TIMEOUT, WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT };
typedef int esp_err_t;
static int touch=1, key=1, irq=1, panel, rejected;
static char events[32];
static unsigned index_;
static uint32_t now;
#define pdMS_TO_TICKS(v) (v)
#define ESP_LOGW(...) ((void)0)
static int event(char c) {
    assert(index_ < sizeof(events)-1);
    events[index_++]=c;
    events[index_]=0;
    return c==rejected ? -1 : ESP_OK;
}
static void vTaskDelay(int ms) { now+=ms; }
static int gpio_get_level(int pin) {return pin==PIN_BOOT_BUTTON?key:irq;}
static int esp_sleep_enable_ext0_wakeup(int pin,int level){assert(pin==PIN_BOOT_BUTTON && level==0);return event('B');}
static int esp_sleep_enable_ext1_wakeup_io(uint64_t mask,int level){assert(mask==(1ULL<<PIN_TP_INT)&&level==ESP_EXT1_WAKEUP_ANY_LOW);return event('T');}
static int esp_sleep_enable_timer_wakeup(uint64_t us){assert(us==28800000000ULL);return event('A');}
static int esp_wifi_stop(void){return event('W');}
static void esp_sleep_disable_wakeup_source(int mode){assert(mode==ESP_SLEEP_WAKEUP_ALL);event('X');}
static void gpio_set_level(int pin,int active){assert(pin==PIN_CODEC_PA && !active);event('M');}
static void panel_brightness(int n){assert(n==0);event('D');}
static void esp_lcd_panel_disp_on_off(int p,bool on){assert(!p && !on);event('L');}
static int esp_light_sleep_start(void){return event('S');}
static void esp_restart(void){event('R');}
enum { GPIO_NUM_3=3, RTC_GPIO_MODE_OUTPUT_ONLY=42 };
#define ESP_RETURN_ON_ERROR(expr, tag, msg) do {int err=(expr); if(err) return err;} while(0)
static int rtc_gpio_init(int pin){assert(pin==3);return event('I');}
static int rtc_gpio_set_level(int pin,int val){assert(pin==3 && val==1);return event('H');}
static int rtc_gpio_set_direction(int pin,int dir){assert(pin==3 && dir==42);return event('O');}
""" + init + sleep + r"""
static void power_test(int failure,const char *expected) {
    index_=0;events[0]=0;rejected=failure;
    assert(box_power_init()==(failure ? -1 : ESP_OK));
    assert(strcmp(expected,events)==0);
}
static void standby_test(const char *expected,int failure, bool audio) {
    index_=0;events[0]=0;rejected=failure;
    manual_standby(audio);
    assert(strcmp(expected,events)==0);
}
int main(void) {
    power_test(0,"IHO");
    power_test('I',"I");
    power_test('H',"IH");
    power_test('O',"IHO");
    puts("PASS simulated BOX RTC3: preload high before output, stop on each failure");
    touch=0;standby_test("",0,false);touch=1;
    key=0;standby_test("",0,false);key=1;
    irq=0;standby_test("",0,false);irq=1;
    standby_test("BX",'B',false);standby_test("BTX",'T',false);
    standby_test("BTAX",'A',false);standby_test("BTAWX",'W',false);
    standby_test("BTAWDLSR",0,false);standby_test("BTAWMDLSR",0,true);
    standby_test("BTAWMDLSR",'S',true);
    puts("PASS missing sensor, active BOOT/IRQ, failed wake setup, Wi-Fi stop, wake/restart, rejected sleep");
    return 0;
}
"""
with tempfile.TemporaryDirectory() as work:
    app = Path(work) / "check"
    sp.run(["cc", "-Wall", "-Wextra", "-Werror", "-std=c11",
            "-I", str(firmware/"components/core/include"),
            "-x", "c", "-", "-o", str(app)], input=source, text=True, check=True)
    sp.run([str(app)], check=True)

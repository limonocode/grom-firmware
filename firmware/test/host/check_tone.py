"""Exercise the startup tone and the real stereo mixer with a mock codec."""

import subprocess
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
FW = HERE.parents[1]
CORE = FW / "components/core"
CODEC = FW / "managed_components/espressif__esp_codec_dev"

STUB = r"""
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "board_config.h"
#include "voice.h"
#include "esp_codec_dev_vol.h"
#include "power_timers.h"

enum { ESP_OK=0, ESP_FAIL=-1, ESP_ERR_INVALID_SIZE=0x104, BLOCK=160,
       WRITES=20, TONE=2560, TOTAL=3200 };
typedef int esp_err_t;
_Static_assert(AUDIO_SAMPLE_RATE_IN==16000 && sizeof(int16_t)==2, "codec format");
static int16_t samples[TOTAL];
static int calls, fail_on, level, gain_reg, mute_reg, started, drained, target, fault;
static esp_codec_dev_vol_curve_t curve;
static esp_codec_dev_hw_gain_t hardware_gain={.pa_voltage=5.0, .codec_dac_voltage=3.3};
static void *codec=&calls;

#define pdMS_TO_TICKS(t) (t)
static void vTaskDelay(int ticks) {
    assert(level==55 && ticks>=40);
    drained++;
}
#define ESP_LOGW(...) ((void)0)
#define ESP_LOGI(tag,fmt,...) log_result(__VA_ARGS__)
static int tone_result;
static void log_result(int tone, int volume, int mute, int gain) {
    assert(volume==100 && (fault || (mute==0 && gain==198)));
    tone_result=tone;
}

static int esp_codec_dev_set_out_vol(void *handle, int volume)
{
    assert(handle==codec && volume>=0 && volume<=100);
    if (started && volume==100 && calls) assert(drained>0);
    level=volume;
    if (level==target && fault==1) return ESP_FAIL;
    // Test against the bundled component's actual volume curve and ES8311 range.
    float db=_get_vol_db(&curve,volume)-esp_codec_dev_col_calc_hw_gain(&hardware_gain);
    gain_reg=esp_codec_dev_vol_calc_reg(&vol_range,db);
    if (level==target && fault==2) gain_reg=255; // driver returned OK on I2C failure
    return ESP_OK;
}
static int esp_codec_dev_set_out_mute(void *handle, bool mute)
{
    assert(handle==codec);
    if (level==target && fault==3) return ESP_FAIL;
    mute_reg=mute ? 0x60 : 0;
    if (level==target && fault==4) mute_reg^=0x60;
    return ESP_OK;
}
static int esp_codec_dev_read_reg(void *handle, int reg, int *out)
{
    assert(handle==codec && (reg==0x31 || reg==0x32));
    if (level==target && fault==(reg==0x31 ? 5 : 6)) return ESP_FAIL;
    *out=reg==0x31 ? mute_reg|0x05 : gain_reg;
    return ESP_OK;
}

static int esp_codec_dev_write(void *handle, const void *buf, size_t bytes)
{
    assert(handle==codec && buf && calls<WRITES && bytes==BLOCK*4);
    assert(level==55 && gain_reg==153 && !mute_reg);
    const int16_t *pcm=buf;
    for (int i=0; i<BLOCK; ++i) {
        assert(pcm[i*2]==pcm[i*2+1]);
        samples[calls*BLOCK+i]=pcm[i*2];
    }
    ++calls;
    return calls==fail_on ? -100-calls : ESP_OK;
}
"""

TEST = r"""
int main(void)
{
    assert(_get_default_vol_curve(&curve)==0 && curve.vol_map);
    started=1;
    assert(output_block(samples,0)==ESP_ERR_INVALID_SIZE);
    assert(output_block(samples,161)==ESP_ERR_INVALID_SIZE && calls==0);
    assert(start_speaker(GB_DEFAULT_VOLUME)==ESP_OK && calls==WRITES && !tone_result);
    assert(drained==1 && level==100 && gain_reg==198 && !mute_reg);
    puts("PASS verified 55% tone, TX drain, 100% voice at startup");
    int peak=0;
    for (int i=0; i<TOTAL; ++i) {
        int a=abs(samples[i]);
        if (i>=TONE) {assert(!a); continue;}
        if (a>peak) peak=a;
    }
    assert(peak>0 && peak<=5000);
    // Compare every sample with a sine and a 10 ms linear ramp on each end.
    // Allow two quantization steps for rounding the wave and the envelope.
    for (int i=0; i<TONE; ++i) {
        double phase=(2*acos(-1.0)*1000*i)/AUDIO_SAMPLE_RATE_IN;
        double gain=fmin(1.0, fmin(i,TONE-1-i)/BLOCK);
        assert(fabs(samples[i]-peak*gain*sin(phase))<=2.0);
    }
    printf("PASS 16 kHz 16-bit stereo, %d writes x %d frames, identical channels\n",calls,BLOCK);
    printf("PASS 160 ms at 1 kHz, smooth attack and release, peak %d, 40 ms silence\n",peak);

    for (fail_on=1; fail_on<=WRITES; ++fail_on) {
        calls=drained=0;
        assert(start_speaker(100)==ESP_OK && tone_result==-100-fail_on);
        assert(calls==fail_on && drained==1 && level==100 && gain_reg==198);
    }
    puts("PASS all 20 write failures stop the tone, keep its error code and restore voice");
    fail_on=0;
    for (fault=1; fault<=6; ++fault) {
        target=55;
        calls=drained=0;
        assert(start_speaker(100)==ESP_OK && !calls && !drained && tone_result==ESP_FAIL);
        assert(level==100 && gain_reg==198 && !mute_reg);
        target=100;
        assert(start_speaker(100)==ESP_FAIL && calls==20 && drained==1);
    }
    puts("PASS unverified tone gain/mute skips all samples; voice readback failures stop startup");
    fault=started=0;
    for (int v=0; v<=100; ++v) {
        assert(audio_volume(v) && level==v && mute_reg==(v ? 0 : 0x60));
    }
    assert(!audio_volume(-1) && !audio_volume(101));
    puts("PASS all 101 levels against bundled ES8311 volume curve, hardware mute at zero");
    free(curve.vol_map);
    return 0;
}
"""

audio = (FW / "main/audio.c").read_text()
driver = (CODEC / "esp_codec_dev.c").read_text()
es8311 = (CODEC / "device/es8311/es8311.c").read_text()
curve = driver[driver.index("static int _get_default_vol_curve(") : driver.index("static void _update_codec_setting(")]
limits = es8311[es8311.index("static const esp_codec_dev_vol_range_t vol_range") : es8311.index("static paired_8311_codec_t paired_8311;")]
STUB = STUB.replace("#include \"power_timers.h\"", '#include "power_timers.h"\n' + curve + limits)
functions = audio[
    audio.index("static int output_block(") : audio.index("static void playback(")
]
with tempfile.TemporaryDirectory() as folder:
    binary = Path(folder) / "tone"
    (Path(folder) / "esp_err.h").write_text("/* ESP errors are stubbed on the host. */\n")
    subprocess.run(
        [
            "cc",
            "-std=c11",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-I",
            CORE / "include",
            "-I",
            CODEC / "include",
            "-I",
            folder,
            "-I",
            FW / "boards/sp-esp32-s3-1.28-box",
            "-x",
            "c",
            "-",
            CORE / "voice.c",
            CODEC / "esp_codec_dev_vol.c",
            "-lm",
            "-o",
            binary,
        ],
        input=STUB + functions + TEST,
        text=True,
        check=True,
    )
    subprocess.run([binary], check=True, cwd=folder)

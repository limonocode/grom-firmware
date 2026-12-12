"""Exercise the actual task creation calls and bounded stack logging on a host."""

import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parent
audio = (root.parents[1] / "main/audio.c").read_text()
if "dev->set_volume=audio_volume;" not in audio or "start_speaker(dev->volume)" not in audio:
    raise SystemExit("Missing speaker or MCP setup")
report = audio[
    audio.index("enum {\n    SPEECH_STACK_BYTES") : audio.index(
        "static esp_codec_dev_handle_t"
    )
]
tasks = audio[audio.index("    if (xTaskCreate(") :]
source = (
    r"""
#include <assert.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
enum { capture, process, playback, pdPASS=1, ESP_OK=0, ESP_ERR_NO_MEM=7,
       MALLOC_CAP_INTERNAL=8, MALLOC_CAP_8BIT=16 };
static unsigned stages, fail_at, samples, last;
static int xTaskCreate(int fn,const char *task,unsigned bytes,void *arg,int priority,void *handle) {
    assert(!arg && !handle);
    if (fn==process) {assert(!strcmp(task,"speech") && bytes>=40960 && priority==6); stages|=1;}
    else if (fn==playback) {assert(!strcmp(task,"playback") && bytes>=20480 && priority==7); stages|=2;}
    else {assert(fn==capture && !strcmp(task,"capture") && bytes>=4096 && priority==7); stages|=4;}
    return stages==fail_at ? 0 : pdPASS;
}
static unsigned uxTaskGetStackHighWaterMark(void *p){assert(!p);return 1234;}
static unsigned heap_caps_get_largest_free_block(int caps){assert(caps==24);return 5678;}
static void report(const char *task,unsigned n,unsigned free_bytes,unsigned largest){
    assert(!strcmp(task,"speech") && free_bytes==1234 && largest==5678);
    assert((samples==0 && n==1) || (samples==1 && n==32) || (samples==2 && n==512));
    ++samples; last=n;
}
#define ESP_LOGI(tag,format,...) report(__VA_ARGS__)
"""
    + report
    + "\nstatic int create(void){\n"
    + tasks
    + r"""
int main(void) {
    assert(create()==ESP_OK && stages==7);
    for(unsigned fail=1;fail<=7;fail=fail*2+1){
        stages=0;fail_at=fail;
        assert(create()==ESP_ERR_NO_MEM && stages==fail);
    }
    unsigned frames=0;
    for(int i=0;i<2000;i++)report_stack("speech",&frames);
    assert(samples==3 && last==512 && frames==512);
    puts("PASS task sizes and priorities, all allocation failures, bounded stack logging");
}
"""
)
with tempfile.TemporaryDirectory() as work:
    test = Path(work) / "check"
    subprocess.run(
        [
            "cc",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-std=c11",
            "-x",
            "c",
            "-",
            "-o",
            str(test),
        ],
        input=source,
        text=True,
        check=True,
    )
    subprocess.run([str(test)], check=True)

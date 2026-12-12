"""Replay overlapping speech and speaker data through the isolated C microphone loop."""

import subprocess
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
FW = HERE.parents[1]
src = (FW / "main/audio.c").read_text()
header = (FW / "main/board.h").read_text()
program = (
    r"""
#include <assert.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include "controls.h"
"""
    + header[
        header.index("typedef enum { MIC_PACKET") : header.index(
            "QueueHandle_t audio_queue"
        )
    ]
    + r"""
enum { VAD_SPEECH=1, WAKENET_DETECTED=2, ESP_FAIL=-1, ESP_AUDIO_ERR_OK=0 };
typedef struct {
    int ret_value, data_size, vad_state, wakenet_model_index, wakeup_state;
    int16_t *data;
} afe_fetch_result_t;
typedef struct { uint8_t *buffer; size_t len; } esp_audio_enc_in_frame_t;
typedef struct { uint8_t *buffer; size_t len, encoded_bytes; } esp_audio_enc_out_frame_t;
static atomic_uint epoch=1, phase=GB_LISTEN, selected;
static unsigned model_order[2];
static int encoder, pipeline;
static unsigned fetched, resets, encoded, packets, speech;
static void push(mic_event_t *event, mic_kind_t kind) {
    assert(phase==GB_LISTEN && event->generation==epoch);
    if (kind==MIC_PACKET) { ++packets; assert(event->size==1); }
    else { assert(kind==MIC_SPEECH); ++speech; }
}
static void esp_opus_enc_reset(int enc) { (void)enc; ++resets; }
static int esp_opus_enc_process(int enc, esp_audio_enc_in_frame_t *in, esp_audio_enc_out_frame_t *out) {
    (void)enc;
    assert(phase==GB_LISTEN && in->len==1920);
    // Neither the old partial frame nor speaker samples may escape.
    for (int i=0;i<960;++i) assert(((int16_t *)in->buffer)[i]==100+(int)encoded);
    ++encoded;
    out->encoded_bytes=1;
    return ESP_AUDIO_ERR_OK;
}
static void report_stack(const char *task, unsigned *n){ (void)task; ++*n; }
static void vTaskDelay(int ticks){ (void)ticks; }
static afe_fetch_result_t *next_frame(int ignored){
    (void)ignored;
    static int16_t pcm[480];
    static afe_fetch_result_t frame={.data=pcm,.data_size=sizeof(pcm),.vad_state=VAD_SPEECH};
    unsigned n=fetched++;
    int value=100;
    // Two full packets, each separated from the last by simulated speaker audio.
    if(n==0) value=999;
    else if(n<=100){ phase=GB_PLAY; value=777; }
    else if(n<=102){ phase=GB_LISTEN; value=100; }
    else if(n<=202){ phase=GB_PLAY; value=888; }
    else if(n<=204){ phase=GB_LISTEN; epoch=2; value=101; }
    else {
        assert(encoded==2 && packets==2 && speech==5 && resets==3);
        puts("PASS 200 loud playback chunks, no microphone packet or voice interrupt during replies");
        puts("PASS clean first packet after normal stop and manual interrupt, no stale samples");
        exit(0);
    }
    for(int i=0;i<480;++i)pcm[i]=value;
    return &frame;
}
static const struct {afe_fetch_result_t *(*fetch)(int);} fake={next_frame}, *afe=&fake;
"""
    + src[src.index("static void process(") : src.index("static int output_block(")]
    + "\nint main(void){process(NULL);return 1;}\n"
)
with tempfile.TemporaryDirectory() as folder:
    exe = Path(folder) / "check"
    subprocess.run(
        [
            "cc",
            "-std=c11",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-Wno-unused-parameter",
            "-I",
            FW / "components/core/include",
            "-x",
            "c",
            "-",
            "-o",
            exe,
        ],
        input=program,
        text=True,
        check=True,
    )
    subprocess.run([exe], check=True, timeout=5)

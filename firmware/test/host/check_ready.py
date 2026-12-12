"""Test English call handlers with interleaved playback and mic events on the host."""

import subprocess
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent

HEADERS = r"""
#include <assert.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "controls.h"
#include "power_timers.h"
#include "silence_guard.h"
#include "wire.h"
typedef void *QueueHandle_t, *esp_websocket_client_handle_t;
"""

STUBS = r"""
static unsigned hellos, starts, packets, closures, aborts, played;
static char commands[16];
static unsigned command_count;
static uint32_t clock_ms=6000;
static gb_call_t audio_state;
static bool fail_listen;
static unsigned volume_writes;
static bool apply_volume(int level) {assert(level==35);++volume_writes;return true;}
static const char gb_device_id[]="board", gb_client_id[]="client";
static uint32_t now_ms(void) { return clock_ms; }
typedef struct {
    const char *uri, *headers;
    int disable_auto_reconnect, network_timeout_ms, crt_bundle_attach, task_stack, buffer_size;
} esp_websocket_client_config_t;
enum { esp_crt_bundle_attach=1, ESP_OK=0, pdTRUE=1 };
#define pdMS_TO_TICKS(t) (t)
#define xQueueReset(q) ((void)(q))
#define xQueueReceive(q,m,t) ((void)(q),0)
#define audio_update(c,w) (audio_state=*(c))

static void audio_play(const uint8_t *buf,size_t len,uint32_t generation) {
    assert(ready && !lost && call.phase==GB_PLAY && audio_state.phase==GB_PLAY);
    assert(generation==call.generation && generation==audio_state.generation);
    assert(len==1 && buf[0]==played+1);
    ++played;
}
#define ESP_LOGI(...) ((void)0)
#define save_preferences(...) true
#define backlight(x) ((void)(x))
#define panel_brightness(x) ((void)(x))
#define esp_websocket_client_init(cfg) ((void)(cfg),(void*)&hellos)
#define esp_websocket_register_events(...) ESP_OK
#define esp_websocket_client_start(s) ESP_OK
#define esp_websocket_client_is_connected(s) true
#define esp_websocket_client_close(s,t) ((void)(s))
#define esp_websocket_client_destroy(s) (++closures)
static int esp_websocket_client_send_text(void *s,const char *msg,int n,int timeout) {
    assert(s && timeout>0 && n==(int)strlen(msg));
    assert(command_count+1 < sizeof(commands));
    if (strstr(msg,"\"type\":\"mcp\"")) {
        assert(strstr(msg,"\"result\"") && volume_writes==1);
        return n;
    }
    if (!strcmp(msg,GB_HELLO)) {
        commands[command_count++]='H';
        ++hellos;
    } else if (!strcmp(msg,GB_ABORT)) {
        assert(ready);
        commands[command_count++]='A';
        ++aborts;
    }
    else {
        assert(!strcmp(msg,GB_LISTEN_MSG));
        if (!ready) assert(dev.screen.face==GB_CONNECTING_FACE);
        commands[command_count++]='L';
        ++starts;
        if (fail_listen) return n-1;
    }
    return n;
}
static int esp_websocket_client_send_bin(void *s,const char *p,int n,int timeout) {
    assert(s && p && timeout>0 && n==1 && ready && call.phase==GB_LISTEN);
    ++packets;
    return n;
}
"""

CASES = r"""
static void incoming(const char *text) {
    message_t *msg=calloc(1,sizeof(*msg)+strlen(text)+1);
    assert(msg);
    msg->kind=TEXT;
    msg->len=(int)strlen(text);
    strcpy(msg->data,text);
    on_message(msg);
    free(msg);
}
static void receive_audio(unsigned sequence) {
    message_t *msg=calloc(1,sizeof(*msg)+1);
    assert(msg);
    msg->kind=BINARY;
    msg->len=1;
    msg->data[0]=(char)sequence;
    on_message(msg);
    free(msg);
}
static void mic_event(mic_kind_t kind, uint32_t generation) {
    mic_event_t data={.kind=kind,.size=1,.generation=generation};
    on_mic(&data);
}
static void packet(void) { mic_event(MIC_PACKET,call.generation); }
static void double_tap(void) {
    gb_touch_t pad={0};
    assert(gb_tap(&pad,1000)==GB_WAKE_SCREEN);
    assert(gb_tap(&pad,1200)==GB_TOGGLE_CHAT);
    toggle();
}
int main(void) {
    const char *hello="{\"type\":\"hello\",\"version\":1,\"transport\":\"websocket\","
        "\"audio_params\":{\"format\":\"opus\",\"sample_rate\":24000,\"channels\":1,\"frame_duration\":60}}";
    message_t connected={.kind=CONNECT};
    assert(dev.volume==100 && dev.brightness==40 && dev.screen.battery==-1);
    dev.set_volume=apply_volume;
    double_tap();
    assert(!ready && !lost && socket_handle && dev.screen.face==GB_CONNECTING_FACE);
    packet();
    double_tap();
    assert(!ready && !socket_handle && closures==1 && call.phase==GB_IDLE);
    assert(dev.screen.face==GB_RESTING && !packets && !starts);

    double_tap();
    on_message(&connected);
    incoming("{\"type\":\"hello\"}");
    packet();
    assert(hellos==1 && !ready && !starts && !packets && dev.screen.face==GB_CONNECTING_FACE);
    incoming("{\"type\":\"mcp\",\"payload\":{\"id\":1,\"method\":\"tools/call\","
             "\"params\":{\"name\":\"self.audio_speaker.set_volume\",\"arguments\":{\"volume\":35}}}}");
    assert(dev.volume==35 && volume_writes==1);
    fail_listen=true;
    incoming(hello);
    packet();
    assert(lost && !ready && starts==1 && !packets && dev.screen.face!=GB_LISTENING_FACE);
    end_call();

    fail_listen=false;
    double_tap();
    on_message(&connected);
    packet();
    assert(!packets && !ready && hellos==2 && !lost);
    incoming(hello);
    assert(starts==2 && ready && !lost && dev.screen.face==GB_LISTENING_FACE);
    incoming(hello);
    assert(starts==2 && ready && !lost && dev.screen.face==GB_LISTENING_FACE);
    packet();
    assert(packets==1 && dev.volume==35 && volume_writes==1);
    assert(!strcmp(commands,"HLHL"));

    // Interleave a 3.84 s reply with one mic packet per frame and repeated
    // local interrupt requests from the second frame onwards.
    const char *start="{\"type\":\"tts\",\"state\":\"start\"}";
    const char *stop="{\"type\":\"tts\",\"state\":\"stop\"}";
    incoming(start);
    uint32_t generation=call.generation;
    uint32_t pre_playback_voice=silence.last_voice_ms;
    for (unsigned i=1; i<=64; ++i) {
        clock_ms+=60;
        receive_audio(i);
        assert(played==i && received_audio==i);
        if (i>=2) mic_event(MIC_INTERRUPT,generation);
        mic_event(MIC_SPEECH,generation);
        mic_event(MIC_WAKE,generation);
        packet();
        assert(silence.last_voice_ms==pre_playback_voice);
        assert(call.phase==GB_PLAY && call.generation==generation && !lost);
        assert(dev.screen.face==GB_SPEAKING_FACE && !aborts && starts==2 && packets==1);
    }
    incoming(stop);
    assert(ready && call.phase==GB_LISTEN && audio_state.phase==GB_LISTEN);
    assert(starts==3 && !aborts && dev.screen.face==GB_LISTENING_FACE);
    mic_event(MIC_SPEECH,call.generation);
    assert(silence.last_voice_ms==clock_ms);
    packet();
    assert(packets==2);
    incoming("{\"type\":\"caption\",\"turn_id\":2,\"role\":\"user\",\"text\":\"Again\"}");
    incoming(start);
    incoming("{\"type\":\"caption\",\"turn_id\":2,\"role\":\"assistant\",\"text\":\"Second\"}");
    assert(!strcmp(dev.screen.captions.user,"Again") && !strcmp(dev.screen.captions.assistant,"Second"));
    receive_audio(65);
    assert(played==65 && received_audio==1 && call.phase==GB_PLAY);
    generation=call.generation;
    double_tap();
    assert(aborts==1 && starts==4 && !strcmp(commands,"HLHLLAL"));
    assert(ready && !lost && call.phase==GB_LISTEN && dev.screen.face==GB_LISTENING_FACE);
    assert(!dev.screen.captions.user[0] && !dev.screen.captions.assistant[0]);
    assert(call.generation!=generation && audio_state.generation==call.generation);
    mic_event(MIC_PACKET,generation);
    mic_event(MIC_INTERRUPT,generation);
    receive_audio(66);
    incoming(stop);
    assert(packets==2 && played==65 && starts==4 && aborts==1);
    packet();
    assert(packets==3);
    double_tap();
    packet();
    assert(!ready && !socket_handle && packets==3 && dev.screen.face==GB_RESTING);
    return 0;
}
"""


def check(firmware: Path) -> None:
    main = firmware / "main"
    core = firmware / "components/core"
    json = firmware / "managed_components/espressif__cjson/cJSON"
    source = (main / "main.c").read_text()
    board = (main / "board.h").read_text()
    parts = [
        HEADERS,
        board[
            board.index("typedef enum { MIC_PACKET") : board.index(
                "QueueHandle_t audio_queue"
            )
        ],
        source[
            source.index("static gb_device_t dev") : source.index("static bool redraw;")
        ],
        "static bool redraw;",
        STUBS,
        source[
            source.index("static void face(") : source.index("static void receive(")
        ],
        source[
            source.index("static void send_control(") : source.index(
                "static void next_skin("
            )
        ],
        CASES,
    ]
    with tempfile.TemporaryDirectory() as folder:
        binary = Path(folder) / "ready"
        subprocess.run(
            [
                "cc",
                "-std=c11",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-I",
                main,
                "-I",
                core / "include",
                "-I",
                json,
                "-x",
                "c",
                "-",
                main / "wire.c",
                json / "cJSON.c",
                *sorted(core.glob("*.c")),
                "-o",
                binary,
            ],
            input="\n".join(parts),
            text=True,
            check=True,
        )
        subprocess.run([binary], check=True, cwd=folder)
    print(
        "PASS English firmware with simulated WebSocket and audio output"
    )
    print("  Boot at 100%, MCP reduced to 35%, session reconnect kept 35% without a second write")
    print("  Cancel during connect, early audio suppressed, malformed hello ignored")
    print(
        "  Short listen write fails closed, valid hello opens eyes, duplicate ignored"
    )
    print(
        "  64 consecutive playback packets, 64 mic packets suppressed, 63 local interrupts ignored"
    )
    print("  TTS stop reopens listening, next question and answer received")
    print(
        "  Double tap sends abort then listen.start, clears captions, rejects stale audio"
    )
    print("  Current generation sends mic audio again, closing stops transmission")


if __name__ == "__main__":
    check(HERE.parents[1])

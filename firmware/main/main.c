#include "board.h"
#include "board_config.h"
#ifdef GB_ZHENGCHEN
#include "desk.h"
#include "simplex.h"
#endif
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_websocket_client.h"
#include "power_timers.h"
#include "silence_guard.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static gb_device_t dev = {.brightness=GB_DEFAULT_BRIGHTNESS, .volume=GB_DEFAULT_VOLUME, .screen.battery=-1};
static gb_call_t call;
static gb_access_t ticket;
static gb_silence_guard_t silence;
static QueueHandle_t mic, inbox;
static esp_websocket_client_handle_t socket_handle;
static atomic_bool lost;
static bool ready;
static uint32_t last_active, opened;
static unsigned received_audio;

typedef struct {
    enum { CONNECT, TEXT, BINARY } kind;
    int len;
    char data[];
} message_t;

static bool redraw;

static void status(const char *text,const char *detail)
{
    snprintf(dev.screen.title,sizeof(dev.screen.title),"%s",text);
    snprintf(dev.screen.detail,sizeof(dev.screen.detail),"%s",detail);
    dev.screen.face=GB_STATUS;
    panel_draw(&dev.screen);
}

static void title(const char *text) { status(text,""); }

static void backlight(gb_usage_t usage)
{
    static int previous=-1;
    unsigned idle_s=(now_ms()-last_active)/1000;
#ifdef GB_ZHENGCHEN
    (void)idle_s;
    (void)usage;
    int brightness=gb_desk_level(dev.brightness);
#else
    int brightness=gb_display_level(dev.brightness,idle_s,usage);
#endif
    if (brightness!=previous) panel_brightness(brightness);
    previous=brightness;
}

static void face(gb_face_t mode)
{
#ifdef GB_ZHENGCHEN
    if (mode==GB_RESTING) mode=GB_DESK;
#endif
    dev.screen.face=mode;
    dev.screen.frame=0;
    if (mode!=GB_SPEAKING_FACE) dev.screen.emotion=0;
    redraw=true;
}

// Only the app task mutates call state or sends messages. The callback never
// blocks on a socket lock. A broken or overflowing stream closes the session.
static void receive(void *arg, esp_event_base_t base, int32_t event, void *data)
{
    esp_websocket_event_data_t *part=data;
    static message_t *msg;
    static int used;
    if (event==WEBSOCKET_EVENT_ERROR || event==WEBSOCKET_EVENT_DISCONNECTED ||
        event==WEBSOCKET_EVENT_CLOSED || event==WEBSOCKET_EVENT_FINISH) {
        lost=true;
        free(msg);
        msg=NULL;
        return;
    }
    if (lost || (event!=WEBSOCKET_EVENT_CONNECTED && event!=WEBSOCKET_EVENT_DATA)) return;
    bool connect=event==WEBSOCKET_EVENT_CONNECTED;
    if (!connect && part->op_code>=8) return;
    int len=connect ? 0 : part->payload_len;
    if (!connect && (!part->fin || len<1 || len>32768 ||
        (part->op_code!=1 && part->op_code!=2) || (part->op_code==2 && len>1280))) goto bad;
    if (connect || !part->payload_offset) {
        if (msg) goto bad;
        msg=malloc(sizeof(*msg)+len+1);
        if (!msg) goto bad;
        msg->kind=connect ? CONNECT : (part->op_code==1 ? TEXT : BINARY);
        msg->len=len;
        used=0;
    }
    if (!connect) {
        if (!msg || msg->len!=len || part->payload_offset!=used ||
            part->data_len<0 || part->data_len>len-used) goto bad;
        memcpy(msg->data+used,part->data_ptr,part->data_len);
        used+=part->data_len;
        if (used!=len) return;
    }
    msg->data[len]=0;
    if (xQueueSend(inbox,&msg,0)==pdTRUE) {
        msg=NULL;
        return;
    }
bad:
    lost=true;
    free(msg);
    msg=NULL;
}

static void send_control(const char *json)
{
    int len=strlen(json);
    if (!lost && socket_handle && esp_websocket_client_send_text(socket_handle,json,len,pdMS_TO_TICKS(700))!=len)
        lost=true;
}

static void end_call(void)
{
    gb_disconnect(&call);
    audio_update(&call,dev.wake);
    ready=false;
    if (socket_handle) {
        if (esp_websocket_client_is_connected(socket_handle))
            esp_websocket_client_close(socket_handle,pdMS_TO_TICKS(500));
        esp_websocket_client_destroy(socket_handle);
        socket_handle=NULL;
    }
    message_t *msg;
    while (xQueueReceive(inbox,&msg,0)==pdTRUE) free(msg);
    xQueueReset(mic);
    lost=false;
    dev.screen.captions=(gb_captions_t){0};
    last_active=now_ms();
    face(GB_RESTING);
}

static void toggle(void)
{
    gb_intent_t intent=gb_toggle(&call);
    audio_update(&call,dev.wake);
    last_active=now_ms();
    gb_silence_guard_init(&silence,90000,last_active);
    if (intent==GB_CLOSE) {
        end_call();
        return;
    }
    if (intent==GB_INTERRUPT) {
        ESP_LOGI("voice","touch interrupt packets=%u",received_audio);
        gb_caption_clear(&dev.screen.captions);
        send_control(GB_ABORT);
        send_control(GB_LISTEN_MSG);
        face(GB_LISTENING_FACE);
        return;
    }
    // Audio is discarded until the gateway accepts the connection.
    face(GB_CONNECTING_FACE);
    opened=last_active;
    received_audio=0;
    char headers[768];
    snprintf(headers,sizeof(headers),
#ifdef BOARD_NAME
             "X-Grom-Board: " BOARD_NAME "\r\n"
#endif
             "Authorization: Bearer %s\r\nDevice-Id: %s\r\n"
             "Client-Id: %s\r\nProtocol-Version: 1\r\n",ticket.token,gb_device_id,gb_client_id);
    esp_websocket_client_config_t ws={.uri=ticket.url,.headers=headers,
        .disable_auto_reconnect=true,.network_timeout_ms=7000,
        .crt_bundle_attach=esp_crt_bundle_attach,.task_stack=8192,.buffer_size=4096};
    socket_handle=esp_websocket_client_init(&ws);
    if (!socket_handle || esp_websocket_register_events(socket_handle,WEBSOCKET_EVENT_ANY,receive,NULL)!=ESP_OK ||
        esp_websocket_client_start(socket_handle)!=ESP_OK) lost=true;
}

static void on_message(message_t *msg)
{
    if (msg->kind==CONNECT) {
        send_control(GB_HELLO);
        return;
    }
    if (msg->kind==BINARY) {
        if (ready && call.phase==GB_PLAY) {
            ++received_audio;
            audio_play((const uint8_t*)msg->data,msg->len,call.generation);
        }
        return;
    }
    static char reply[2048];
    gb_wake_t before=dev.wake;
    gb_skin_t before_skin=dev.screen.skin;
    gb_event_t event=gb_message(&dev,msg->data,reply,sizeof(reply));
    switch (event) {
    case GB_HELLO_OK:
        if (!ready) {
            send_control(GB_LISTEN_MSG);
            if (lost) break;
            ready=true;
            ESP_LOGI("voice","ready ms=%u",(unsigned)(now_ms()-opened));
            face(GB_LISTENING_FACE);
        }
        break;
    case GB_TTS_START:
        if (ready && gb_speaking(&call)) {
            received_audio=0;
            ESP_LOGI("voice","response start touch-only");
            face(GB_SPEAKING_FACE);
        }
        break;
    case GB_TTS_STOP:
        if (ready && call.phase==GB_PLAY) {
            ESP_LOGI("voice","response end packets=%u",received_audio);
            gb_caption_stop(&dev.screen.captions,now_ms());
            gb_end_delivery(&call);
            send_control(GB_LISTEN_MSG);
            face(GB_LISTENING_FACE);
        }
        break;
    case GB_CHANGED:
        if ((before!=dev.wake || before_skin!=dev.screen.skin) &&
            !save_preferences(dev.wake,dev.screen.skin)) {
            dev.wake=before;
            dev.screen.skin=before_skin;
            strcpy(reply,"{\"type\":\"settings_ack\",\"ok\":false,\"error\":\"storage\"}");
        }
        if (before_skin!=dev.screen.skin) redraw=true;
        backlight(GB_CHAT_SCREEN);
        break;
    case GB_DISPLAY:
        redraw=true;
        break;
    default: break;
    }
    audio_update(&call,dev.wake);
    if (*reply) send_control(reply);
}

static void on_mic(const mic_event_t *event)
{
    if (event->generation!=call.generation) return;
    if (event->kind==MIC_WAKE && call.phase==GB_IDLE) {
        toggle();
        return;
    }
    if (!ready || lost || !gb_accept_audio(&call,event->generation)) return;
    // Drop even those packets queued just before tts.start. Only a physical
    // double tap may interrupt a reply during playback.
    if (call.phase!=GB_LISTEN || event->kind==MIC_INTERRUPT) return;
    if (event->kind==MIC_SPEECH) gb_silence_guard_voice(&silence,now_ms());
    if (event->kind==MIC_PACKET) {
        int n=esp_websocket_client_send_bin(socket_handle,(const char*)event->bytes,event->size,pdMS_TO_TICKS(500));
        if (n!=(int)event->size) lost=true;
    }
}

static void next_skin(void)
{
    gb_skin_t skin=(dev.screen.skin+1)%GB_SKIN_COUNT;
    if (!save_preferences(dev.wake,skin)) {
        title(GB_STORAGE_FAILED);
        return;
    }
    dev.screen.skin=skin;
    redraw=true;
    if (ready && !lost) {
        char msg[72];
        snprintf(msg,sizeof(msg),"{\"type\":\"skin_changed\",\"skin\":\"%s\"}",gb_skin_name(skin));
        send_control(msg);
    }
}

#ifdef GB_ZHENGCHEN
static bool info;
static void desk_update(uint32_t now)
{
    static uint32_t previous;
    static int last=-1;
    if (dev.screen.face!=GB_DESK) return;
    int state=keyword_state();
    if (!redraw && state==last && now-previous<500) return;
    previous=now;
    last=state;
    const char *titles[]={GB_LABEL_LEARN,GB_LABEL_ARMED,GB_LABEL_FIRST,
        GB_LABEL_SECOND,GB_LABEL_DONE,GB_LABEL_FAIL,GB_LABEL_OFF};
    time_t local=time(NULL)+ticket.zone_minutes*60;
    struct tm tm;
    if (!gmtime_r(&local,&tm)) return;
    dev.screen.desk.hour=tm.tm_hour;
    dev.screen.desk.minute=tm.tm_min;
    dev.screen.desk.month=tm.tm_mon+1;
    dev.screen.desk.day=tm.tm_mday;
    dev.screen.desk.info=info;
    dev.screen.desk.uptime=now/60000;
    dev.screen.desk.volume=dev.volume;
    dev.screen.desk.pulse=(now/500)%2;
    snprintf(dev.screen.title,sizeof(dev.screen.title),"%s",titles[state]);
    redraw=true;
}

static void desk_control(gb_gesture_t gesture)
{
    if (gesture==GB_LOUDER || gesture==GB_QUIETER) {
        int v=gb_volume_step(dev.volume,gesture==GB_LOUDER ? 1 : -1);
        if (audio_volume(v)) dev.volume=v;
    } else if (call.phase==GB_IDLE) {
        if (gesture==GB_TOGGLE_INFO) info=!info;
        if (gesture==GB_LEARN || gesture==GB_FORGET) {
            if (gesture==GB_LEARN && dev.wake!=GB_WAKE_LOCAL) {
                if (!save_preferences(GB_WAKE_LOCAL,dev.screen.skin)) return;
                dev.wake=GB_WAKE_LOCAL;
                audio_update(&call,dev.wake);
            }
            keyword_command(gesture==GB_FORGET);
        }
    }
    if (gesture!=GB_IGNORE) redraw=true;
}
#endif

static void power(void)
{
    static uint32_t animated, painted;
    uint32_t now=now_ms();
#ifdef GB_ZHENGCHEN
    desk_update(now);
#endif
    if (gb_caption_tick(&dev.screen.captions,now)) redraw=true;
    if (dev.screen.face==GB_SPEAKING_FACE && now-animated>=220 &&
        !uxQueueMessagesWaiting(inbox) && !uxQueueMessagesWaiting(mic)) {
        animated=now;
        ++dev.screen.frame;
        redraw=true;
    }
    // Coalesce rapid text revisions and drain audio before drawing.
    if (redraw && now-painted>=80) {
        painted=now;
        redraw=false;
        panel_draw(&dev.screen);
    }
    power_tick();
    if (call.phase!=GB_IDLE) last_active=now;
    backlight(GB_CHAT_SCREEN);
}

static void standby(void)
{
    if (call.phase!=GB_IDLE) return;
    last_active=now_ms();
    backlight(GB_CODE_SCREEN);
    status(GB_STANDBY_TITLE,GB_STANDBY_HINT);
    vTaskDelay(pdMS_TO_TICKS(1200));
    manual_standby(mic!=NULL);
    // Only failed preparation returns. Once Wi-Fi is stopped we always reboot.
    title(GB_STANDBY_ABORT);
    vTaskDelay(pdMS_TO_TICKS(1000));
    last_active=now_ms();
}

static void setup_tick(void)
{
    power_tick();
    bool held;
    gb_gesture_t gesture=read_controls(&held);
    if (held) request_setup();
    if (gesture!=GB_IGNORE) last_active=now_ms();
    if (gesture==GB_STANDBY) {
        standby();
        status(GB_WIFI,GB_SETUP_HINT);
    }
    backlight(GB_CONNECTION_SCREEN);
}

static void pair_tick(void)
{
    power_tick();
    bool held;
    read_controls(&held);
    if (held) request_setup();
    last_active=now_ms();
    backlight(GB_CODE_SCREEN);
}

static void connect_board(const gb_network_t *net)
{
    unsigned failures=0;
    last_active=now_ms();
    for (;;) {
        const char *error;
        backlight(GB_CONNECTION_SCREEN);
        if (!wifi_up()) title(GB_WIFI);
        bool has_ip=ensure_wifi(setup_tick);
        if (!has_ip) {
            error=wifi_status();
        } else {
            if (time(NULL)<1700000000) {
                title(GB_CLOCK_SYNC);
                for (int i=0;i<120 && wifi_up() && time(NULL)<1700000000;i++) {
                    setup_tick();
                    vTaskDelay(pdMS_TO_TICKS(100));
                }
            }
            if (!wifi_up()) error=wifi_status();
            else if (time(NULL)<1700000000) error=GB_CLOCK_FAILED;
            else {
                title(GB_SERVER_CHECK);
                if (request_access(net,&ticket,&dev.screen,pair_tick)) break;
                error=server_status();
            }
        }
        status(error,GB_SETUP_HINT);
        unsigned delay=gb_retry_seconds(failures);
        if (failures<3) ++failures;
        for (unsigned i=0;i<delay*10;i++) {
            setup_tick();
            if (!has_ip && wifi_up()) break;
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
    last_active=now_ms();
    backlight(GB_CHAT_SCREEN);
}

void app_main(void)
{
    const esp_partition_t *running=esp_ota_get_running_partition();
    if (!running || running->subtype!=ESP_PARTITION_SUBTYPE_APP_OTA_1 ||
        running->address!=GB_SLOT_ADDRESS || running->size!=GB_SLOT_SIZE) {
        ESP_LOGE("board","Unexpected app slot. Stopping before setup.");
        return;
    }
    ESP_LOGI("board","Grom profile %s",BOARD_NAME);
    ESP_ERROR_CHECK(panel_init());
    title(GB_STARTING);
    static gb_network_t net;
    if (wifi_setup(&net,false)!=ESP_OK) {
        title(GB_NETWORK_FAILED);
        return;
    }
    restore_preferences(&dev,false);
    connect_board(&net);
    title(GB_AUDIO);
    static StaticQueue_t input_queue;
    mic=audio_queue(&input_queue);
    inbox=xQueueCreate(16,sizeof(message_t*));
    if (!mic || !inbox) {
        title(GB_LOW_MEMORY);
        return;
    }
    if (audio_init(&dev,mic)!=ESP_OK) {
        title(GB_AUDIO_FAILED);
        return;
    }
    restore_preferences(&dev,true);
#ifdef GB_ZHENGCHEN
    ESP_LOGI("board","desk ready, zone=%d", ticket.zone_minutes);
#endif
    audio_update(&call,dev.wake);
    last_active=now_ms();
    face(GB_RESTING);
    ESP_LOGI("board","Free internal memory %u, PSRAM %u",
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    for (;;) {
        if (!wifi_up()) {
            end_call();
            connect_board(&net);
            xQueueReset(mic);
            last_active=now_ms();
            face(GB_RESTING);
        }
        if (lost || (socket_handle && ((!ready && now_ms()-opened>=15000) ||
                                      gb_silence_guard_expired(&silence,now_ms())))) end_call();

        message_t *msg;
        for (int i=0;i<8 && !lost && xQueueReceive(inbox,&msg,0);i++) {
            on_message(msg);
            free(msg);
        }
        bool held;
        gb_gesture_t gesture=read_controls(&held);
        if (held) {
            end_call();
            request_setup();
        }
        if (gesture!=GB_IGNORE) last_active=now_ms();
#ifdef GB_ZHENGCHEN
        desk_control(gesture);
#endif
        if (gesture==GB_TOGGLE_CHAT && !lost) toggle();
        if (gesture==GB_NEXT_SKIN) next_skin();
        if (gesture==GB_STANDBY && call.phase==GB_IDLE) {
            standby();
            face(GB_RESTING);
        }
        static mic_event_t event;
        for (int i=0;i<8 && !lost && xQueueReceive(mic,&event,0);i++) on_mic(&event);
        power();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

#include "wire.h"
#include "emotion_map.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

static const char *str(const cJSON *obj, const char *key)
{
    const char *s = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(obj, key));
    return s ? s : "";
}

static bool endpoint(const char *url, const char *prefix)
{
    if (strncmp(url, prefix, strlen(prefix))) return false;
    const char *start = url + strlen(prefix);
    const char *end = strchr(start, '/');
    if (!end || end == start || strpbrk(url, "@\\?#")) return false;
    for (const char *c = start; *c; ++c) {
        if ((unsigned char)*c <= ' ' || (unsigned char)*c >= 127) return false;
    }
    return true;
}

bool gb_ota_url(const char *url)
{
    if (!endpoint(url, "https://")) return false;
    return !strcmp(strchr(url+8, '/'), "/xiaozhi/ota/");
}

bool gb_same_origin(const char *ota, const char *ws)
{
    if (!gb_ota_url(ota) || !endpoint(ws, "wss://")) return false;
    size_t authority = strchr(ota+8, '/')-(ota+8);
    return !strncmp(ota+8, ws+6, authority) && !strcmp(ws+6+authority, "/xiaozhi/v1/");
}

gb_activation_t gb_access_parse(gb_access_t *out, const char *json)
{
    cJSON *root = cJSON_ParseWithOpts(json, NULL, true);
    gb_activation_t status = GB_REJECT;
    memset(out, 0, sizeof(*out));
    const char *code = str(cJSON_GetObjectItemCaseSensitive(root, "activation"), "code");
    cJSON *ws = cJSON_GetObjectItemCaseSensitive(root, "websocket");
    const char *url = str(ws, "url"), *token = str(ws, "token");
    cJSON *version = cJSON_GetObjectItemCaseSensitive(ws, "version");
    if (strlen(code)==6 && strspn(code, "0123456789")==6) {
        memcpy(out->code, code, 7);
        status = GB_BIND;
    } else if (endpoint(url, "wss://") && strlen(url) < sizeof(out->url) &&
               (*token || !cJSON_HasObjectItem(ws,"token")) && strlen(token) < sizeof(out->token) && !strpbrk(token, " \t\r\n") &&
               (!version || cJSON_GetNumberValue(version) == 1)) {
        strcpy(out->token, token);
        strcpy(out->url, url);
        cJSON *time = cJSON_GetObjectItemCaseSensitive(root, "server_time");
        cJSON *zone = cJSON_GetObjectItemCaseSensitive(time, "timezone_offset");
        if (cJSON_IsNumber(zone) && zone->valueint >= -720 && zone->valueint <= 840)
            out->zone_minutes = zone->valueint;
        status = *token ? GB_READY : GB_REUSE;
    }
    cJSON_Delete(root);
    return status;
}

static const char tools[] =
    "{\"tools\":[{\"name\":\"self.audio_speaker.set_volume\",\"description\":\"Set volume\","
    "\"inputSchema\":{\"type\":\"object\",\"properties\":{\"volume\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":100}},\"required\":[\"volume\"]}},"
    "{\"name\":\"self.screen.set_brightness\",\"description\":\"Set brightness\","
    "\"inputSchema\":{\"type\":\"object\",\"properties\":{\"brightness\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":100}},\"required\":[\"brightness\"]}},"
    "{\"name\":\"self.get_device_status\",\"description\":\"Read battery and display status\","
    "\"inputSchema\":{\"type\":\"object\",\"properties\":{}}}]}";

static gb_event_t rpc(gb_device_t *d, const cJSON *m, char *reply, size_t size)
{
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(m, "id");
    if (!cJSON_IsNumber(id) && !cJSON_IsString(id)) return GB_NONE;
    const char *method = str(m, "method");
    const char *result = NULL;
    const char *error = "{\"code\":-32602,\"message\":\"Unsupported call\"}";
    char status[240];
    gb_event_t event = GB_NONE;
    if (!strcmp(method, "initialize"))
        result = "{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{\"tools\":{}},"
                 "\"serverInfo\":{\"name\":\"grok-board\",\"version\":\"0.1\"}}";
    else if (!strcmp(method, "tools/list")) result = tools;
    else if (!strcmp(method, "tools/call")) {
        cJSON *params = cJSON_GetObjectItemCaseSensitive(m, "params");
        const char *name = str(params, "name");
        cJSON *args = cJSON_GetObjectItemCaseSensitive(params, "arguments");
        bool audio = !strcmp(name,"self.audio_speaker.set_volume");
        if (audio || !strcmp(name,"self.screen.set_brightness")) {
            cJSON *value = cJSON_GetObjectItemCaseSensitive(args, audio ? "volume" : "brightness");
            if (cJSON_IsNumber(value) && value->valuedouble == value->valueint &&
                value->valueint >= (audio ? 0 : 1) && value->valueint <= 100) {
                if (audio && d->set_volume && !d->set_volume(value->valueint)) {
                    // A partial I2C failure may already have changed the gain.
                    d->set_volume(d->volume);
                    error = "{\"code\":-32603,\"message\":\"Speaker level not confirmed\"}";
                } else {
                    if (audio) d->volume = value->valueint;
                    else d->brightness = value->valueint;
                    result = "{\"content\":[{\"type\":\"text\",\"text\":\"ok\"}]}";
                    event = GB_CHANGED;
                }
            }
        } else if (!strcmp(name, "self.get_device_status")) {
            char estimate[24]="unknown";
            if (d->screen.battery>=0 && d->screen.battery<=100)
                snprintf(estimate,sizeof(estimate),"~%d%%",d->screen.battery);
            snprintf(status, sizeof(status),
                     "{\"content\":[{\"type\":\"text\",\"text\":\"Battery %s, charging unknown, volume %d, brightness %d\"}]}",
                     estimate, d->volume, d->brightness);
            result = status;
        }
    }
    char *encoded_id = cJSON_PrintUnformatted(id);
    if (!encoded_id) return GB_NONE;
    int len = snprintf(reply, size,
                       "{\"type\":\"mcp\",\"payload\":{\"jsonrpc\":\"2.0\",\"id\":%s,\"%s\":%s}}",
                       encoded_id, result ? "result" : "error",
                       result ? result : error);
    cJSON_free(encoded_id);
    if (len < 0 || (size_t)len >= size) reply[0]=0;
    return event;
}

gb_event_t gb_message(gb_device_t *d, const char *json, char *reply, size_t size)
{
    if (!size) return GB_NONE;
    *reply = 0;
    gb_event_t event = GB_NONE;
    cJSON *o = cJSON_ParseWithOpts(json, NULL, true);
    const char *type = str(o, "type");
    if (!strcmp(type, "hello") && !strcmp(str(o,"transport"), "websocket")) {
        cJSON *audio = cJSON_GetObjectItemCaseSensitive(o, "audio_params");
        if (!strcmp(str(audio, "format"), "opus") &&
            cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(o,"version")) == 1 &&
            cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(audio,"channels")) == 1 &&
            cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(audio,"frame_duration")) == 60 &&
            cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(audio,"sample_rate")) == 24000)
            event = GB_HELLO_OK;
    } else if (!strcmp(type,"caption")) {
        const cJSON *id=cJSON_GetObjectItemCaseSensitive(o,"turn_id");
        const char *role=str(o,"role");
        const char *text=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o,"text"));
        bool assistant=!strcmp(role,"assistant");
        if ((assistant || !strcmp(role,"user")) && cJSON_IsNumber(id) &&
            id->valueint>0 && id->valuedouble==id->valueint &&
            gb_caption(&d->screen.captions,(uint32_t)id->valueint,assistant,text)) event=GB_DISPLAY;
    } else if (!strcmp(type,"stt")) {
        const char *text=str(o,"text");
        if (*text && gb_caption(&d->screen.captions,0,false,text)) event=GB_DISPLAY;
    } else if (!strcmp(type,"tts")) {
        const char *state=str(o,"state");
        if (!strcmp(state,"start")) event=GB_TTS_START;
        else if (!strcmp(state,"stop")) event=GB_TTS_STOP;
        else if (!strcmp(state,"sentence_start") && *str(o,"text") &&
                 gb_caption(&d->screen.captions,0,true,str(o,"text"))) event=GB_DISPLAY;
    } else if (!strcmp(type,"llm")) {
        d->screen.emotion = gb_emotion_index(str(o, "emotion"));
        event = GB_DISPLAY;
    } else if (!strcmp(type, "settings")) {
        cJSON *wake = cJSON_GetObjectItemCaseSensitive(o, "wake");
        gb_wake_t next_wake=d->wake;
        gb_skin_t next_skin=d->screen.skin;
        bool valid_skin = !cJSON_GetObjectItemCaseSensitive(o,"skin") ||
                          gb_skin_parse(str(o,"skin"),&next_skin);
        bool valid_wake = !wake || gb_apply_wake(&next_wake,str(wake,"mode"),str(wake,"model"),d->models);
        if (valid_wake && valid_skin) {
            d->wake=next_wake;
            d->screen.skin=next_skin;
            snprintf(reply,size,"{\"type\":\"settings_ack\",\"ok\":true}");
            event=GB_CHANGED;
        } else {
            snprintf(reply,size,"{\"type\":\"settings_ack\",\"ok\":false,\"error\":\"%s\"}",
                     valid_skin ? "wake unavailable" : "skin unavailable");
        }
    } else if (!strcmp(type, "mcp")) {
        event = rpc(d, cJSON_GetObjectItemCaseSensitive(o,"payload"), reply, size);
    } else if (!strcmp(type, "ping")) {
        snprintf(reply, size, "{\"type\":\"pong\"}");
    }
    cJSON_Delete(o);
    return event;
}

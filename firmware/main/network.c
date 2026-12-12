#include "board.h"
#include "board_config.h"
#include "cJSON.h"
#include "esp_check.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_mac.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "nvs_flash.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static const char *TAG = "network";
static nvs_handle_t config;
static atomic_bool online, joining, associated, clock_started;
static atomic_int reason;
static int last_http;
char gb_device_id[18], gb_client_id[33];

// Keep the 290-byte legacy profile and its server. The second record holds
// credentials only. Neither selecting Wi-Fi nor testing it can issue a token.
typedef struct { char ssid[33], password[65]; } wifi_keys_t;
typedef struct { char url[256], token[512]; } cached_t;
_Static_assert(sizeof(gb_network_t)==290 && sizeof(wifi_keys_t)==98, "NVS layout");
static wifi_keys_t profiles[2], candidate;
#ifdef GB_OWNER_OTA
static char initial_ota[sizeof(((gb_network_t *)0)->ota)]=GB_OWNER_OTA;
#else
static char initial_ota[sizeof(((gb_network_t *)0)->ota)];
#endif
static uint8_t count, preferred, current, target;
static atomic_bool pending, stopped, lost_ip;
static bool radio_started;

bool wifi_up(void) { return online; }

static void wifi_event(void *arg, esp_event_base_t source, int32_t event, void *data)
{
    if (source==IP_EVENT && event==IP_EVENT_STA_GOT_IP && associated && !lost_ip) {
        online=true;
        joining=false;
        ESP_LOGI(TAG, "station IP acquired");
    } else if (source==IP_EVENT && event==IP_EVENT_STA_LOST_IP && online) {
        lost_ip=true;
        clock_started=false;
        online=false;
        ESP_LOGW(TAG, "station IP lost");
    } else if (source==WIFI_EVENT && event==WIFI_EVENT_STA_CONNECTED && joining) {
        associated=true;
        ESP_LOGI(TAG, "station associated");
    } else if (source==WIFI_EVENT && event==WIFI_EVENT_STA_DISCONNECTED) {
        const wifi_event_sta_disconnected_t *d=data;
        reason=d ? d->reason : 0;
        associated=false;
        clock_started=false;
        online=false;
        joining=false;
        ESP_LOGW(TAG, "station disconnected reason=%d", (int)reason);
    } else if (source==WIFI_EVENT && event==WIFI_EVENT_STA_STOP) {
        stopped=true;
    }
}

static bool valid_keys(const wifi_keys_t *keys)
{
    return keys->ssid[0] && !keys->ssid[32] && !keys->password[63] &&
           !keys->password[64] && strlen(keys->password)>=8;
}

#if defined(GB_IMPORT_LOCAL_WIFI) && defined(GB_OWNER_OTA)
// An owner build can reuse a saved WPA profile from this same device.
// Never import the old server, identity, token or any data from a host.
static esp_err_t import_wifi(gb_network_t *net)
{
    nvs_handle_t previous;
    if (nvs_open("wifi",NVS_READONLY,&previous)!=ESP_OK) return ESP_OK;
    wifi_keys_t keys={0};
    size_t name=sizeof(keys.ssid), pass=sizeof(keys.password);
    bool ok=nvs_get_str(previous,"ssid",keys.ssid,&name)==ESP_OK &&
            nvs_get_str(previous,"password",keys.password,&pass)==ESP_OK && valid_keys(&keys);
    nvs_close(previous);
    if (!ok) return ESP_OK;
    memcpy(net,&keys,sizeof(keys));
    strcpy(net->ota,initial_ota);
    ESP_RETURN_ON_ERROR(nvs_set_blob(config,"profile",net,sizeof(*net)),TAG,"local profile");
    ESP_RETURN_ON_ERROR(nvs_commit(config),TAG,"commit profile");
    profiles[0]=keys;
    count=1;
    return ESP_OK;
}
#endif

static esp_err_t load_profiles(gb_network_t *net)
{
    count=0;
    preferred=0;
    size_t bytes=sizeof(*net);
    esp_err_t err=nvs_get_blob(config,"profile",net,&bytes);
    if (err==ESP_ERR_NVS_NOT_FOUND) {
        // A missing primary profile must never unlock a paired server.
        bytes=0;
        if (nvs_get_blob(config,"ticket",NULL,&bytes)!=ESP_ERR_NVS_NOT_FOUND) return ESP_FAIL;
        *net=(gb_network_t){0};
#if defined(GB_IMPORT_LOCAL_WIFI) && defined(GB_OWNER_OTA)
        if (!gb_ota_url(initial_ota)) return ESP_FAIL;
        return import_wifi(net);
#else
        return ESP_OK;
#endif
    }
    if (err!=ESP_OK || bytes!=sizeof(*net) || net->ota[sizeof(net->ota)-1] ||
        !gb_ota_url(net->ota)) return ESP_FAIL;
    memcpy(&profiles[0],net,sizeof(wifi_keys_t));
    if (!valid_keys(&profiles[0])) return ESP_FAIL;
    count=1;
    bytes=sizeof(profiles[1]);
    if (nvs_get_blob(config,"wifi2",&profiles[1],&bytes)==ESP_OK &&
        bytes==sizeof(profiles[1]) && valid_keys(&profiles[1]) &&
        strcmp(profiles[0].ssid,profiles[1].ssid)) {
        count=2;
        uint8_t last;
        if (nvs_get_u8(config,"last_wifi",&last)==ESP_OK && last==2) preferred=1;
    }
    return ESP_OK;
}

static esp_err_t serve_form(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, gb_setup_page);
}

static esp_err_t serve_count(httpd_req_t *req)
{
    httpd_resp_set_type(req,"application/json");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    return httpd_resp_sendstr(req, count==2 ? "2" : count==1 ? "1" : "0");
}

static bool field(cJSON *json, const char *key, char *out, size_t max, size_t min)
{
    const char *value=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json,key));
    if (!value || strlen(value)<min || strlen(value)>=max) return false;
    strcpy(out,value);
    return true;
}

static const char *parse_form(const char *body)
{
    char slot[2];
    wifi_keys_t keys={0};
    cJSON *json=cJSON_ParseWithOpts(body,NULL,true);
    // A configured board accepts only Wi-Fi fields. Never expose or replace
    // its discovery endpoint, even if a client manually submits an extra field.
#ifdef GB_OWNER_OTA
    const bool need_origin=false;
#else
    const bool need_origin=!count;
#endif
    bool valid=cJSON_IsObject(json) && cJSON_GetArraySize(json)==(need_origin ? 4 : 3) &&
               field(json,"slot",slot,sizeof(slot),1) &&
               (slot[0]=='1' || (slot[0]=='2' && count)) &&
               field(json,"ssid",keys.ssid,sizeof(keys.ssid),1) &&
               field(json,"password",keys.password,64,8) &&
               (!need_origin || (field(json,"ota",initial_ota,sizeof(initial_ota),1) && gb_ota_url(initial_ota)));
    cJSON_Delete(json);
    if (!valid) return GB_PORTAL_CHECK;
    uint8_t index=slot[0]-'1';
    if ((index^1)<count && !strcmp(profiles[index^1].ssid,keys.ssid)) return GB_PORTAL_DUPLICATE;
    candidate=keys;
    target=index;
    return NULL;
}

static esp_err_t configure(httpd_req_t *req)
{
    httpd_resp_set_type(req,"text/plain; charset=utf-8");
    char body[768], mime[24];
    if (pending || req->content_len>=sizeof(body) ||
        httpd_req_get_hdr_value_str(req,"Content-Type",mime,sizeof(mime))!=ESP_OK ||
        strcmp(mime,"application/json")) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,GB_PORTAL_BAD);
    size_t have=0;
    while (have<req->content_len) {
        int n=httpd_req_recv(req,body+have,req->content_len-have);
        if (n<=0) return ESP_FAIL;
        have+=n;
    }
    body[have]=0;
    if (strlen(body)!=have || strstr(body,"\\u0000"))
        return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,GB_PORTAL_BAD);
    const char *error=parse_form(body);
    if (error) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,error);
    // Single HTTP worker. Hand the candidate to app_main only after the reply.
    esp_err_t sent=httpd_resp_sendstr(req,GB_PORTAL_SAVED);
    if (sent==ESP_OK) pending=true;
    return sent;
}

void request_setup(void)
{
    if (nvs_set_u8(config,"setup",1)==ESP_OK && nvs_commit(config)==ESP_OK) esp_restart();
}

// Keep each settings update atomic, even if a model cannot be used.
bool save_preferences(gb_wake_t wake, gb_skin_t skin)
{
    uint16_t prefs=((uint16_t)skin<<8) | (uint8_t)wake;
    return nvs_set_u16(config,"prefs",prefs)==ESP_OK && nvs_commit(config)==ESP_OK;
}

void restore_preferences(gb_device_t *dev, bool audio_ready)
{
    uint8_t wake;
    uint16_t prefs;
    if (nvs_get_u16(config,"prefs",&prefs)==ESP_OK) {
        if ((prefs>>8)<GB_SKIN_COUNT) dev->screen.skin=(gb_skin_t)(prefs>>8);
        wake=(uint8_t)prefs;
    } else if (nvs_get_u8(config,"wake",&wake)!=ESP_OK) return;
    if (audio_ready && (!wake || ((wake==GB_WAKE_HI || wake==GB_WAKE_XIAOZHI || wake==GB_WAKE_LOCAL) && (dev->models & wake))))
        dev->wake=(gb_wake_t)wake;
}

static void remember_connection(void);
const char *wifi_status(void)
{
    if (associated) return GB_WIFI_NO_IP;
    switch (reason) {
    case WIFI_REASON_NO_AP_FOUND:
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD: return GB_WIFI_NOT_FOUND;
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT: return GB_WIFI_AUTH;
    default: return GB_WIFI_TIMEOUT;
    }
}

const char *server_status(void)
{
    if (!online) return wifi_status();
    return last_http < 0 ? GB_HTTPS_FAILED : GB_SERVER_FAILED;
}

typedef struct {
    char body[2048];
    size_t used;
    bool overflow;
} response_t;

// Both HTTP operations run synchronously in app_main, never in the AP worker.
static response_t result;

static esp_err_t receive(esp_http_client_event_t *event)
{
    response_t *r=event->user_data;
    if (event->event_id==HTTP_EVENT_ON_DATA) {
        if (event->data_len<0 || (size_t)event->data_len>=sizeof(r->body)-r->used) {
            r->overflow=true;
            return ESP_FAIL;
        }
        memcpy(r->body+r->used,event->data,event->data_len);
        r->used+=event->data_len;
    }
    return ESP_OK;
}

static int post(const char *url, const char *body, response_t *r)
{
    last_http=-1;
    *r=(response_t){0};
    esp_http_client_config_t http = {.url=url,.method=HTTP_METHOD_POST,.timeout_ms=6000,
        .disable_auto_redirect=true,.crt_bundle_attach=esp_crt_bundle_attach,.user_data=r,.event_handler=receive};
    esp_http_client_handle_t client=esp_http_client_init(&http);
    if (!client) return -1;
    int code=-1;
    if (esp_http_client_set_header(client,"Device-Id",gb_device_id)==ESP_OK &&
        esp_http_client_set_header(client,"Client-Id",gb_client_id)==ESP_OK &&
        esp_http_client_set_header(client,"Activation-Version","1")==ESP_OK &&
        esp_http_client_set_header(client,"Content-Type","application/json")==ESP_OK &&
        esp_http_client_set_post_field(client,body,strlen(body))==ESP_OK &&
        esp_http_client_perform(client)==ESP_OK && !r->overflow)
        code=esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    last_http=code;
    return code;
}

bool request_access(const gb_network_t *net, gb_access_t *access, gb_screen_t *screen, void (*pair_tick)(void))
{
    static const char *metadata="{\"language\":\"" GB_LANGUAGE "\",\"board\":{\"type\":\"" BOARD_NAME "\"},\"application\":{\"version\":\"0.2.0-alpha.1\"}}";
    if (post(net->ota,metadata,&result)!=200) return false;
    gb_activation_t type = gb_access_parse(access,result.body);
    if (type==GB_BIND) {
        strcpy(screen->title,GB_PAIR);
        strcpy(screen->detail,access->code);
        pair_tick();
        panel_draw(screen);
        char url[208];
        snprintf(url,sizeof(url),"%sactivate",net->ota);
        uint32_t started=now_ms();
        while (online && now_ms()-started<300000) {
            for (int i=0;i<30 && online;i++) {
                pair_tick();
                vTaskDelay(pdMS_TO_TICKS(100));
            }
            if (!online) return false;
            int status=post(url,"{}",&result);
            if (status==202) continue;
            if (status!=200 || post(net->ota,metadata,&result)!=200) return false;
            type=gb_access_parse(access,result.body);
            break;
        }
    }
    if ((type!=GB_REUSE && type!=GB_READY) || !gb_same_origin(net->ota,access->url)) return false;
    // The gateway returns the token only once. Bind it to the complete endpoint.
    cached_t cached = {0};
    if (type==GB_READY) {
        strcpy(cached.url,access->url);
        strcpy(cached.token,access->token);
        if (nvs_set_blob(config,"ticket",&cached,sizeof(cached))!=ESP_OK || nvs_commit(config)!=ESP_OK)
            return false;
        remember_connection();
        return true;
    }
    size_t len=sizeof(cached);
    if (nvs_get_blob(config,"ticket",&cached,&len)!=ESP_OK || len!=sizeof(cached) ||
        cached.url[255] || cached.token[511] || !*cached.token || strcmp(cached.url,access->url) ||
        strpbrk(cached.token," \r\n\t")) return false;
    strcpy(access->token,cached.token);
    remember_connection();
    return true;
}

// A timed-out association can still be active inside the driver. Drain the
// STA_STOP event before configuring another SSID, even if DHCP never replied.
static bool start_station(void (*tick)(void))
{
    if (radio_started && (joining || associated || lost_ip)) {
        stopped=false;
        if (esp_wifi_stop()!=ESP_OK) return false;
        radio_started=false;
    }
    if (radio_started) return true;
    for (unsigned i=0;i<20 && !stopped;i++) {
        tick();
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    // A dropped STOP notification must not keep the app waiting forever.
    // esp_wifi_stop already returned ESP_OK. The driver gates the restart.
    if (!stopped) ESP_LOGW(TAG,"station stop event timeout");
    joining=associated=lost_ip=clock_started=online=false;
    radio_started=esp_wifi_start()==ESP_OK;
    return radio_started;
}

static bool join(const wifi_keys_t *keys, void (*tick)(void))
{
    if (!start_station(tick)) return false;
    wifi_config_t sta={0};
    memcpy(sta.sta.ssid,keys->ssid,sizeof(sta.sta.ssid));
    memcpy(sta.sta.password,keys->password,sizeof(sta.sta.password));
    sta.sta.threshold.authmode=WIFI_AUTH_WPA2_PSK;
    reason=0;
    if (esp_wifi_set_config(WIFI_IF_STA,&sta)!=ESP_OK) return false;
    joining=true;
    if (esp_wifi_connect()!=ESP_OK) joining=false;
    // Allow extra time for DHCP only once associated. Never overlap attempts.
    for (unsigned i=0;i<360 && joining && !online;i++) {
        if (i>=120 && !associated) break;
        tick();
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    return online;
}

bool ensure_wifi(void (*tick)(void))
{
    for (uint8_t i=0;i<count && !online;i++) {
        uint8_t slot=preferred^i;
        ESP_LOGI(TAG,"trying slot=%u",(unsigned)slot+1);
        current=slot; // DHCP can still complete during the retry delay.
        if (join(&profiles[slot],tick)) break;
    }
    if (online && !clock_started) clock_started=(esp_netif_sntp_start()==ESP_OK);
    return online;
}

// Only an authenticated OTA response can promote a network. An outage at
// the server never changes the preferred slot or triggers Wi-Fi scanning.
static void remember_connection(void)
{
    if (!online || preferred==current) return;
    preferred=current;
    if (nvs_set_u8(config,"last_wifi",current+1)!=ESP_OK || nvs_commit(config)!=ESP_OK)
        ESP_LOGW(TAG,"slot preference only in RAM");
    ESP_LOGI(TAG,"connected slot=%u",(unsigned)current+1);
}

static bool test_endpoint(const char *url)
{
    // GET checks the gateway without sending credentials or consuming the
    // one-time token returned by the activation POST.
    result=(response_t){0};
    esp_http_client_config_t http={.url=url,.method=HTTP_METHOD_GET,.timeout_ms=6000,
        .disable_auto_redirect=true,.crt_bundle_attach=esp_crt_bundle_attach,.user_data=&result,.event_handler=receive};
    esp_http_client_handle_t client=esp_http_client_init(&http);
    if (!client) return false;
    bool ok=esp_http_client_perform(client)==ESP_OK && !result.overflow &&
            esp_http_client_get_status_code(client)==200 && result.used==strlen(result.body);
    esp_http_client_cleanup(client);
    if (!ok) return false;
    cJSON *json=cJSON_ParseWithOpts(result.body,NULL,true);
    const char *protocol=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json,"protocol"));
    ok=protocol && !strcmp(protocol,"xiaozhi") && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json,"ok"));
    cJSON_Delete(json);
    return ok;
}

static const char *validate_candidate(const gb_network_t *net)
{
    if (!join(&candidate,power_tick)) return wifi_status();
    if (esp_netif_sntp_start()!=ESP_OK) return GB_CLOCK_FAILED;
    for (int i=0;i<120 && online && time(NULL)<1700000000;i++) {
        power_tick();
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (!online) return wifi_status();
    if (time(NULL)<1700000000) return GB_CLOCK_FAILED;
    gb_network_t primary=*net;
    if (!count) strcpy(primary.ota,initial_ota);
    if (!gb_ota_url(primary.ota)) return GB_HTTPS_FAILED;
    if (!test_endpoint(primary.ota) || !online) return GB_HTTPS_FAILED;
    if (target<count && !memcmp(&profiles[target],&candidate,sizeof(candidate))) return NULL;
    memcpy(&primary,&candidate,sizeof(candidate));
    esp_err_t err=target==0 ? nvs_set_blob(config,"profile",&primary,sizeof(primary))
                            : nvs_set_blob(config,"wifi2",&candidate,sizeof(candidate));
    return err==ESP_OK && nvs_commit(config)==ESP_OK ? NULL : GB_STORAGE_FAILED;
}

static esp_err_t setup_portal(const gb_network_t *net)
{
    if (!esp_netif_create_default_wifi_ap()) return ESP_FAIL;
    wifi_config_t ap={.ap={.ssid=GB_SETUP_SSID,.channel=6,.max_connection=1,.authmode=WIFI_AUTH_WPA2_PSK}};
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_AP),TAG,"AP mode");
    snprintf((char*)ap.ap.password,sizeof(ap.ap.password),"%08lu",(unsigned long)esp_random()%100000000);
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_AP,&ap),TAG,"AP config");
    ESP_RETURN_ON_ERROR(esp_wifi_start(),TAG,"AP start");
    httpd_handle_t server;
    httpd_config_t http=HTTPD_DEFAULT_CONFIG();
    http.stack_size=6144;
    ESP_RETURN_ON_ERROR(httpd_start(&server,&http),TAG,"setup page");
    httpd_uri_t form={.uri="/",.method=HTTP_GET,.handler=serve_form};
    httpd_uri_t slots={.uri="/slots",.method=HTTP_GET,.handler=serve_count};
    httpd_uri_t save={.uri="/",.method=HTTP_POST,.handler=configure};
    ESP_RETURN_ON_ERROR(httpd_register_uri_handler(server,&form),TAG,"form");
    ESP_RETURN_ON_ERROR(httpd_register_uri_handler(server,&slots),TAG,"slots");
    ESP_RETURN_ON_ERROR(httpd_register_uri_handler(server,&save),TAG,"save");
    static gb_screen_t screen={.battery=-1};
    for (unsigned i=0;i<120 && !pending;i++) {
        snprintf(screen.title,sizeof(screen.title),"%s",i%3==0 ? GB_SETUP_SSID : (i%3==1 ? GB_WIFI_KEY : GB_WIFI_ADDRESS));
        snprintf(screen.detail,sizeof(screen.detail),"%s",i%3==2 ? "192.168.4.1" : (i%3==1 ? (char*)ap.ap.password : GB_WIFI_JOIN));
        panel_draw(&screen);
        power_tick();
        for (int j=0;j<25 && !pending;j++) vTaskDelay(pdMS_TO_TICKS(100));
    }
    // Never serve credentials or a configuration form on the home network.
    vTaskDelay(pdMS_TO_TICKS(700));
    ESP_RETURN_ON_ERROR(httpd_stop(server),TAG,"close setup");
    if (pending) {
        snprintf(screen.title,sizeof(screen.title),"%s",GB_SETUP_VERIFY);
        screen.detail[0]=0;
        panel_draw(&screen);
        const char *error=GB_NETWORK_FAILED;
        if (esp_wifi_stop()==ESP_OK && esp_wifi_set_mode(WIFI_MODE_STA)==ESP_OK)
            error=validate_candidate(net);
        snprintf(screen.title,sizeof(screen.title),"%s",error ? GB_SETUP_REJECTED : GB_SETUP_SAVED);
        snprintf(screen.detail,sizeof(screen.detail),"%s",error ? error : "");
        panel_draw(&screen);
        vTaskDelay(pdMS_TO_TICKS(error ? 5000 : 2200));
    }
    esp_restart();
    return ESP_OK;
}

static esp_err_t restore_client(void)
{
    size_t len=sizeof(gb_client_id);
    esp_err_t err=nvs_get_str(config,"client",gb_client_id,&len);
    if (err==ESP_ERR_NVS_NOT_FOUND) {
        // Never synthesize a replacement identity for an existing ticket.
        size_t bytes=0;
        if (nvs_get_blob(config,"ticket",NULL,&bytes)!=ESP_ERR_NVS_NOT_FOUND) return ESP_FAIL;
        for (size_t i=0;i<32;i+=8)
            snprintf(gb_client_id+i,9,"%08lx",(unsigned long)esp_random());
        ESP_RETURN_ON_ERROR(nvs_set_str(config,"client",gb_client_id),TAG,"identity");
        ESP_RETURN_ON_ERROR(nvs_commit(config),TAG,"identity");
    } else if (err!=ESP_OK || len!=sizeof(gb_client_id) || gb_client_id[32] ||
               strspn(gb_client_id,"0123456789abcdef")!=32) return ESP_FAIL;
    return ESP_OK;
}

esp_err_t wifi_setup(gb_network_t *net, bool reset)
{
    // Never erase the shared NVS partition, even if initialization fails.
    ESP_RETURN_ON_ERROR(nvs_flash_init(),TAG,"NVS");
    ESP_RETURN_ON_ERROR(nvs_open("grom",NVS_READWRITE,&config),TAG,"namespace");
    ESP_RETURN_ON_ERROR(load_profiles(net),TAG,"profiles");
    ESP_RETURN_ON_ERROR(restore_client(),TAG,"identity");
    uint8_t setup=0;
    if (nvs_get_u8(config,"setup",&setup)==ESP_OK && setup) {
        ESP_RETURN_ON_ERROR(nvs_set_u8(config,"setup",0),TAG,"setup");
        ESP_RETURN_ON_ERROR(nvs_commit(config),TAG,"setup");
        reset=true;
    }
    ESP_RETURN_ON_ERROR(esp_netif_init(),TAG,"netif");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(),TAG,"event loop");
    esp_log_level_set("wifi",ESP_LOG_WARN);
    wifi_init_config_t wifi=WIFI_INIT_CONFIG_DEFAULT();
    wifi.nvs_enable=false;
    ESP_RETURN_ON_ERROR(esp_wifi_init(&wifi),TAG,"Wi-Fi");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM),TAG,"RAM");
    if (!esp_netif_create_default_wifi_sta()) return ESP_FAIL;
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_STA_CONNECTED,wifi_event,NULL),TAG,"connected");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,wifi_event,NULL),TAG,"disconnect");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_STA_STOP,wifi_event,NULL),TAG,"stop");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,wifi_event,NULL),TAG,"IP");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_LOST_IP,wifi_event,NULL),TAG,"lost IP");
    uint8_t mac[6];
    ESP_RETURN_ON_ERROR(esp_read_mac(mac,ESP_MAC_WIFI_STA),TAG,"MAC");
    snprintf(gb_device_id,sizeof(gb_device_id),"%02x:%02x:%02x:%02x:%02x:%02x",
        mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
    esp_sntp_config_t time=ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    time.start=false;
    ESP_RETURN_ON_ERROR(esp_netif_sntp_init(&time),TAG,"clock");
    stopped=true;
    if (reset || !count) return setup_portal(net);
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA),TAG,"station");
    return ESP_OK;
}

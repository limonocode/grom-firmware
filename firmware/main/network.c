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

static const char *TAG = "network";
static nvs_handle_t config;
static atomic_bool online;
char gb_device_id[18], gb_client_id[33];

bool wifi_up(void) { return online; }

static void wifi_event(void *arg, esp_event_base_t source, int32_t event, void *data)
{
    if (source == IP_EVENT && event == IP_EVENT_STA_GOT_IP) online = true;
    if (source == WIFI_EVENT && event == WIFI_EVENT_STA_DISCONNECTED) online = false;
}

static esp_err_t serve_form(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, gb_setup_page);
}

static bool field(cJSON *json, const char *key, char *out, size_t max, size_t min)
{
    const char *value = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(json,key));
    if (!value || strlen(value)<min || strlen(value)>=max) return false;
    strcpy(out,value);
    return true;
}

static esp_err_t configure(httpd_req_t *req)
{
    httpd_resp_set_type(req,"text/plain; charset=utf-8");
    char body[768], mime[24];
    if (req->content_len>=sizeof(body) ||
        httpd_req_get_hdr_value_str(req,"Content-Type",mime,sizeof(mime))!=ESP_OK ||
        strcmp(mime,"application/json")) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,GB_PORTAL_BAD);
    int have=0;
    while (have < req->content_len) {
        int n=httpd_req_recv(req,body+have,req->content_len-have);
        if (n<=0) return ESP_FAIL;
        have+=n;
    }
    body[have]=0;
    gb_network_t net = {0};
    cJSON *json = cJSON_ParseWithOpts(body,NULL,true);
    bool valid = field(json,"ssid",net.ssid,sizeof(net.ssid),1) &&
                 field(json,"password",net.password,64,8) &&
                 field(json,"ota",net.ota,sizeof(net.ota),1) && gb_ota_url(net.ota);
    cJSON_Delete(json);
    if (!valid) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,GB_PORTAL_CHECK);
    if (nvs_set_blob(config,"profile",&net,sizeof(net))!=ESP_OK || nvs_commit(config)!=ESP_OK)
        return httpd_resp_send_err(req,HTTPD_500_INTERNAL_SERVER_ERROR,GB_PORTAL_FAILED);
    httpd_resp_sendstr(req,GB_PORTAL_SAVED);
    vTaskDelay(pdMS_TO_TICKS(700));
    esp_restart();
    return ESP_OK;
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
    if (audio_ready && (!wake || ((wake==GB_WAKE_HI || wake==GB_WAKE_XIAOZHI) && (dev->models & wake))))
        dev->wake=(gb_wake_t)wake;
}

static esp_err_t setup_portal(void)
{
    if (!esp_netif_create_default_wifi_ap()) return ESP_FAIL;
    wifi_config_t ap = {.ap={.ssid=GB_SETUP_SSID, .channel=6, .max_connection=1, .authmode=WIFI_AUTH_WPA2_PSK}};
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_AP), TAG, "AP mode");
    snprintf((char*)ap.ap.password,sizeof(ap.ap.password),"%08lu",(unsigned long)esp_random()%100000000);
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_AP,&ap), TAG, "AP config");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "AP start");
    httpd_handle_t server;
    httpd_config_t http = HTTPD_DEFAULT_CONFIG();
    http.stack_size=6144;
    ESP_RETURN_ON_ERROR(httpd_start(&server,&http), TAG, "setup page");
    httpd_uri_t form = {.uri="/",.method=HTTP_GET,.handler=serve_form};
    httpd_uri_t save = {.uri="/",.method=HTTP_POST,.handler=configure};
    ESP_RETURN_ON_ERROR(httpd_register_uri_handler(server,&form), TAG, "form");
    ESP_RETURN_ON_ERROR(httpd_register_uri_handler(server,&save), TAG, "save");
    gb_screen_t screen = {.title=GB_SETUP_SSID,.battery=-1};
    for (unsigned i=0;i<120;i++) {
        snprintf(screen.title,sizeof(screen.title),"%s",i%3==0 ? GB_SETUP_SSID : (i%3==1 ? GB_WIFI_KEY : GB_WIFI_ADDRESS));
        snprintf(screen.detail,sizeof(screen.detail),"%s",i%3==2 ? "192.168.4.1" : (i%3==1 ? (char*)ap.ap.password : GB_WIFI_JOIN));
        panel_draw(&screen);
        vTaskDelay(pdMS_TO_TICKS(2500));
    }
    esp_restart();
    return ESP_OK;
}

esp_err_t wifi_setup(gb_network_t *net, bool reset)
{
    // Never erase the shared NVS partition, even if initialization fails.
    ESP_RETURN_ON_ERROR(nvs_flash_init(),TAG,"NVS");
    ESP_RETURN_ON_ERROR(nvs_open("grom",NVS_READWRITE,&config),TAG,"namespace");
    ESP_RETURN_ON_ERROR(esp_netif_init(),TAG,"netif");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(),TAG,"event loop");
    esp_log_level_set("wifi",ESP_LOG_WARN);
    wifi_init_config_t wifi = WIFI_INIT_CONFIG_DEFAULT();
    wifi.nvs_enable=false;
    ESP_RETURN_ON_ERROR(esp_wifi_init(&wifi),TAG,"Wi-Fi");
    ESP_RETURN_ON_ERROR(esp_wifi_set_storage(WIFI_STORAGE_RAM),TAG,"RAM");
    uint8_t setup=0;
    if (nvs_get_u8(config,"setup",&setup)==ESP_OK && setup) {
        ESP_RETURN_ON_ERROR(nvs_set_u8(config,"setup",0),TAG,"setup");
        ESP_RETURN_ON_ERROR(nvs_commit(config),TAG,"setup");
        reset=true;
    }
    size_t bytes = sizeof(*net);
    if (reset || nvs_get_blob(config,"profile",net,&bytes)!=ESP_OK || bytes!=sizeof(*net) ||
        net->ota[sizeof(net->ota)-1] || !gb_ota_url(net->ota)) return setup_portal();

    if (!esp_netif_create_default_wifi_sta()) return ESP_FAIL;
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,wifi_event,NULL),TAG,"disconnect");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,wifi_event,NULL),TAG,"IP");
    wifi_config_t sta = {0};
    memcpy(sta.sta.ssid,net->ssid,sizeof(sta.sta.ssid));
    memcpy(sta.sta.password,net->password,sizeof(sta.sta.password));
    sta.sta.threshold.authmode=WIFI_AUTH_WPA2_PSK;
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA),TAG,"station");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA,&sta),TAG,"network");
    ESP_RETURN_ON_ERROR(esp_wifi_start(),TAG,"start");
    uint8_t mac[6];
    ESP_RETURN_ON_ERROR(esp_read_mac(mac,ESP_MAC_WIFI_STA),TAG,"MAC");
    snprintf(gb_device_id,sizeof(gb_device_id),"%02x:%02x:%02x:%02x:%02x:%02x",
        mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
    size_t len=sizeof(gb_client_id);
    esp_err_t err=nvs_get_str(config,"client",gb_client_id,&len);
    if (err==ESP_ERR_NVS_NOT_FOUND) {
        for (size_t i=0;i<32;i+=8)
            snprintf(gb_client_id+i,9,"%08lx",(unsigned long)esp_random());
        ESP_RETURN_ON_ERROR(nvs_set_str(config,"client",gb_client_id),TAG,"identity");
        ESP_RETURN_ON_ERROR(nvs_commit(config),TAG,"identity");
    } else if (err!=ESP_OK || strlen(gb_client_id)!=32 ||
               strspn(gb_client_id,"0123456789abcdef")!=32) return ESP_FAIL;
    esp_sntp_config_t time = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    time.start=false;
    ESP_RETURN_ON_ERROR(esp_netif_sntp_init(&time),TAG,"clock");
    return ESP_OK;
}

bool ensure_wifi(void)
{
    if (!online) esp_wifi_connect();
    for (int i=0;i<120 && !online;i++) {
        bool held;
        read_controls(&held);
        if (held) request_setup();
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (online) esp_netif_sntp_start();
    return online;
}

typedef struct {
    char body[2048];
    size_t used;
    bool overflow;
} response_t;

static esp_err_t receive(esp_http_client_event_t *event)
{
    response_t *r=event->user_data;
    if (event->event_id==HTTP_EVENT_ON_DATA) {
        if (event->data_len<0 || event->data_len>=sizeof(r->body)-r->used) {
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
    return code;
}

bool request_access(const gb_network_t *net, gb_access_t *access, gb_screen_t *screen)
{
    static response_t result;
    static const char *metadata="{\"language\":\"" GB_LANGUAGE "\",\"board\":{\"type\":\"" BOARD_NAME "\"},\"application\":{\"version\":\"0.1.0\"}}";
    if (post(net->ota,metadata,&result)!=200) return false;
    gb_activation_t type = gb_access_parse(access,result.body);
    if (type==GB_BIND) {
        strcpy(screen->title,GB_PAIR);
        strcpy(screen->detail,access->code);
        panel_draw(screen);
        char url[208];
        snprintf(url,sizeof(url),"%sactivate",net->ota);
        uint32_t started=now_ms();
        while (online && now_ms()-started<300000) {
            vTaskDelay(pdMS_TO_TICKS(3000));
            int status=post(url,"{}",&result);
            if (status==202) continue;
            if (status!=200 || post(net->ota,metadata,&result)!=200) return false;
            type=gb_access_parse(access,result.body);
            break;
        }
    }
    if ((type!=GB_REUSE && type!=GB_READY) || !gb_same_origin(net->ota,access->url)) return false;
    // The gateway returns the token only once. Bind it to the complete endpoint.
    typedef struct { char url[256], token[512]; } cached_t;
    cached_t cached = {0};
    if (type==GB_READY) {
        strcpy(cached.url,access->url);
        strcpy(cached.token,access->token);
        return nvs_set_blob(config,"ticket",&cached,sizeof(cached))==ESP_OK && nvs_commit(config)==ESP_OK;
    }
    size_t len=sizeof(cached);
    if (nvs_get_blob(config,"ticket",&cached,&len)!=ESP_OK || len!=sizeof(cached) ||
        cached.url[255] || cached.token[511] || !*cached.token || strcmp(cached.url,access->url) ||
        strpbrk(cached.token," \r\n\t")) return false;
    strcpy(access->token,cached.token);
    return true;
}

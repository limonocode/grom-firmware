// Host-only peripherals. Synthetic network, identity and server responses.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <stdlib.h>
typedef int esp_err_t, nvs_handle_t, esp_event_base_t, StaticQueue_t, QueueHandle_t;
#include "board.h"
#define ESP_RETURN_ON_ERROR(expr,tag,...) do {int e=(expr); if (e) return e;} while (0)
#define ESP_LOGI(tag,...) ((void)tag)
#define ESP_LOGW(tag,...) ((void)tag)
#define pdMS_TO_TICKS(v) (v)
enum { ESP_FAIL=-1, ESP_OK, ESP_ERR_NVS_NOT_FOUND, WIFI_EVENT, WIFI_EVENT_STA_CONNECTED,
       WIFI_EVENT_STA_DISCONNECTED, WIFI_EVENT_STA_STOP, IP_EVENT, IP_EVENT_STA_GOT_IP,
       IP_EVENT_STA_LOST_IP, WIFI_REASON_NO_AP_FOUND, WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD,
       WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY, WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD,
       WIFI_REASON_AUTH_FAIL, WIFI_REASON_HANDSHAKE_TIMEOUT, WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT,
       WIFI_AUTH_WPA2_PSK, WIFI_IF_STA, WIFI_IF_AP, WIFI_MODE_STA, WIFI_MODE_AP, WIFI_STORAGE_RAM,
       HTTP_METHOD_GET, HTTP_METHOD_POST, HTTP_EVENT_ON_DATA, HTTP_GET, HTTP_POST,
       HTTPD_400_BAD_REQUEST, NVS_READWRITE, ESP_LOG_WARN, ESP_MAC_WIFI_STA, esp_crt_bundle_attach };
typedef struct { int reason; } wifi_event_sta_disconnected_t;
typedef struct { bool nvs_enable; } wifi_init_config_t;
typedef struct { bool start; } esp_sntp_config_t;
typedef struct {
    struct { unsigned char ssid[32],password[64]; struct { int authmode; } threshold; } sta;
    struct { unsigned char ssid[32],password[64]; int channel,max_connection,authmode; } ap;
} wifi_config_t;
typedef struct { size_t content_len; const char *body; char reply[4096]; } httpd_req_t;
typedef struct { int stack_size; } httpd_config_t;
typedef int httpd_handle_t;
typedef struct { const char *uri; int method; int (*handler)(httpd_req_t*); } httpd_uri_t;
typedef struct { void *user_data; int event_id,data_len; const char *data; } esp_http_client_event_t;
typedef struct {
    const char *url;
    int method, timeout_ms, disable_auto_redirect, crt_bundle_attach;
    void *user_data;
    int (*event_handler)(esp_http_client_event_t*);
} esp_http_client_config_t, *esp_http_client_handle_t;

#define OTA "https://board.example.org/xiaozhi/ota/"
#define WSS "wss://board.example.org/xiaozhi/v1/"
#define CLIENT "0123456789abcdef0123456789abcdef"
#define GET_OK "{\"ok\":true,\"protocol\":\"xiaozhi\"}"
#define POST_OK "{\"websocket\":{\"url\":\"" WSS "\",\"version\":1}}"
static gb_network_t primary={"mobile","demo-pass1",OTA};
static char second[98], ticket_data[768]=WSS;
static bool have_client=true, have_ticket=true, no_space;
static uint8_t last, setup;
static int writes, commits, clock_starts, stops, requests, headers, restarts, draws;
static int status_code=200;
static const char *get_result=GET_OK, *post_result=POST_OK;
static int get_status=200;
static uint32_t clock_ms;
static time_t clock_s=1800000000;
static time_t fake_time(void *ptr){return clock_s;}
#define time(t) fake_time(t)
uint32_t now_ms(void){return clock_ms;}
static void (*on_delay)(void);
static bool drop_stop, http_open;
static int mode;
static void vTaskDelay(int ms){clock_ms+=ms;if(on_delay)on_delay();}
void power_tick(void){}
void panel_draw(const gb_screen_t *s){++draws;}
static void esp_restart(void){++restarts;}
static uint32_t esp_random(void){return 123u;}
static int nvs_get_blob(int h,const char *key,void *target,size_t *n){
    const void *value=NULL; size_t len=0;
    if(!strcmp(key,"profile") && *primary.ssid){value=&primary;len=sizeof(primary);}
    if(!strcmp(key,"wifi2") && *second){value=second;len=sizeof(second);}
    if(!strcmp(key,"ticket") && have_ticket){value=ticket_data;len=sizeof(ticket_data);}
    if(!value) return ESP_ERR_NVS_NOT_FOUND;
    if(target){assert(*n>=len);memcpy(target,value,len);}
    *n=len;return ESP_OK;
}
static int nvs_get_u8(int h,const char *key,uint8_t *out){
    if(!strcmp(key,"setup")){*out=setup;return ESP_OK;}
    if(!strcmp(key,"last_wifi") && last){*out=last;return ESP_OK;}
    return ESP_ERR_NVS_NOT_FOUND;
}
static int nvs_get_str(int h,const char *k,char *out,size_t *n){
    assert(!strcmp(k,"client") && *n==33);
    if(!have_client) return ESP_ERR_NVS_NOT_FOUND;
    strcpy(out,CLIENT);return ESP_OK;
}
static int nvs_set_blob(int h,const char *key,const void *data,size_t n){
    if(no_space)return ESP_FAIL;
    if(!strcmp(key,"profile")){assert(n==sizeof(primary));memcpy(&primary,data,n);}
    else if(!strcmp(key,"wifi2")){assert(n==sizeof(second));memcpy(second,data,n);}
    else {assert(!strcmp(key,"ticket") && !have_ticket && n==sizeof(ticket_data));
          memcpy(ticket_data,data,n);have_ticket=true;}
    ++writes;return ESP_OK;
}
static int nvs_set_u8(int h,const char *key,uint8_t v){
    if(no_space)return ESP_FAIL;
    if (!strcmp(key,"last_wifi"))last=v;
    else {assert(!strcmp(key,"setup"));setup=v;}
    ++writes;return ESP_OK;
}
static int nvs_commit(int h){++commits;return ESP_OK;}
static int nvs_set_str(int h,const char *key,const char *value){
    assert(!have_client && !have_ticket && !strcmp(key,"client") && strlen(value)==32);
    ++writes;return ESP_OK;
}
#define nvs_set_u16(h,k,v) ((void)(v),ESP_OK)
#define nvs_get_u16(h,k,v) ESP_ERR_NVS_NOT_FOUND
#define nvs_flash_init() ESP_OK
#define nvs_open(n,m,h) (assert(!strcmp(n,"grom")),ESP_OK)
#define esp_netif_init() ESP_OK
#define esp_event_loop_create_default() ESP_OK
#define esp_log_level_set(...) ((void)0)
#define WIFI_INIT_CONFIG_DEFAULT() {true}
#define ESP_NETIF_SNTP_DEFAULT_CONFIG(...) {true}
#define esp_wifi_init(w) (assert(!(w)->nvs_enable),ESP_OK)
#define esp_netif_sntp_init(t) (assert(!(t)->start),ESP_OK)
#define esp_netif_sntp_start() (++clock_starts, ESP_OK)
#define esp_wifi_set_storage(x) (assert((x)==WIFI_STORAGE_RAM),ESP_OK)
#define esp_netif_create_default_wifi_sta() true
#define esp_netif_create_default_wifi_ap() true
#define esp_event_handler_register(...) ESP_OK
#define esp_read_mac(m,t) (assert((t)==ESP_MAC_WIFI_STA),memset(m,0x55,6),ESP_OK)
#define esp_wifi_set_mode(m) (mode=(m),ESP_OK)
#define esp_wifi_start() ESP_OK
static int esp_wifi_connect(void);
static int esp_wifi_stop(void);
static int esp_wifi_set_config(int iface,wifi_config_t *cfg);
#define httpd_resp_set_type(...) ((void)0)
#define httpd_resp_set_hdr(...) ((void)0)
#define httpd_req_get_hdr_value_str(req,k,buf,n) (strcpy(buf,"application/json"),ESP_OK)
#define httpd_resp_send_err(req,code,text) (code)
#define httpd_resp_sendstr(req,text) (snprintf(req->reply,sizeof(req->reply),"%s",text)>0?ESP_OK:ESP_FAIL)
static int httpd_req_recv(httpd_req_t *req,char *p,int n){
    int size=n>8?8:n;
    memcpy(p,req->body,size); req->body+=size;
    return size;
}
#define HTTPD_DEFAULT_CONFIG() {0}
#define httpd_start(s,c) (http_open=true,*(s)=(c)->stack_size,ESP_OK)
#define httpd_register_uri_handler(s,h) ((void)(s),(void)(h),ESP_OK)
#define httpd_stop(s) (http_open=false,ESP_OK)
static esp_http_client_handle_t esp_http_client_init(esp_http_client_config_t *http){
    assert(!strcmp(http->url,OTA) && http->disable_auto_redirect && http->crt_bundle_attach==esp_crt_bundle_attach);
    headers=0;++requests;
    return http;
}
static int esp_http_client_set_header(esp_http_client_handle_t h,const char *key,const char *value){
    assert(h->method==HTTP_METHOD_POST);
    if(!strcmp(key,"Client-Id"))assert(!strcmp(value,CLIENT));
    if(!strcmp(key,"Device-Id")){
        assert(strlen(value)==17);
        for(int i=0;i<17;i++) assert(value[i]==(i%3==2 ? ':' : '5'));
    }
    ++headers;return ESP_OK;
}
static int esp_http_client_set_post_field(esp_http_client_handle_t h,const char *body,size_t n){
    assert(n==strlen(body) && strstr(body,"\"language\":\"en\""));return ESP_OK;
}
static int esp_http_client_perform(esp_http_client_handle_t h){
    bool get=h->method==HTTP_METHOD_GET;
    assert(headers==(get?0:4));
    const char *body=get?get_result:post_result;
    if(!body)return ESP_FAIL;
    esp_http_client_event_t event={h->user_data,HTTP_EVENT_ON_DATA,(int)strlen(body),body};
    return h->event_handler(&event);
}
#define esp_http_client_get_status_code(c) ((c)->method==HTTP_METHOD_GET?get_status:status_code)
#define esp_http_client_cleanup(c) ((void)(c))
#include "network.c"

enum { DOWN, ONLINE, HANG, NO_DHCP, BAD_AUTH };
static int state[2], which, attempts;
static char history[128];
static int esp_wifi_set_config(int iface,wifi_config_t *cfg){
    if(iface==WIFI_IF_AP)return ESP_OK;
    assert(!online && !associated && !joining && radio_started && mode==WIFI_MODE_STA && !http_open);
    assert(cfg->sta.threshold.authmode==WIFI_AUTH_WPA2_PSK);
    which=strcmp((char*)cfg->sta.ssid,"mobile")!=0;
    return ESP_OK;
}
static void disconnect_event(int why){
    wifi_event_sta_disconnected_t ev={why};
    wifi_event(NULL,WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,&ev);
}
static int esp_wifi_stop(void){
    if(radio_started){
        disconnect_event(0);
        if (!drop_stop) wifi_event(NULL,WIFI_EVENT,WIFI_EVENT_STA_STOP,NULL);
    }
    ++stops;return ESP_OK;
}
static int esp_wifi_connect(void){
    assert(joining && !online && !associated && attempts<127);
    history[attempts++]='1'+which;
    switch(state[which]){
    case HANG:break;
    case DOWN:disconnect_event(WIFI_REASON_NO_AP_FOUND);break;
    case BAD_AUTH:disconnect_event(WIFI_REASON_AUTH_FAIL);break;
    default:
        wifi_event(NULL,WIFI_EVENT,WIFI_EVENT_STA_CONNECTED,NULL);
        if(state[which]!=NO_DHCP)wifi_event(NULL,IP_EVENT,IP_EVENT_STA_GOT_IP,NULL);
    }
    return ESP_OK;
}
static void boot(gb_network_t *net){
    radio_started=pending=online=lost_ip=joining=clock_started=associated=false;
    preferred=current=0;attempts=0;memset(history,0,sizeof(history));
    memset(profiles,0,sizeof(profiles));
    assert(wifi_setup(net,false)==ESP_OK && !restarts);
}
static void leave(void){
    disconnect_event(0);
    attempts=0;memset(history,0,sizeof(history));
}
static int submit(const char *body){
    httpd_req_t req={strlen(body),body,{0}};
    int code=configure(&req);
    if(code==ESP_OK)assert(!strcmp(req.reply,GB_PORTAL_SAVED));
    return code;
}
static gb_access_t access_data;
static gb_screen_t screen;
static bool connect_server(gb_network_t *net){
    return request_access(net,&access_data,&screen,power_tick);
}
#define ADD "{\"slot\":\"2\",\"ssid\":\"home\",\"password\":\"another-demo\"}"
#define REPLACE "{\"slot\":\"1\",\"ssid\":\"new\",\"password\":\"new-demo\"}"
static void enter_form(void){
    assert(mode==WIFI_MODE_AP && http_open);
    on_delay=NULL;
    assert(submit(REPLACE)==ESP_OK);
}
int main(void){
    gb_network_t net, original=primary;
    strcpy(ticket_data+256,"cached-test");
    char old_ticket[sizeof(ticket_data)];memcpy(old_ticket,ticket_data,sizeof(old_ticket));
    boot(&net);
    assert(count==1 && !writes && !memcmp(&net,&original,sizeof(net)));
    state[0]=ONLINE;
    assert(ensure_wifi(power_tick) && clock_starts==1);
    assert(connect_server(&net) && !strcmp(access_data.token,"cached-test"));
    assert(!writes && !draws && !strcmp(history,"1"));
    assert(ensure_wifi(power_tick) && attempts==1 && clock_starts==1);
    have_client=false;assert(restore_client()!=ESP_OK && !writes);have_client=true;
    puts("PASS legacy 290-byte profile and cached access, no migration, no replacement client with a ticket");
    httpd_req_t slots={0};
    assert(serve_count(&slots)==ESP_OK && !strcmp(slots.reply,"1"));
    count=0;assert(submit(ADD)!=ESP_OK);count=1;
    assert(submit("{\"slot\":\"2\",\"ssid\":\"mobile\",\"password\":\"another-demo\"}")!=ESP_OK);
    assert(submit("{\"slot\":\"1\",\"ssid\":\"mobile\",\"password\":\"short\"}")!=ESP_OK);
    assert(submit("{\"slot\":\"1\",\"ssid\":\"new\",\"password\":\"demo-new\",\"ota\":\"https://other.invalid/xiaozhi/ota/\"}")!=ESP_OK);
    assert(submit("{\"slot\":\"1\",\"ssid\":\"new\\u0000x\",\"password\":\"demo-new\"}")!=ESP_OK);
    assert(submit(ADD)==ESP_OK && submit(ADD)!=ESP_OK && pending && !writes);
    leave();state[1]=BAD_AUTH;
    int before=requests;
    assert(!strcmp(validate_candidate(&net),GB_WIFI_AUTH) && requests==before);
    state[1]=ONLINE;clock_s=0;
    assert(!strcmp(validate_candidate(&net),GB_CLOCK_FAILED) && requests==before);
    leave();clock_s=1800000000;get_result=NULL;
    assert(!strcmp(validate_candidate(&net),GB_HTTPS_FAILED));
    leave();get_result=GET_OK;get_status=302;
    assert(validate_candidate(&net));
    leave();get_status=200;get_result="{\"ok\":true}";
    assert(validate_candidate(&net));
    leave();get_result=GET_OK;no_space=true;
    assert(!strcmp(validate_candidate(&net),GB_STORAGE_FAILED));
    assert(!writes && !*second && !memcmp(&primary,&original,sizeof(primary)));
    leave();no_space=false;
    assert(!validate_candidate(&net) && writes==1 && commits==1 && *second && !last);
    assert(!memcmp(&primary,&original,sizeof(primary)) && !memcmp(old_ticket,ticket_data,sizeof(ticket_data)));
    puts("PASS form, duplicate and URL rejection, auth, clock, TLS, redirects, malformed GET and full NVS protect the old Wi-Fi");
    boot(&net);assert(count==2 && !preferred);
    assert(ensure_wifi(power_tick) && connect_server(&net) && !strcmp(history,"1") && writes==1);
    state[0]=DOWN;leave();
    assert(ensure_wifi(power_tick) && !strcmp(history,"12") && !last);
    status_code=403;
    assert(!connect_server(&net) && !last && writes==1 && !strcmp(server_status(),GB_SERVER_FAILED));
    status_code=200;post_result=NULL;
    assert(!connect_server(&net) && !last && !strcmp(server_status(),GB_HTTPS_FAILED));
    assert(ensure_wifi(power_tick) && attempts==2);
    post_result=POST_OK;
    assert(connect_server(&net) && last==2 && writes==2 && commits==2);
    state[0]=ONLINE;
    assert(ensure_wifi(power_tick) && attempts==2 && writes==2);
    boot(&net);
    assert(ensure_wifi(power_tick) && connect_server(&net) && !strcmp(history,"2") && writes==2);
    puts("PASS default to original network, failover on loss, no switch on HTTP outage, remember second across reboot");
    state[1]=BAD_AUTH;
    wifi_event(NULL,IP_EVENT,IP_EVENT_STA_LOST_IP,NULL);
    assert(!wifi_up());
    assert(ensure_wifi(power_tick) && connect_server(&net) && !strcmp(history,"221") && last==1 && writes==3);
    int prior=stops;leave();state[0]=HANG;state[1]=NO_DHCP;
    drop_stop=true;uint32_t started=clock_ms;
    assert(!ensure_wifi(power_tick) && !strcmp(history,"12") && stops==prior+1);
    drop_stop=false;assert(clock_ms-started==49000 && !strcmp(wifi_status(),GB_WIFI_NO_IP));
    wifi_event(NULL,IP_EVENT,IP_EVENT_STA_GOT_IP,NULL);
    assert(ensure_wifi(power_tick) && connect_server(&net) && last==2 && writes==4);
    leave();state[1]=NO_DHCP;state[0]=ONLINE;
    assert(ensure_wifi(power_tick) && connect_server(&net) && !strcmp(history,"21") && last==1);
    leave();state[0]=state[1]=DOWN;
    assert(!ensure_wifi(power_tick) && !strcmp(history,"12") && !strcmp(wifi_status(),GB_WIFI_NOT_FOUND));
    assert(!memcmp(old_ticket,ticket_data,sizeof(ticket_data)) && !memcmp(&primary,&original,sizeof(primary)));
    puts("PASS lost IP, bounded association and DHCP stalls, late IP on second slot, both offline and recovery");
    boot(&net);assert(submit(REPLACE)==ESP_OK);
    state[1]=ONLINE;get_result=NULL;
    assert(validate_candidate(&net) && !memcmp(&primary,&original,sizeof(primary)));
    leave();get_result=GET_OK;
    assert(!validate_candidate(&net) && !strcmp(primary.ssid,"new") && !strcmp(primary.ota,OTA));
    assert(!strcmp(second,"home") && !memcmp(old_ticket,ticket_data,sizeof(ticket_data)));
    boot(&net);assert(ensure_wifi(power_tick) && connect_server(&net) && !draws);
    assert(!strcmp(access_data.token,"cached-test") && !strcmp(gb_client_id,CLIENT));
    post_result="{\"websocket\":{\"url\":\"wss://another.invalid/xiaozhi/v1/\"}}";
    assert(!connect_server(&net) && !memcmp(old_ticket,ticket_data,sizeof(ticket_data)));
    puts("PASS failed replacement rolls back, good replacement preserves server, second slot, client and paired ticket");
    // Exercise AP shutdown, the one-shot setup flag, validation and reboot.
    radio_started=pending=online=lost_ip=joining=clock_started=associated=false;
    on_delay=enter_form;setup=1;
    int previous=writes;
    assert(wifi_setup(&net,false)==ESP_OK && restarts==1 && !setup && !http_open);
    assert(!memcmp(old_ticket,ticket_data,sizeof(ticket_data)) && writes==previous+1);
    puts("PASS BOOT one-shot portal, AP closed before STA, no rewrite of unchanged credentials, restart");
    memset(&primary,0,sizeof(primary));
    memset(second,0,sizeof(second));
    assert(load_profiles(&net)==ESP_FAIL && have_ticket);
    puts("PASS missing primary profile cannot unlock the server on a paired board");
    have_ticket=false;have_client=false;
    assert(restore_client()==ESP_OK && strlen(gb_client_id)==32);
    puts("PASS initial unpaired client creation remains available");
    previous=writes;
    pending=false;
    leave();
    assert(load_profiles(&net)==ESP_OK && !count && !net.ota[0]);
    assert(serve_count(&slots)==ESP_OK && !strcmp(slots.reply,"0"));
    assert(submit(REPLACE)!=ESP_OK);
    assert(submit("{\"slot\":\"1\",\"ssid\":\"new\",\"password\":\"demo-new\",\"ota\":\"http://board.example.org/xiaozhi/ota/\"}")!=ESP_OK);
    assert(submit("{\"slot\":\"1\",\"ssid\":\"new\",\"password\":\"demo-new\",\"ota\":\"https://board.example.org/\"}")!=ESP_OK);
    assert(submit("{\"slot\":\"2\",\"ssid\":\"new\",\"password\":\"demo-new\",\"ota\":\"" OTA "\"}")!=ESP_OK);
    assert(submit("{\"slot\":\"1\",\"ssid\":\"new\",\"password\":\"demo-new\",\"ota\":\"" OTA "\"}")==ESP_OK);
    get_result=NULL;
    assert(validate_candidate(&net) && !primary.ota[0] && writes==previous);
    leave();
    get_result=GET_OK;
    assert(!validate_candidate(&net) && !strcmp(primary.ota,OTA) && writes==previous+1);
    assert(load_profiles(&net)==ESP_OK && count==1 && !strcmp(net.ota,OTA));
    pending=false;
    assert(submit("{\"slot\":\"1\",\"ssid\":\"new\",\"password\":\"demo-new\",\"ota\":\"https://other.invalid/xiaozhi/ota/\"}")!=ESP_OK);
    puts("PASS first setup requires the HTTPS endpoint, validates GET, stores one profile and locks the origin");
    return 0;
}

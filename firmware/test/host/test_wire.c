#include "check.h"
#include <string.h>
#include "wire.h"
#include "power_timers.h"

static int hardware_level, level_calls;
static bool apply_volume(int volume)
{
    ++level_calls;
    hardware_level=volume;
    return volume!=42; // simulate an I2C error after the gain was changed
}

#define SET_LEVEL(v) "{\"type\":\"mcp\",\"payload\":{\"id\":15,\"method\":\"tools/call\"," \
    "\"params\":{\"name\":\"self.audio_speaker.set_volume\",\"arguments\":{\"volume\":" #v "}}}}"

int main(void)
{
    gb_access_t access = {0};
    CHECK(gb_ota_url("https://board.example.org/xiaozhi/ota/"));
    CHECK(!gb_ota_url("https://board.example.org"));
    CHECK(!gb_ota_url("http://board.example.org/xiaozhi/ota/"));
    CHECK(gb_access_parse(&access, "{\"activation\":{\"code\":\"000012\"}}") == GB_BIND);
    CHECK(!strcmp(access.code, "000012"));
    CHECK(gb_access_parse(&access, "{\"websocket\":{\"url\":\"ws://a\",\"token\":\"a\"}}") == GB_REJECT);
    CHECK(gb_access_parse(&access, "{\"websocket\":{\"url\":\"wss://a/ws\",\"token\":\"a\\n\"}}") == GB_REJECT);
    CHECK(gb_access_parse(&access, "{\"websocket\":{\"url\":\"wss://a/ws\",\"token\":\"a\"}}") == GB_READY);
    CHECK(!strcmp(access.url,"wss://a/ws"));
    CHECK(gb_access_parse(&access,"{\"websocket\":{\"url\":\"wss://a/xiaozhi/v1/\",\"version\":1}}") == GB_REUSE);
    CHECK(gb_same_origin("https://a/xiaozhi/ota/", access.url));
    CHECK(!gb_same_origin("https://a/xiaozhi/ota/", "wss://a.evil/xiaozhi/v1/"));
    CHECK(!gb_same_origin("https://a/xiaozhi/ota/", "wss://a/wrong"));
    CHECK(gb_access_parse(&access,"{\"websocket\":{\"url\":\"wss://a/ws\",\"token\":\"\"}}") == GB_REJECT);
    gb_device_t dev = {.wake = GB_WAKE_XIAOZHI, .models = GB_WAKE_XIAOZHI, .brightness=GB_DEFAULT_BRIGHTNESS, .volume=GB_DEFAULT_VOLUME, .screen.battery=-1};
    char reply[2048];
    gb_message(&dev, "{\"type\":\"settings\",\"wake\":{\"mode\":\"preset\",\"model\":\"wn9_hiesp\"}}", reply, sizeof(reply));
    CHECK(strstr(reply, "\"ok\":false"));
    CHECK(dev.wake == GB_WAKE_XIAOZHI);
    gb_message(&dev, "{\"type\":\"settings\",\"wake\":{\"mode\":\"touch_only\"}}", reply, sizeof(reply));
    CHECK(strstr(reply, "\"ok\":true"));
    CHECK(dev.wake == GB_WAKE_TOUCH);
    CHECK(dev.volume == 100 && dev.brightness==40);
    const char *status_query="{\"type\":\"mcp\",\"payload\":{\"id\":31,\"method\":\"tools/call\",\"params\":{\"name\":\"self.get_device_status\"}}}";
    gb_message(&dev,status_query,reply,sizeof(reply));
    CHECK(strstr(reply,"Battery unknown, charging unknown") && !strstr(reply,"-1%"));
    dev.screen.battery=75;
    gb_message(&dev,status_query,reply,sizeof(reply));
    CHECK(strstr(reply,"~75%, charging unknown, volume 100, brightness 40"));
    gb_message(&dev, "{\"type\":\"mcp\",\"payload\":{\"id\":14,\"method\":\"tools/call\",\"params\":{\"name\":\"self.screen.set_brightness\",\"arguments\":{\"brightness\":22}}}}",reply,sizeof(reply));
    CHECK(dev.brightness==22);
    CHECK(gb_message(&dev,SET_LEVEL(101),reply,sizeof(reply))==GB_NONE && dev.volume==100);
    CHECK(strstr(reply,"\"error\""));
    gb_message(&dev, "{\"type\":\"mcp\",\"payload\":{\"id\":12,\"method\":\"tools/list\"}}", reply, sizeof(reply));
    CHECK(strstr(reply,"self.screen.set_brightness") && !strstr(reply,"upgrade_firmware"));
    CHECK(gb_message(&dev,SET_LEVEL(35),reply,sizeof(reply))==GB_CHANGED);
    CHECK(dev.volume == 35 && strstr(reply,"\"result\""));
    dev.set_volume=apply_volume;
    CHECK(gb_message(&dev,SET_LEVEL(100),reply,sizeof(reply))==GB_CHANGED);
    CHECK(dev.volume==100 && hardware_level==100 && level_calls==1);
    CHECK(gb_message(&dev,SET_LEVEL(0),reply,sizeof(reply))==GB_CHANGED);
    CHECK(dev.volume==0 && hardware_level==0 && level_calls==2);
    CHECK(gb_message(&dev,SET_LEVEL(35),reply,sizeof(reply))==GB_CHANGED);
    CHECK(dev.volume==35 && hardware_level==35 && level_calls==3);
    CHECK(gb_message(&dev,SET_LEVEL(-1),reply,sizeof(reply))==GB_NONE && strstr(reply,"-32602"));
    CHECK(gb_message(&dev,SET_LEVEL(0.5),reply,sizeof(reply))==GB_NONE);
    CHECK(gb_message(&dev,SET_LEVEL(101),reply,sizeof(reply))==GB_NONE);
    CHECK(gb_message(&dev,SET_LEVEL("35"),reply,sizeof(reply))==GB_NONE);
    CHECK(dev.volume==35 && hardware_level==35 && level_calls==3);
    CHECK(gb_message(&dev,SET_LEVEL(42),reply,sizeof(reply))==GB_NONE && strstr(reply,"-32603"));
    CHECK(dev.volume==35 && hardware_level==35 && level_calls==5);
    CHECK(strstr(reply,"\"id\":15") && !strstr(reply,"\"result\""));
    CHECK(strstr(GB_HELLO,"\"captions\":true"));
    CHECK(!strstr(GB_HELLO,"\"screen\":true"));
    CHECK(gb_message(&dev,"{\"type\":\"stt\",\"text\":\"legacy\"}",reply,sizeof(reply))==GB_DISPLAY);
    CHECK(!strcmp(dev.screen.captions.user,"legacy"));
    CHECK(gb_message(&dev,"{\"type\":\"tts\",\"state\":\"start\"}",reply,sizeof(reply))==GB_TTS_START);
    CHECK(gb_message(&dev,"{\"type\":\"tts\",\"state\":\"sentence_start\",\"text\":\"old\"}",reply,sizeof(reply))==GB_DISPLAY);
    CHECK(!strcmp(dev.screen.captions.assistant,"old"));
    CHECK(gb_message(&dev,"{\"type\":\"caption\",\"turn_id\":1,\"role\":\"user\",\"text\":\"Hello\"}",reply,sizeof(reply))==GB_DISPLAY);
    CHECK(!strcmp(dev.screen.captions.user,"Hello") && !*dev.screen.captions.assistant);
    CHECK(gb_message(&dev,"{\"type\":\"caption\",\"turn_id\":1,\"role\":\"assistant\",\"text\":\"Welcome\"}",reply,sizeof(reply))==GB_DISPLAY);
    CHECK(gb_message(&dev,"{\"type\":\"tts\",\"state\":\"sentence_start\",\"text\":\"old\"}",reply,sizeof(reply))==GB_NONE);
    CHECK(gb_message(&dev,"{\"type\":\"stt\",\"text\":\"old\"}",reply,sizeof(reply))==GB_NONE);
    CHECK(!strcmp(dev.screen.captions.user,"Hello") && !strcmp(dev.screen.captions.assistant,"Welcome"));
    CHECK(gb_message(&dev,"{\"type\":\"caption\",\"turn_id\":2,\"role\":\"user\",\"text\":\"\"}",reply,sizeof(reply))==GB_DISPLAY);
    CHECK(!*dev.screen.captions.user && !*dev.screen.captions.assistant);
    CHECK(gb_message(&dev,"{\"type\":\"caption\",\"turn_id\":1,\"role\":\"assistant\",\"text\":\"late\"}",reply,sizeof(reply))==GB_NONE);
    CHECK(gb_message(&dev,"{\"type\":\"caption\",\"turn_id\":2,\"role\":\"system\",\"text\":\"invalid\"}",reply,sizeof(reply))==GB_NONE);
    CHECK(gb_message(&dev,"{\"type\":\"screen\",\"name\":\"weather\",\"data\":{\"temp_c\":7}}",reply,sizeof(reply))==GB_NONE);
    CHECK(gb_message(&dev,"{\"type\":\"tts\",\"state\":\"stop\"}",reply,sizeof(reply))==GB_TTS_STOP);
    CHECK(gb_message(&dev, "{\"type\":\"hello\",\"transport\":\"websocket\",\"audio_params\":{\"format\":\"opus\",\"sample_rate\":24000,\"channels\":2,\"frame_duration\":60}}", reply,sizeof(reply)) == GB_NONE);
    CHECK(dev.screen.skin==GB_SKY);
    CHECK(gb_message(&dev,"{\"type\":\"settings\",\"skin\":\"web3010\"}",reply,sizeof(reply)) == GB_CHANGED);
    CHECK(dev.screen.skin==GB_WEB3010 && strstr(reply,"\"ok\":true"));
    CHECK(gb_message(&dev,"{\"type\":\"settings\",\"skin\":\"web2000\",\"wake\":{\"mode\":\"custom\"}}",reply,sizeof(reply)) == GB_NONE);
    CHECK(dev.screen.skin==GB_WEB3010 && strstr(reply,"\"ok\":false"));
    CHECK(gb_message(&dev,"{\"type\":\"settings\",\"skin\":\"other\",\"wake\":{\"mode\":\"preset\",\"model\":\"wn9_nihaoxiaozhi_tts\"}}",reply,sizeof(reply)) == GB_NONE);
    CHECK(dev.wake==GB_WAKE_TOUCH && dev.screen.skin==GB_WEB3010 && strstr(reply,"\"ok\":false"));
    CHECK(gb_message(&dev,"{\"type\":\"settings\",\"skin\":\"web2000\"}",reply,sizeof(reply)) == GB_CHANGED);
    CHECK(dev.screen.skin==GB_WEB2000);
    CHECK(dev.volume==35 && hardware_level==35 && level_calls==5);
    CHECK(!strcmp(gb_skin_name(dev.screen.skin),"web2000"));
    CHECK(strstr(GB_HELLO,"\"skin\":true"));
    dev.models=GB_WAKE_LOCAL;
    CHECK(gb_message(&dev,"{\"type\":\"settings\",\"wake\":{\"mode\":\"preset\",\"model\":\"local_template_v1\"}}",reply,sizeof(reply))==GB_CHANGED);
    CHECK(dev.wake==GB_WAKE_LOCAL && strstr(reply,"\"ok\":true"));
    CHECK(gb_message(&dev,"{\"type\":\"settings\",\"wake\":{\"mode\":\"preset\",\"model\":\"wn9_hiesp\"}}",reply,sizeof(reply))==GB_NONE);
    CHECK(dev.wake==GB_WAKE_LOCAL && strstr(reply,"\"ok\":false"));
    DONE();
}

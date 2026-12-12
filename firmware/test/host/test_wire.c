#include "check.h"
#include <string.h>
#include "wire.h"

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
    gb_device_t dev = {.wake = GB_WAKE_XIAOZHI, .models = GB_WAKE_XIAOZHI};
    char reply[2048];
    gb_message(&dev, "{\"type\":\"settings\",\"wake\":{\"mode\":\"preset\",\"model\":\"wn9_hiesp\"}}", reply, sizeof(reply));
    CHECK(strstr(reply, "\"ok\":false"));
    CHECK(dev.wake == GB_WAKE_XIAOZHI);
    gb_message(&dev, "{\"type\":\"settings\",\"wake\":{\"mode\":\"touch_only\"}}", reply, sizeof(reply));
    CHECK(strstr(reply, "\"ok\":true"));
    CHECK(dev.wake == GB_WAKE_TOUCH);
    gb_message(&dev, "{\"type\":\"mcp\",\"payload\":{\"id\":12,\"method\":\"tools/list\"}}", reply, sizeof(reply));
    CHECK(strstr(reply,"self.screen.set_brightness") && !strstr(reply,"upgrade_firmware"));
    gb_message(&dev, "{\"type\":\"mcp\",\"payload\":{\"id\":13,\"method\":\"tools/call\",\"params\":{\"name\":\"self.audio_speaker.set_volume\",\"arguments\":{\"volume\":35}}}}", reply, sizeof(reply));
    CHECK(dev.volume == 35 && strstr(reply,"\"result\""));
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
    CHECK(!strcmp(gb_skin_name(dev.screen.skin),"web2000"));
    CHECK(strstr(GB_HELLO,"\"skin\":true"));
    DONE();
}

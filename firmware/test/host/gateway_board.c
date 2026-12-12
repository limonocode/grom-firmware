// Line adapter for the in-process ASGI integration test.
#include "wire.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    gb_device_t dev = {.models=GB_WAKE_XIAOZHI};
    if (argc>1 && strcmp(argv[1],"square")==0) dev.models=GB_WAKE_LOCAL;
    char input[32770], reply[2048];
    setvbuf(stdout,NULL,_IOLBF,0);
    puts(GB_HELLO);
    while (fgets(input,sizeof(input),stdin)) {
        gb_access_t access;
        gb_activation_t a=gb_access_parse(&access,input);
        if (a==GB_BIND) puts("{\"state\":\"bind\"}");
        else if (a==GB_READY || a==GB_REUSE) {
            if (!gb_same_origin("https://board.example.org/xiaozhi/ota/",access.url)) return 1;
            puts(a==GB_READY ? "{\"state\":\"ready\"}" : "{\"state\":\"reuse\"}");
        } else {
            switch (gb_message(&dev,input,reply,sizeof(reply))) {
            case GB_DISPLAY: {
                cJSON *snapshot=cJSON_CreateObject();
                cJSON_AddNumberToObject(snapshot,"turn_id",dev.screen.captions.turn);
                cJSON_AddStringToObject(snapshot,"user",dev.screen.captions.user);
                cJSON_AddStringToObject(snapshot,"assistant",dev.screen.captions.assistant);
                char *result=cJSON_PrintUnformatted(snapshot);
                puts(result);
                cJSON_free(result);
                cJSON_Delete(snapshot);
                break;
            }
            case GB_HELLO_OK: puts(GB_LISTEN_MSG); break;
            case GB_TTS_START: puts("{\"state\":\"playing\"}"); break;
            case GB_TTS_STOP: puts("{\"state\":\"done\"}"); break;
            default: puts(*reply ? reply : "{}"); break;
            }
        }
    }
    return 0;
}

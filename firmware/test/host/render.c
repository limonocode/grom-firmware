#include "screen.h"
#include "ui.h"
#include <stdio.h>
#include <string.h>

// The bytes sent to the LCD are RGB565 in big-endian order.
int main(int argc, char **argv)
{
    if (argc<3 || argc>5) return 2;
    gb_screen_t screen={0};
    if (!gb_skin_parse(argv[1],&screen.skin)) return 2;
    if (!strcmp(argv[2],"idle")) {
        screen.face=GB_RESTING;
    } else if (!strcmp(argv[2],"clock") || !strcmp(argv[2],"info")) {
        screen.face=GB_DESK;
        screen.desk.hour=12; screen.desk.minute=34;
        screen.desk.day=13; screen.desk.month=12;
        screen.desk.volume=70; screen.desk.uptime=94;
        screen.desk.info=!strcmp(argv[2],"info");
        screen.desk.pulse=true;
        strcpy(screen.title,GB_LABEL_ARMED);
    } else if (!strcmp(argv[2],"listen")) {
        screen.face=GB_LISTENING_FACE;
    } else if (!strcmp(argv[2],"speak")) {
        screen.face=GB_SPEAKING_FACE;
        screen.emotion=1;
    } else if (!strcmp(argv[2],"pair")) {
        strcpy(screen.title,GB_PAIR);
        strcpy(screen.detail,"003647");
    } else if (!strcmp(argv[2],"setup")) {
        strcpy(screen.title,GB_SETUP_SSID);
        strcpy(screen.detail,GB_WIFI_JOIN);
    } else if (!strcmp(argv[2],"portal")) {
        puts(gb_setup_page);
        return 0;
    } else return 2;
    if (argc>=4 && !gb_caption(&screen.captions,1,false,argv[3])) return 2;
    if (argc>=5 && !gb_caption(&screen.captions,1,true,argv[4])) return 2;
    static uint16_t frame[240*240];
    gb_draw(frame,&screen);
    for (size_t i=0;i<240*240;i++) {
        unsigned v=((frame[i]&255)<<8) | (frame[i]>>8);
        putchar(((v>>11)&31)*255/31);
        putchar(((v>>5)&63)*255/63);
        putchar((v&31)*255/31);
    }
    return ferror(stdout)!=0;
}

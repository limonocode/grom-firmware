#include "screen.h"
#include "emotion_map.h"
#include "ui.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The art is drawn at panel resolution, without loading bitmaps or fonts
// from shared flash. All primitives are clipped to the physical round mask.
typedef uint16_t *canvas;
typedef uint32_t color;
static int clamp(int x,int a,int b) { return x<a ? a : x>b ? b : x; }
static int sq(int x) { return x*x; }
static int radius2(int x,int y) { return sq(x-120)+sq(y-120); }
static color blend(color a,color b,int amount)
{
    unsigned t=clamp(amount,0,256);
    return ((((a&0xff00ff)*(256-t)+(b&0xff00ff)*t)>>8)&0xff00ff) |
           ((((a&0x00ff00)*(256-t)+(b&0x00ff00)*t)>>8)&0x00ff00);
}

static uint16_t lcd(color c)
{
    uint16_t packed=((c>>8)&0xf800) | ((c>>5)&0x07e0) | ((c>>3)&0x001f);
    return (packed<<8) | (packed>>8);
}

static void dot(canvas p,int x,int y,color c)
{
    if (radius2(x,y)<14400) p[240*y+x]=lcd(c);
}

static void box(canvas p,int x,int y,int w,int h,color c)
{
    for (int j=y;j<y+h;++j) for (int i=x;i<x+w;++i) dot(p,i,j,c);
}

// Original 5x7 capital letters and numerals. Extra glyphs are private assets.
#ifdef GB_CUSTOM_UI
#include "glyphs.h"
#else
static const uint8_t *local_glyph(unsigned value) { (void)value; return NULL; }
#endif

static const char alphabet[]="0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ:.-!? /+%,'\"()";
static const uint8_t glyphs[][7]={
    {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},{30,1,1,14,1,1,30},
    {2,6,10,18,31,2,2},{31,16,16,30,1,1,30},{14,16,16,30,17,17,14},{31,1,2,4,8,8,8},
    {14,17,17,14,17,17,14},{14,17,17,15,1,1,14},
    {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{15,16,16,16,16,16,15},{30,17,17,17,17,17,30},
    {31,16,16,30,16,16,31},{31,16,16,30,16,16,16},{15,16,16,23,17,17,15},{17,17,17,31,17,17,17},
    {14,4,4,4,4,4,14},{7,2,2,2,2,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},{30,17,17,30,16,16,16},
    {14,17,17,17,21,18,13},{30,17,17,30,20,18,17},{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},
    {17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
    {0,4,4,0,4,4,0},{0,0,0,0,0,4,4},{0,0,0,31,0,0,0},{4,4,4,4,4,0,4},{14,17,1,2,4,0,4},
    {0},{1,1,2,4,8,16,16},{0,4,4,31,4,4,0},{25,25,2,4,8,19,19},
    {0,0,0,0,0,4,8},{4,4,8,0,0,0,0},{10,10,0,0,0,0,0},{2,4,8,8,8,4,2},{8,4,2,2,2,4,8}
};
_Static_assert(sizeof(alphabet)-1==sizeof(glyphs)/sizeof(glyphs[0]),"alphabet mismatch");

static const uint8_t *read_glyph(const unsigned char **src)
{
    unsigned v=*(*src)++;
    if (v>=0xc2 && v<=0xdf && (**src&0xc0)==0x80) {
        v=((v&31)<<6) | (*(*src)++&63);
        const uint8_t *g=local_glyph(v);
        if (g) return g;
    }
    if (v==0xe2 && **src==0x80 && (*src)[1]) {
        unsigned punctuation=(*src)[1];
        *src+=2;
        if (punctuation==0x93 || punctuation==0x94) v='-';
        else if (punctuation==0xa6) v='.';
        else if (punctuation>=0x98 && punctuation<=0x9d) v=39;
        else v='?';
    }
    if (v>=128) {
        while ((**src&0xc0)==0x80) ++*src;
        v='?';
    }
    const char *entry=strchr(alphabet,toupper(v));
    return glyphs[(entry ? entry : strchr(alphabet,'?'))-alphabet];
}

static void label(canvas p,const char *s,int cx,int cy,int scale,int width,color c)
{
    const unsigned char *src=(const unsigned char*)s;
    const uint8_t *chars[24];
    int count=0;
    while (*src && count<24) chars[count++]=read_glyph(&src);
    if (!count) return;
    while (scale>2 && (6*count-1)*scale>width) --scale;
    // Keep at least a one-pixel space even when a translated label is long.
    int step=(6*count-1)*scale>width ? scale*5+1 : scale*6;
    if (count*step>width+1) count=(width+1)/step;
    int x=cx-((count-1)*step+5*scale)/2;
    for (int i=0;i<count;i++,x+=step) {
        for (int y=0;y<7;y++) for (int k=0;k<5;k++) {
            if (chars[i][y]&(16>>k)) box(p,x+k*scale,cy+y*scale-7*scale/2,scale,scale,c);
        }
    }
}

typedef struct {
    int8_t left,right,tilt,offset,shift;
} expression_t;

// Expression is carried entirely by the two eyes. Negative heights are eyelids.
static const expression_t expressions[GB_EMOTION_COUNT]={
    {42,42,0,0,0}, {-1,-1,0,0,0}, {-1,-1,0,-5,0}, {34,16,0,1,1},
    {22,22,-4,4,0}, {19,19,6,2,0}, {-2,-2,0,5,-2}, {31,31,0,-4,0},
    {20,19,2,5,-5}, {46,46,0,-2,0}, {48,44,0,-1,0}, {22,35,3,-4,5},
    {-1,36,0,0,0}, {15,16,0,1,0}, {-2,-2,0,0,3}, {12,12,1,0,-3},
    {25,24,0,1,3}, {20,28,2,-2,3}, {-2,-2,0,2,0}, {31,-1,0,3,0},
    {18,35,-4,1,-1}
};

static void eye(canvas p,gb_skin_t skin,int cx,int cy,int height,int tilt,int pulse)
{
    color ink=skin==GB_WEB3010 ? 0xcdff4d : skin==GB_WEB2000 ? 0x85ff1c : 0xb1ff36;
    // Keep distinct silhouettes at native resolution. Pixel steps are three
    // display pixels, and the orbital style keeps its transparent centre.
    int unit=skin==GB_WEB2000 ? 3 : 1;
    int half=height<0 ? 0 : height/2+((pulse+1)/2);
    for (int y=-33;y<=33;y+=unit) for (int x=-27;x<=27;x+=unit) {
        int d2,core;
        if (height<0) {
            int k=clamp(x,-17,17);
            int curve=(289-k*k)*(height==-1 ? -1 : 1)/(30-pulse*2);
            d2=sq(x-k)+sq(y-curve);
            core=skin==GB_WEB3010 ? 6 : 16;
        } else if (skin==GB_WEB3010) {
            int v=clamp(y,-half+5,half-5);
            int radius=sq(x)+sq(y-v);
            d2=abs(radius-43);
            core=15;
        } else {
            int v=clamp(y,-half+7,half-7);
            d2=sq(x)+sq(y-v);
            core=skin==GB_WEB2000 ? 72 : 68;
        }
        if (height>=0 && tilt && y<-half+5+x*tilt/8) d2+=sq(y+half-5-x*tilt/8)*10;
        if (skin==GB_WEB2000) {
            if (d2<=core+65) box(p,cx+x-1,cy+y-1,3,3,d2<=core ? ink : 0x0933df);
        } else if (d2<=core) dot(p,cx+x,cy+y,ink);
        else if (d2<core+180) {
            int light=1500/(8+(d2-core)/2)-14;
            dot(p,cx+x,cy+y,blend(0,ink,light));
        }
    }
}

static void eyes(canvas p,const gb_screen_t *s)
{
    int id=(unsigned)s->emotion<GB_EMOTION_COUNT ? s->emotion : 0;
    expression_t f=s->face==GB_RESTING ? (expression_t){-2,-2,0,0,0} : expressions[id];
    if (s->face==GB_CONNECTING_FACE) f=(expression_t){-1,-1,0,0,0};
    static const int8_t motion[]={0,3,1,-2,2,0,-3,1};
    int pulse=s->face==GB_SPEAKING_FACE ? motion[s->frame%8] : 0;
    int y=120+f.offset+pulse;
    eye(p,s->skin,81+f.shift,y,f.left,f.tilt,pulse);
    eye(p,s->skin,159+f.shift,y,f.right,-f.tilt,pulse);
}

static void captions(canvas p,const char *text,bool bottom)
{
    gb_lines_t lines;
    gb_wrap(&lines,text,bottom);
    for (int i=0;i<lines.count;i++) {
        int y=bottom ? 171+19*i : 69-19*(lines.count-i-1);
        label(p,lines.row[i],120,y,2,192,bottom ? 0xe0ffc6 : 0xe8f4ff);
    }
}

void gb_draw(canvas p,const gb_screen_t *s)
{
    memset(p,0,240*240*2);
    if (s->face==GB_STATUS) {
        label(p,s->title,120,s->detail[0]?83:120,2,208,0xe8f4ff);
        label(p,s->detail,120,133,5,217,0xc0ff68);
        return;
    }
    eyes(p,s);
    if (s->face==GB_LISTENING_FACE || s->face==GB_SPEAKING_FACE) {
        captions(p,s->captions.user,false);
        captions(p,s->captions.assistant,true);
    }
}

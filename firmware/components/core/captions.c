#include "captions.h"
#include <string.h>

static bool continuation(unsigned char c) { return (c&0xc0)==0x80; }

static bool valid_utf8(const unsigned char *p)
{
    while (*p) {
        unsigned a=*p++;
        if (a<0x80) continue;
        if (a<0xc2 || a>0xf4 || !continuation(*p)) return false;
        if ((a==0xe0 && *p<0xa0) || (a==0xed && *p>=0xa0) ||
            (a==0xf0 && *p<0x90) || (a==0xf4 && *p>0x8f)) return false;
        ++p;
        if (a>=0xe0 && !continuation(*p++)) return false;
        if (a>=0xf0 && !continuation(*p++)) return false;
    }
    return true;
}

void gb_caption_clear(gb_captions_t *text)
{
    text->user[0]=text->assistant[0]=0;
    text->closed=true;
    text->holding=false;
}

bool gb_caption(gb_captions_t *text,uint32_t turn,bool assistant,const char *revision)
{
    if (!revision || turn<text->turn || (turn && text->closed && turn==text->turn) ||
        !valid_utf8((const unsigned char*)revision)) return false;
    if (turn>text->turn || (!turn && !assistant)) gb_caption_clear(text);
    text->turn=turn;
    text->holding=text->closed=false;
    size_t bytes=strlen(revision);
    if (bytes>GB_CAPTION_BYTES) {
        revision+=bytes-GB_CAPTION_BYTES;
        while (continuation(*revision)) ++revision;
    }
    strcpy(assistant ? text->assistant : text->user,revision);
    return true;
}

void gb_caption_stop(gb_captions_t *text,uint32_t now)
{
    text->stopped=now;
    text->holding=true;
}

bool gb_caption_tick(gb_captions_t *text,uint32_t now)
{
    if (!text->holding || now-text->stopped<GB_HOLD_MS) return false;
    gb_caption_clear(text);
    return true;
}

static int fill(gb_lines_t *lines,const char *s,int end,bool bottom,int rows)
{
    static const int capacity[]={16,14,11};
    for (int i=rows-1;i>=0;i--) {
        int begin=end, count=capacity[bottom ? i : rows-1-i];
        while (begin && count--) {
            --begin;
            while (begin && continuation(s[begin])) --begin;
        }
        // Keep a whole word if there is a space within the current line.
        if (begin && s[begin-1]!=' ') {
            int boundary=begin;
            while (boundary<end && s[boundary]!=' ') ++boundary;
            if (boundary<end) begin=boundary+1;
        }
        while (begin<end && s[begin]==' ') ++begin;
        memcpy(lines->row[i],s+begin,end-begin);
        lines->row[i][end-begin]=0;
        end=begin;
        while (end && s[end-1]==' ') --end;
    }
    return end;
}

void gb_wrap(gb_lines_t *lines,const char *text,bool bottom)
{
    char normalized[GB_CAPTION_BYTES+1];
    int n=0;
    if (text && valid_utf8((const unsigned char*)text)) {
        size_t len=strlen(text);
        if (len>GB_CAPTION_BYTES) {
            text+=len-GB_CAPTION_BYTES;
            while (continuation(*text)) ++text;
        }
        while (*text) {
            unsigned char c=*text++;
            if (c<=' ') {
                if (!n || normalized[n-1]==' ') continue;
                c=' ';
            }
            normalized[n++]=(char)c;
        }
    }
    if (n && normalized[n-1]==' ') --n;
    lines->count=0;
    if (!n) return;
    for (int count=1;count<=3;count++) {
        lines->count=count;
        if (!fill(lines,normalized,n,bottom,count)) return;
    }
}

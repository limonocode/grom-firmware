#include "check.h"
#include "captions.h"
#include <string.h>

int main(void)
{
    gb_captions_t text={0};
    CHECK(gb_caption(&text,1,false,"Hello"));
    CHECK(gb_caption(&text,1,true,"Yes"));
    CHECK(gb_caption(&text,1,true,"Yes, I can"));
    CHECK(!strcmp(text.user,"Hello") && !strcmp(text.assistant,"Yes, I can"));
    CHECK(!gb_caption(&text,1,true,"\xf0\x80"));
    CHECK(!strcmp(text.assistant,"Yes, I can"));
    CHECK(gb_caption(&text,2,false,""));
    CHECK(!*text.user && !*text.assistant);
    CHECK(!gb_caption(&text,1,true,"late"));
    CHECK(gb_caption(&text,2,true,"next"));
    gb_caption_stop(&text,UINT32_MAX-10);
    CHECK(!gb_caption_tick(&text,100));
    CHECK(gb_caption_tick(&text,GB_HOLD_MS));
    CHECK(!*text.assistant && !*text.user);
    CHECK(!gb_caption(&text,2,true,"old"));
    char large[1301];
    for (int i=0;i<1300;i+=2) memcpy(large+i,"\xc3\xa9",2);
    large[1300]=0;
    CHECK(gb_caption(&text,3,true,large));
    CHECK(strlen(text.assistant)==1024);
    gb_lines_t lines;
    gb_wrap(&lines,"one two three four five six seven eight nine ten eleven twelve",true);
    CHECK(lines.count==3 && strstr(lines.row[2],"twelve"));
    gb_wrap(&lines,"short",false);
    CHECK(lines.count==1 && !strcmp(lines.row[0],"short"));
    gb_wrap(&lines,"words\n with    spaces",true);
    CHECK(lines.count==2);
    gb_wrap(&lines,large,false);
    CHECK(lines.count==3 && strlen(lines.row[2])==32);
    DONE();
}

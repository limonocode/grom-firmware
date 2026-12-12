#include <string.h>
#include "check.h"
#include "emotion_map.h"

int main(void)
{
    const char *moods[] = {"joy", "calm", "anger", "sadness", "interest", "anxiety", "neutral"};
    for (int i = 0; i < 7; i++) {
        const char *face = gb_face_for_mood(moods[i]);
        CHECK(strcmp(GB_EMOTIONS[gb_emotion_index(face)], face) == 0);
    }
    CHECK(strcmp(gb_face_for_mood("unknown"), "neutral") == 0);
    CHECK(strcmp(gb_face_for_mood(NULL), "neutral") == 0);
    CHECK(gb_emotion_index("confused") == 20);
    CHECK(gb_emotion_index("nope") == 0);
    DONE();
}

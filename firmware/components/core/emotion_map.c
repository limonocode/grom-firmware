#include <string.h>
#include "emotion_map.h"

const char *const GB_EMOTIONS[GB_EMOTION_COUNT] = {
    "neutral", "happy", "laughing", "funny", "sad", "angry", "crying", "loving", "embarrassed",
    "surprised", "shocked", "thinking", "winking", "cool", "relaxed", "delicious", "kissy",
    "confident", "sleepy", "silly", "confused",
};

static const char *const MOODS[][2] = {
    {"joy", "happy"}, {"calm", "relaxed"}, {"anger", "angry"}, {"sadness", "sad"},
    {"interest", "thinking"}, {"anxiety", "confused"}, {"neutral", "neutral"},
};

const char *gb_face_for_mood(const char *mood)
{
    if (mood) {
        for (size_t i = 0; i < sizeof(MOODS) / sizeof(MOODS[0]); i++) {
            if (strcmp(mood, MOODS[i][0]) == 0) return MOODS[i][1];
        }
    }
    return "neutral";
}

int gb_emotion_index(const char *face)
{
    if (face) {
        for (int i = 0; i < GB_EMOTION_COUNT; i++) {
            if (strcmp(face, GB_EMOTIONS[i]) == 0) return i;
        }
    }
    return 0;
}

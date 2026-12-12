#pragma once
#ifdef __cplusplus
extern "C" {
#endif
#define GB_EMOTION_COUNT 21
extern const char *const GB_EMOTIONS[GB_EMOTION_COUNT];
/* Map a server mood (joy, calm, anger, sadness, interest, anxiety, neutral) to a face name. */
const char *gb_face_for_mood(const char *mood);
/* Index of a face in GB_EMOTIONS, or 0 (neutral) if unknown. */
int gb_emotion_index(const char *face);
#ifdef __cplusplus
}
#endif

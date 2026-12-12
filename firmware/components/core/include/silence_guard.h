#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct { uint32_t timeout_ms; uint32_t last_voice_ms; } gb_silence_guard_t;
void gb_silence_guard_init(gb_silence_guard_t *g, uint32_t timeout_ms, uint32_t now_ms);
void gb_silence_guard_voice(gb_silence_guard_t *g, uint32_t now_ms);
bool gb_silence_guard_expired(const gb_silence_guard_t *g, uint32_t now_ms);

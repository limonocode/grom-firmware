#include "silence_guard.h"

void gb_silence_guard_init(gb_silence_guard_t *g, uint32_t timeout_ms, uint32_t now_ms)
{
    g->timeout_ms = timeout_ms;
    g->last_voice_ms = now_ms;
}

void gb_silence_guard_voice(gb_silence_guard_t *g, uint32_t now_ms) { g->last_voice_ms = now_ms; }

bool gb_silence_guard_expired(const gb_silence_guard_t *g, uint32_t now_ms)
{
    return (uint32_t)(now_ms - g->last_voice_ms) >= g->timeout_ms; /* wrap-safe */
}

#pragma once
#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

enum { KW_UNSET, KW_ARMED, KW_FIRST, KW_SECOND, KW_SAVED, KW_FAILED, KW_OFF };
esp_err_t simplex_init(void);
bool simplex_read(int16_t *pcm, size_t count);
esp_err_t simplex_write(const int16_t *pcm, size_t count);
bool simplex_gain(int volume);
void keyword_command(bool forget);
int keyword_state(void);
bool keyword_feed(const int16_t *pcm, size_t count, bool idle, bool enabled);

// Minimal stand-ins so the game logic compiles on a PC (tools/hosttest).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
extern int64_t fakeUs;
inline int64_t esp_timer_get_time() { return fakeUs; }
inline uint32_t esp_random() { static uint32_t x = 12345; x = x * 1664525u + 1013904223u; return x >> 8; }
inline uint32_t millis() { return fakeUs / 1000; }
#define constrain(v, lo, hi) ((v) < (lo) ? (lo) : (v) > (hi) ? (hi) : (v))

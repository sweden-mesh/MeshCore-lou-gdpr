#pragma once
#include <stdint.h>

// Whether the moment `at` has come, when it was set no more than `ahead` ms before it. A plain
// "millis() >= at" fails when millis() starts over: after 49.7 days on ESP32, and after 48.5 days on
// nRF52, where it starts over below 2^32 and `at` may be a time that never comes.
//
// Everything further away than `ahead` counts as past, so an old moment does not come back as a
// future one, and a 0 meaning "now" works at any uptime (but for the last `ahead` ms before the
// ESP32's wrap, where it waits for the wrap). Pinned by test/test_time_came.
inline bool timeCame(uint32_t now, uint32_t at, uint32_t ahead) {
  return (uint32_t)(at - now - 1) >= ahead;
}

// For the companions' screens: none of their timers is set further ahead than this, but for the two
// delays the owner sets.
#define SCREEN_AHEAD_MILLIS  60000

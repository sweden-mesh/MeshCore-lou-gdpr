#pragma once

// The shared Arduino stand-in, plus what rweather Crypto's RNG.cpp also calls.
#include "../../mocks/Arduino.h"

inline uint32_t micros() {
  return g_mock_millis * 1000u;
}

#pragma once

#include <cstdint>

// An I2C bus with nothing on it.
struct TwoWire {
  void begin() {}
  void beginTransmission(uint8_t) {}
  uint8_t endTransmission() { return 2; }
};
inline TwoWire Wire;

#pragma once

#include <cstddef>
#include <cstdint>

// Counts the positions put into a telemetry answer.
class CayenneLPP {
public:
  int gps_fields = 0;
  explicit CayenneLPP(size_t) {}
  uint8_t addGPS(uint8_t, float, float, float) { return ++gps_fields; }
};

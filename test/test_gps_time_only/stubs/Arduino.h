#pragma once

// Just enough Arduino for the real MicroNMEALocationProvider, NmeaGpsDriver and MicroNMEA parser:
// a clock the test turns, pins that remember their level, and a serial port the test fills.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctype.h>
#include <deque>
#include "../../mocks/Stream.h"

#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1

inline uint32_t g_ms = 0;
inline uint32_t g_tick = 0;   // how much each look at the clock takes, 0 = the clock stands still in a round
inline int g_pin[64] = {};
inline unsigned long millis() { return g_ms += g_tick; }
inline void delay(uint32_t ms) { g_ms += ms; }
inline void yield() {}
inline void pinMode(int, int) {}
inline void digitalWrite(int pin, int level) { g_pin[pin] = level; }
inline int digitalRead(int pin) { return g_pin[pin]; }

class HardwareSerial : public Stream {
public:
  std::deque<char> in;
  void begin(uint32_t) {}
  void end() {}
  void setPins(int, int) {}
  int available() override { return (int)in.size(); }
  int read() override { char c = in.front(); in.pop_front(); return c; }
};
inline HardwareSerial Serial1;

// The RAK bases' power pins, for RakI2cGpsDriver.
#define WB_IO2 12
#define WB_IO4 14
#define WB_IO5 15

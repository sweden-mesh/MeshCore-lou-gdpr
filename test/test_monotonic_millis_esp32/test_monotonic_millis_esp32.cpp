// On ESP32 millis() starts over at 2^32 ms, after 49.7 days. The nRF52 case is in
// test_monotonic_millis; this suite builds the same header without NRF52_PLATFORM.
#include <gtest/gtest.h>
#include <Arduino.h>
static void randomSeed(unsigned long) {}
static long random(long from, long) { return from; }
#include "helpers/ArduinoHelpers.h"

TEST(MonotonicMillisEsp32, TheUptimeCountsPastTheWrap) {
  g_mock_millis = 0;
  MonotonicMillis uptime;
  for (int day = 0; day < 60; day++) {
    g_mock_millis += 86400000UL;
    uptime.update();
  }
  EXPECT_LT(g_mock_millis / 1000, 11 * 86400UL);   // millis() has started over
  EXPECT_EQ(60ULL * 86400 * 1000, uptime.getMillis());
}

// The last millisecond before the wrap, the wrap itself and the first one after it.
TEST(MonotonicMillisEsp32, EachMillisecondAroundTheWrapCountsOnce) {
  g_mock_millis = 0xFFFFFFFEUL;
  MonotonicMillis uptime;
  for (uint64_t ms = 1; ms <= 3; ms++) {
    g_mock_millis += 1;
    uptime.update();
    EXPECT_EQ(ms, uptime.getMillis());
  }
  EXPECT_EQ(1UL, g_mock_millis);
}

// A loop that comes round twice in the same millisecond must not add anything.
TEST(MonotonicMillisEsp32, AnUpdateWithoutTimePassingAddsNothing) {
  g_mock_millis = 5000;
  MonotonicMillis uptime;
  uptime.update();
  uptime.update();
  EXPECT_EQ(0ULL, uptime.getMillis());
}

// Without update() the counter stands still, which is why every program's loop calls it.
TEST(MonotonicMillisEsp32, NothingIsCountedWithoutAnUpdate) {
  g_mock_millis = 0;
  MonotonicMillis uptime;
  g_mock_millis = 60000;
  EXPECT_EQ(0ULL, uptime.getMillis());
  uptime.update();
  EXPECT_EQ(60000ULL, uptime.getMillis());
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

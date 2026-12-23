// The nRF52 counts time in FreeRTOS ticks (1024 a second), so its millis() starts over after
// 48.5 days, before 2^32 ms. The clock and the uptime must not see that (upstream issue #3565).
#include <gtest/gtest.h>
#include <Arduino.h>
#define NRF52_PLATFORM
#define configTICK_RATE_HZ 1024
static void randomSeed(unsigned long) {}
static long random(long from, long) { return from; }
static uint32_t g_ticks = 0;
static uint32_t xTaskGetTickCount() { return g_ticks; }
#include "helpers/ArduinoHelpers.h"

static const uint32_t DAY_TICKS = 86400UL * configTICK_RATE_HZ;

static void setTicks(uint32_t t) {
  g_ticks = t;
  g_mock_millis = (uint32_t)(((uint64_t)t * 1000) / configTICK_RATE_HZ);   // as the core's millis()
}

TEST(MonotonicMillis, TheClockKeepsTimeWhenTheTickCounterStartsOver) {
  setTicks(0);
  VolatileRTCClock clock;
  clock.setCurrentTime(1800000000UL);
  for (int day = 1; day <= 150; day++) {   // the counter starts over three times
    setTicks(g_ticks + DAY_TICKS);
    clock.tick();
    ASSERT_EQ(1800000000UL + day * 86400UL, clock.getCurrentTime()) << "day " << day;
  }
}

TEST(MonotonicMillis, AClockSetJustBeforeTheWrapStaysRight) {
  setTicks(0xFFFFFFFFUL - 10 * configTICK_RATE_HZ + 1);
  VolatileRTCClock clock;
  clock.setCurrentTime(1800000000UL);
  setTicks(g_ticks + 20 * configTICK_RATE_HZ);
  clock.tick();
  EXPECT_EQ(1800000020UL, clock.getCurrentTime());
}

TEST(MonotonicMillis, UptimeCountsPastTheWrap) {
  setTicks(0);
  MonotonicMillis uptime;
  for (int day = 0; day < 60; day++) { setTicks(g_ticks + DAY_TICKS); uptime.update(); }
  EXPECT_EQ(60ULL * 86400 * 1000, uptime.getMillis());
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

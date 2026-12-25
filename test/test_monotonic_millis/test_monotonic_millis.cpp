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
#include <helpers/UpkeepLogic.h>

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

// Setting the clock throws away the time counted so far, or it would be added to the new time.
TEST(MonotonicMillis, AClockSetAfterADayStartsFromTheNewTime) {
  setTicks(0);
  VolatileRTCClock clock;
  setTicks(DAY_TICKS);
  clock.tick();
  clock.setCurrentTime(1800000000UL);
  EXPECT_EQ(1800000000UL, clock.getCurrentTime());
  setTicks(g_ticks + 5 * configTICK_RATE_HZ);
  clock.tick();
  EXPECT_EQ(1800000005UL, clock.getCurrentTime());
}

TEST(MonotonicMillis, UptimeCountsPastTheWrap) {
  setTicks(0);
  MonotonicMillis uptime;
  for (int day = 0; day < 60; day++) { setTicks(g_ticks + DAY_TICKS); uptime.update(); }
  EXPECT_EQ(60ULL * 86400 * 1000, uptime.getMillis());
}

// The radio watchdog (examples/simple_repeater/UpkeepHooks.cpp) counts silence with the uptime.
// Runs it for 100 days with a packet every `every_s` seconds; returns how often it wanted to act.
static int watchdogActions(uint32_t every_s, bool with_uptime) {
  setTicks(0);
  MonotonicMillis uptime;
  UpkeepWatch watch;
  upkeepWatchStart(&watch, 0, 0);
  int actions = 0;
  for (uint32_t s = 5; s < 100UL * 86400; s += 5) {   // the counter starts over twice
    setTicks(g_ticks + 5 * configTICK_RATE_HZ);
    uptime.update();
    const uint32_t now = with_uptime ? (uint32_t)uptime.getMillis() : g_mock_millis;
    if (upkeepWatchStep(&watch, now, s / every_s, 30) != UPKEEP_WATCH_NONE) actions++;
  }
  return actions;
}

TEST(MonotonicMillis, TheWatchdogDoesNotTakeTheWrapForSilence) {
  EXPECT_EQ(0, watchdogActions(7, true));
  EXPECT_EQ(0, watchdogActions(61, true));
  EXPECT_EQ(0, watchdogActions(607, true));
}

TEST(MonotonicMillis, MillisWouldRestartTheNodeAtTheWrap) {   // why it must be the uptime
  EXPECT_GT(watchdogActions(61, false), 1);
}

TEST(MonotonicMillis, TheWatchdogStillSeesARadioThatHasGoneSilentAcrossTheWrap) {
  setTicks(0xFFFFFFFFUL - 600 * configTICK_RATE_HZ);   // ten minutes before the wrap
  MonotonicMillis uptime;
  UpkeepWatch watch;
  upkeepWatchStart(&watch, 0, 0);
  int minute = 0, reset_at = 0;
  while (reset_at == 0 && minute < 120) {
    setTicks(g_ticks + 60 * configTICK_RATE_HZ);
    uptime.update();
    minute++;
    if (upkeepWatchStep(&watch, (uint32_t)uptime.getMillis(), 0, 30) == UPKEEP_WATCH_RESET) reset_at = minute;
  }
  EXPECT_EQ(31, reset_at);   // the first look past 30 minutes
}

// A radio that hangs just before the wrap must still end in a restart, at the usual times. The
// watchdog restarts only after a full day of evidence, so the node first hears traffic for two days.
TEST(MonotonicMillis, ARadioThatHangsAcrossTheWrapIsResetAndThenTheNodeRestarts) {
  setTicks(0xFFFFFFFFUL - 2 * DAY_TICKS - 600 * configTICK_RATE_HZ);
  MonotonicMillis uptime;
  UpkeepWatch watch;
  upkeepWatchStart(&watch, 0, 0);
  uint32_t packets = 0;
  auto minute = [&](bool heard) {
    setTicks(g_ticks + 60 * configTICK_RATE_HZ);
    uptime.update();
    if (heard) packets++;
    return upkeepWatchStep(&watch, (uint32_t)uptime.getMillis(), packets, 30);
  };
  for (int m = 0; m < 2 * 24 * 60; m++) ASSERT_EQ(UPKEEP_WATCH_NONE, minute(true)) << "minute " << m;
  int reset_at = 0, restart_at = 0;
  for (int m = 1; m <= 120; m++) {   // silence from here, the counter starts over after ten minutes
    const uint8_t action = minute(false);
    if (action == UPKEEP_WATCH_RESET) reset_at = m;
    if (action == UPKEEP_WATCH_RESTART) restart_at = m;
  }
  EXPECT_LT(g_ticks, DAY_TICKS);   // the wrap did happen in this test
  EXPECT_EQ(31, reset_at);         // first look past the limit of 30 minutes
  EXPECT_EQ(61, restart_at);       // first look past twice the limit
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

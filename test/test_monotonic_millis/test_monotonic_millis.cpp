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
#include <helpers/AutoScope.h>
#include <helpers/StatsFormatHelper.h>
#include <helpers/UpkeepLogic.h>
#include <fstream>
#include <sstream>
#include <string>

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

// The core statistics (over the air, on the console) show the time since the start, also past the
// 48.5 days where the raw counter would make the node look newly started.
struct StatsBoard : public mesh::MainBoard {
  uint16_t getBattMilliVolts() override { return 4100; }
  const char* getManufacturerName() const override { return "test"; }
  void reboot() override {}
  uint8_t getStartupReason() const override { return BD_STARTUP_NORMAL; }
};
struct StatsQueue : public mesh::PacketManager {   // only the total is asked for
  mesh::Packet* allocNew() override { return NULL; }
  void free(mesh::Packet*) override {}
  void queueOutbound(mesh::Packet*, uint8_t, uint32_t) override {}
  mesh::Packet* getNextOutbound(uint32_t) override { return NULL; }
  int getOutboundCount(uint32_t) const override { return 0; }
  int getOutboundTotal() const override { return 3; }
  int getFreeCount() const override { return 0; }
  mesh::Packet* getOutboundByIdx(int) override { return NULL; }
  mesh::Packet* removeOutboundByIdx(int) override { return NULL; }
  void queueInbound(mesh::Packet*, uint32_t) override {}
  mesh::Packet* getNextInbound(uint32_t) override { return NULL; }
};

TEST(MonotonicMillis, TheStatisticsShowTheWholeUptimeAfterTheWrap) {
  setTicks(0);
  MonotonicMillis uptime;
  for (int day = 0; day < 50; day++) { setTicks(g_ticks + DAY_TICKS); uptime.update(); }
  ASSERT_LT(g_mock_millis / 1000, 2 * 86400UL);   // millis() has started over
  StatsBoard board;
  StatsQueue queue;
  char reply[160];
  StatsFormatHelper::formatCoreStats(reply, board, uptime.getMillis() / 1000, 0, &queue);
  EXPECT_STREQ("{\"battery_mv\":4100,\"uptime_secs\":4320000,\"errors\":0,\"queue_len\":3}", reply);
}

// `set advert.limit`: a sender that has used up its adverts for the 12 hours is still over the limit
// when the counter starts over.
TEST(MonotonicMillis, TheAdvertLimitHoldsAcrossTheWrap) {
  setTicks(0xFFFFFFFFUL - 60 * configTICK_RATE_HZ);   // a minute before the wrap
  const uint32_t raw_before = g_mock_millis / 1000;
  MonotonicMillis uptime;
  UpkeepAdverts by_uptime = {}, by_millis = {};
  const uint8_t key[UPKEEP_ADVERT_KEY_LEN] = { 1, 2, 3 };
  EXPECT_TRUE(upkeepAdvertAllowed(&by_uptime, key, uptime.getMillis() / 1000, 1));
  EXPECT_TRUE(upkeepAdvertAllowed(&by_millis, key, raw_before, 1));
  setTicks(g_ticks + 120 * configTICK_RATE_HZ);       // two minutes later, a minute past it
  uptime.update();
  EXPECT_FALSE(upkeepAdvertAllowed(&by_uptime, key, uptime.getMillis() / 1000, 1));
  EXPECT_TRUE(upkeepAdvertAllowed(&by_millis, key, g_mock_millis / 1000, 1));   // the raw counter fails here
}

// The companion drops a learned region after three silent hours. With the raw counter the
// wrap would look like silence, minutes after an announcement was heard.
TEST(MonotonicMillis, ALearnedRegionIsKeptAcrossTheWrap) {
  setTicks(0xFFFFFFFFUL - 60 * configTICK_RATE_HZ);
  const uint32_t raw_heard = g_mock_millis / 1000;
  MonotonicMillis uptime;
  const uint32_t heard = uptime.getMillis() / 1000;
  setTicks(g_ticks + 120 * configTICK_RATE_HZ);
  uptime.update();
  EXPECT_FALSE(AutoScope::silent(uptime.getMillis() / 1000, heard));
  EXPECT_TRUE(AutoScope::silent(g_mock_millis / 1000, raw_heard));   // the raw counter fails here
}

// The other two rules of the companion's learned region (examples/companion_radio/MyMesh.cpp):
// two unrepeated sends drop it if a relay was heard in the last ten minutes, and a dropped one is
// not taken again for half an hour. Both compare a stored second with the present one.
TEST(MonotonicMillis, TheMissAndBlockRulesOfALearnedRegionHoldAcrossTheWrap) {
  setTicks(0xFFFFFFFFUL - 60 * configTICK_RATE_HZ);
  const uint32_t raw_relay = g_mock_millis / 1000, raw_until = raw_relay + AUTOSCOPE_BLOCK_SECS;
  MonotonicMillis uptime;
  setTicks(g_ticks + 1 * configTICK_RATE_HZ);
  uptime.update();
  const uint32_t relay = uptime.getMillis() / 1000, until = relay + AUTOSCOPE_BLOCK_SECS;
  setTicks(g_ticks + 120 * configTICK_RATE_HZ);
  uptime.update();
  const uint32_t now = uptime.getMillis() / 1000, raw = g_mock_millis / 1000;
  EXPECT_TRUE(AutoScope::missDrop(AUTOSCOPE_MISS_LIMIT, now, relay));
  EXPECT_FALSE(AutoScope::missDrop(AUTOSCOPE_MISS_LIMIT, raw, raw_relay));   // the raw counter fails here
  EXPECT_LT(now, until);                                // still blocked, as it should be
  setTicks(g_ticks + AUTOSCOPE_BLOCK_SECS * configTICK_RATE_HZ);
  uptime.update();
  EXPECT_GE((uint32_t)(uptime.getMillis() / 1000), until);   // free again after half an hour
  EXPECT_LT(g_mock_millis / 1000, raw_until);                // the raw counter: blocked for weeks
}

// The programs themselves do not compile here, so their source is read: none of them may take
// the raw counter as a point in time in seconds. An age, (millis() - then) / 1000, survives the wrap.
TEST(MonotonicMillis, NoProgramCountsSecondsWithTheRawCounter) {
  static const char* const files[] = {
    "src/helpers/StatsFormatHelper.h",
    "examples/companion_radio/MyMesh.cpp",
    "examples/simple_repeater/MyMesh.cpp",
    "examples/simple_repeater/MeshAliveHooks.cpp",
    "examples/simple_repeater/MqttCommandHooks.cpp",
    "examples/simple_repeater/AutoReply.cpp",
    "examples/simple_repeater/AutoReplyHooks.cpp",
    "examples/simple_repeater/UpkeepHooks.cpp",
    "examples/simple_room_server/MyMesh.cpp",
    "examples/simple_sensor/SensorMesh.cpp",
  };
  for (const char* file : files) {
    std::ifstream in(file);
    ASSERT_TRUE(in.good()) << file << " (run from the project's root)";
    std::string line;
    for (int n = 1; std::getline(in, line); n++) {
      EXPECT_EQ(std::string::npos, line.find("ms->getMillis() / 1000")) << file << ":" << n;
      EXPECT_EQ(std::string::npos, line.find("ms.getMillis() / 1000")) << file << ":" << n;
      EXPECT_EQ(std::string::npos, line.find("millis() / 1000")) << file << ":" << n;   // Arduino's own
    }
  }
}

// A counter nobody updates stands still: each program with its own must do it in its loop.
TEST(MonotonicMillis, EveryProgramUpdatesItsUptime) {
  static const char* const files[] = {
    "examples/companion_radio/MyMesh.cpp", "examples/simple_repeater/MyMesh.cpp",
    "examples/simple_room_server/MyMesh.cpp", "examples/simple_sensor/SensorMesh.cpp",
  };
  for (const char* file : files) {
    std::ifstream in(file);
    std::stringstream text;
    text << in.rdbuf();
    const size_t loop = text.str().find("Mesh::loop() {");
    ASSERT_NE(std::string::npos, loop) << file;
    EXPECT_NE(std::string::npos, text.str().find("  uptime.update();", loop)) << file;
  }
}

// A repeater can sleep half a minute between two loops, and the packet that ends the sleep is
// answered inside Mesh::loop(). Updated after it, the uptime in that answer is the one from before.
TEST(MonotonicMillis, ARepeaterUpdatesItsUptimeBeforeItAnswers) {
  std::ifstream in("examples/simple_repeater/MyMesh.cpp");
  std::stringstream text;
  text << in.rdbuf();
  const size_t loop = text.str().find("MyMesh::loop() {");
  ASSERT_NE(std::string::npos, loop);
  const size_t answers = text.str().find("mesh::Mesh::loop();", loop);
  ASSERT_NE(std::string::npos, answers);
  EXPECT_LT(text.str().find("  uptime.update();", loop), answers);
}

// The rule itself is lou-lib's (test_mesh_clock); here that the repeater asks it.
TEST(MeshClockHook, AnOldTimeServerAdvertIsLeftOutBeforeTheClockIsSet) {
  std::ifstream in("examples/simple_repeater/UpkeepHooks.cpp");
  ASSERT_TRUE(in.good());
  const std::string src((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  size_t at = src.find("void Fork::onAdvert(");
  ASSERT_NE(std::string::npos, at);
  for (const char* line : {"\n  if ((take == 0 && (timestamp & 1) == 0) ||", "\n  if (tag == ntp && timestamp >= MESH_CLOCK_FLOOR && rtcTimePlausible(timestamp, build) &&",
                           "\n      !meshClockIsLive(&_clock_live, timestamp, (uint32_t)(_mesh.uptime.getMillis() / 1000))) return;",
                           "\n  if (take == 0) return;", "\n  if (!meshClockTagAccepted(", "setCurrentTime(take);"}) {
    at = src.find(line, at);
    ASSERT_NE(std::string::npos, at) << line;
  }
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

// The GPS run for the clock alone (LocationProvider::startForTime): it sets the clock, and the
// position is neither kept nor reported. The real provider, driver, sensor manager and NMEA parser,
// with a serial port that plays a receiver. When it starts and stops: lou-lib's test_gps_clock.
#include <gtest/gtest.h>
#include <Arduino.h>
#include <string>
#include "helpers/sensors/EnvironmentSensorManager.h"
#include "helpers/sensors/MicroNMEALocationProvider.h"
#include "helpers/sensors/RakLocationProvider.h"
#include "helpers/CommonGpsPrefs.h"
#include "helpers/GpsClockLogic.h"

void LocationProvider::sendSentence(const char*) {}

// The settings file's hex fields, linked in with the settings class and never used here.
#include <Utils.h>
void mesh::Utils::printHex(Stream&, const uint8_t*, size_t) {}
bool mesh::Utils::fromHex(uint8_t*, int, const char*) { return false; }

static const uint32_t LOST = 1772323200UL;    // 1 March 2026
static const uint32_t NOON = 1798113600UL;    // 24 December 2026, 12:00:00 UTC
static const long NO_DEGREES = 999000000L;      // the parser's own "no position"
enum { POWER = 5, SWITCH = 6 };

struct Clock : mesh::RTCClock {
  uint32_t set_at = g_ms, base = LOST;
  uint32_t getCurrentTime() override { return base + (g_ms - set_at) / 1000; }
  void setCurrentTime(uint32_t time) override { base = time; set_at = g_ms; }
};

static void say(const std::string& body) {
  unsigned sum = 0;
  for (char c : body) sum ^= (unsigned char)c;
  char tail[8];
  snprintf(tail, sizeof(tail), "*%02X\r\n", sum);
  for (char c : "$" + body + tail) if (c) Serial1.in.push_back(c);
}

struct Bench : ::testing::Test {
  Clock clock;
  NmeaGpsDriver driver{Serial1, -1, -1, -1, POWER, nullptr, HIGH, LOW, 9600, SWITCH, HIGH};
  MicroNMEALocationProvider gps{driver, &clock};
  EnvironmentSensorManager sensors{gps};
  uint32_t second = 0;

  void SetUp() override {
    g_ms += 60000;   // never back: the sensor manager keeps its next look in a static
    clock.setCurrentTime(LOST);
    g_pin[SWITCH] = HIGH;
    Serial1.in.clear();
    say("GPTXT,01,01,02,hello");   // the look for a GPS at the start hears it
    sensors.begin();
    Serial1.in.clear();
    ASSERT_TRUE(sensors.isGPSDetected());
    ASSERT_EQ(LOW, g_pin[POWER]);
  }

  // One second of a receiver: with a fix (an invented place), or searching. Silent without power.
  void tick(bool fix, const char* date = "241226") {
    g_ms += 1000;
    if (g_pin[POWER] == HIGH) {
      char t[24], line[120];
      snprintf(t, sizeof(t), "12%02u%02u.00", (unsigned)(second / 60 % 60), (unsigned)(second % 60));
      second++;
      if (fix) {
        snprintf(line, sizeof(line), "GPGGA,%s,5707.4074,N,01439.2593,E,1,09,1.0,210.0,M,35.0,M,,", t);
        say(line);
        snprintf(line, sizeof(line), "GPRMC,%s,A,5707.4074,N,01439.2593,E,0.0,0.0,%s,,,A", t, date);
      } else {
        snprintf(line, sizeof(line), "GPRMC,%s,V,,,,,,,%s,,,N", t, date);
      }
      say(line);
    }
    sensors.loop();
  }

  bool telemetryHasPosition() {
    CayenneLPP lpp(100);
    sensors.querySensors(0xFF, lpp);
    return lpp.gps_fields > 0;
  }

  void expectNoPosition(const char* when) {
    EXPECT_FALSE(gps.isGpsOn()) << when;
    EXPECT_FALSE(gps.isValid()) << when;
    EXPECT_FALSE(gps.hasValidFix()) << when;
    EXPECT_FALSE(gps.getLastFix().valid) << when;
    EXPECT_TRUE(gps.getLatitude() == 0 || gps.getLatitude() == NO_DEGREES) << when << gps.getLatitude();
    EXPECT_TRUE(gps.getLongitude() == 0 || gps.getLongitude() == NO_DEGREES) << when << gps.getLongitude();
    EXPECT_NE(210000, gps.getAltitude()) << when;
    EXPECT_EQ(0.0, sensors.node_lat) << when;      // what an advert with `advert loc share` sends
    EXPECT_EQ(0.0, sensors.node_lon) << when;
    EXPECT_EQ(0.0, sensors.node_altitude) << when;
    EXPECT_STREQ("0", sensors.getSettingByKey("gps")) << when;
    EXPECT_FALSE(telemetryHasPosition()) << when;
  }
};

TEST_F(Bench, TheClockIsSetAndThePositionIsNeitherKeptNorReported) {
  ASSERT_TRUE(gps.startForTime());
  EXPECT_EQ(HIGH, g_pin[POWER]);
  EXPECT_TRUE(gps.isGettingTime());
  for (int i = 0; i < 5; i++) { tick(false); expectNoPosition("searching"); }
  EXPECT_LT(clock.getCurrentTime(), LOST + 60);
  int n = 0;
  while (clock.getCurrentTime() < NOON && n < 20) { tick(true); n++; expectNoPosition("with a fix"); }
  EXPECT_LE(n, 10) << "the time is steady within seconds of the fix";
  EXPECT_NEAR((double)(NOON + second), (double)clock.getCurrentTime(), 2);
  gps.stopForTime();
  EXPECT_EQ(LOW, g_pin[POWER]);
  EXPECT_FALSE(gps.isGettingTime());
  for (int i = 0; i < 5; i++) { tick(true); expectNoPosition("afterwards"); }
}

// The same sentences with the GPS on as usual: every place looked at above does show the position.
TEST_F(Bench, WithTheGpsOnTheSameFixIsReported) {
  gps.setGpsOn(true);
  for (int i = 0; i < 10; i++) tick(true);
  EXPECT_TRUE(gps.isGpsOn());
  EXPECT_TRUE(gps.isValid());
  EXPECT_TRUE(gps.getLastFix().valid);
  EXPECT_NEAR(57.123456, sensors.node_lat, 0.0001);
  EXPECT_NEAR(14.654321, sensors.node_lon, 0.0001);
  EXPECT_TRUE(telemetryHasPosition());
  EXPECT_GE(clock.getCurrentTime(), NOON);
}

TEST_F(Bench, WithoutAFixTheClockStays) {
  ASSERT_TRUE(gps.startForTime());
  for (int i = 0; i < 600; i++) tick(false);
  EXPECT_LT(clock.getCurrentTime(), LOST + 700);
  expectNoPosition("ten minutes without a fix");
}

TEST_F(Bench, AnImpossibleDateDoesNotSetTheClock) {
  ASSERT_TRUE(gps.startForTime());
  for (int i = 0; i < 20; i++) tick(true, "321326");
  EXPECT_GE(clock.getCurrentTime(), LOST) << "not set to 1970 either";
  EXPECT_LT(clock.getCurrentTime(), LOST + 60);
  expectNoPosition("an impossible date");
}

// 1024 weeks ahead (August 2046): it stays searching, and takes the right time when that comes.
TEST_F(Bench, ADateFarAheadDoesNotSetTheClockAndTheRightOneThenDoes) {
  ASSERT_TRUE(gps.startForTime());
  for (int i = 0; i < 20; i++) tick(true, "100846");
  EXPECT_LT(clock.getCurrentTime(), LOST + 60);
  for (int i = 0; i < 10; i++) tick(true);
  EXPECT_NEAR((double)(NOON + second), (double)clock.getCurrentTime(), 2);
}

// A receiver that says an old date before it has the right one: the clock never goes back to it.
TEST_F(Bench, AnOldDateDoesNotSetTheClockAndTheRightOneThenDoes) {
  ASSERT_TRUE(gps.startForTime());
  for (int i = 0; i < 45; i++) { tick(true, "100521"); EXPECT_GE(clock.getCurrentTime(), LOST); }
  for (int i = 0; i < 10; i++) tick(true);
  EXPECT_NEAR((double)(NOON + second), (double)clock.getCurrentTime(), 2);
}

TEST_F(Bench, NotWhenTheGpsIsOnAlready) {
  gps.setGpsOn(true);
  EXPECT_FALSE(gps.startForTime());
  EXPECT_FALSE(gps.isGettingTime());
  gps.stopForTime();
  EXPECT_TRUE(gps.isGpsOn());
  EXPECT_EQ(HIGH, g_pin[POWER]) << "a GPS its owner switched on is not switched off";
}

TEST_F(Bench, NotWhenTheBoardsOwnSwitchIsOff) {
  g_pin[SWITCH] = LOW;
  EXPECT_FALSE(gps.startForTime());
  EXPECT_FALSE(gps.isGettingTime());
  EXPECT_EQ(LOW, g_pin[POWER]);
}

TEST_F(Bench, SwitchedOnByItsOwnerMeanwhileItStaysOnAndReports) {
  ASSERT_TRUE(gps.startForTime());
  tick(true);
  gps.setGpsOn(true);
  EXPECT_FALSE(gps.isGettingTime());
  for (int i = 0; i < 10; i++) tick(true);
  gps.stopForTime();
  EXPECT_TRUE(gps.isGpsOn());
  EXPECT_EQ(HIGH, g_pin[POWER]);
  EXPECT_NEAR(57.123456, sensors.node_lat, 0.0001);
}

TEST_F(Bench, SwitchedOffByItsOwnerMeanwhileItStops) {
  ASSERT_TRUE(gps.startForTime());
  tick(true);
  gps.setGpsOn(false);
  EXPECT_FALSE(gps.isGettingTime());
  EXPECT_EQ(LOW, g_pin[POWER]);
  expectNoPosition("switched off");
}

// A saved `gps period` belongs to a GPS that is on: it must not end the run or start another.
TEST_F(Bench, ASavedPeriodDoesNotTouchTheRun) {
  gps.setGpsPeriod(60);
  gps.setFirstFixTimeout(120);
  gps.setGpsOn(false);
  ASSERT_TRUE(gps.startForTime());
  for (int i = 0; i < 400; i++) tick(false);
  EXPECT_EQ(HIGH, g_pin[POWER]);
  EXPECT_TRUE(gps.isGettingTime());
  for (int i = 0; i < 10; i++) tick(true);
  EXPECT_GE(clock.getCurrentTime(), NOON);
  expectNoPosition("with a period");
  gps.stopForTime();
  for (int i = 0; i < 120; i++) tick(true);
  EXPECT_EQ(LOW, g_pin[POWER]);
}

// The hook in UpkeepHooks.cpp, line for line: rule and provider together, from a start to the end.
static void hook(GpsClockRun* run, LocationProvider* gps, uint32_t uptime, uint32_t clock) {
  if (run->running && !gps->isGettingTime()) gpsClockNotStarted(run);
  const GpsClockStep step = gpsClockStep(run, uptime, clock);
  if (step == GPS_CLOCK_START && !gps->startForTime()) gpsClockNotStarted(run);
  if (step == GPS_CLOCK_STOP) gps->stopForTime();
}

TEST_F(Bench, AStartWithoutTheTimeUntilTheClockIsSet) {
  GpsClockRun run = {};
  const uint32_t boot = g_ms;
  int powered = 0;
  for (int i = 0; i < 700; i++) {
    tick(g_ms - boot > 150000);   // the first fix after two and a half minutes
    hook(&run, &gps, g_ms - boot, clock.getCurrentTime());
    powered += g_pin[POWER] == HIGH;
    expectNoPosition("from the start on");
  }
  EXPECT_GE(clock.getCurrentTime(), NOON);
  EXPECT_LE(powered, 135) << "off within seconds of the time";
  EXPECT_EQ(LOW, g_pin[POWER]);
}

TEST_F(Bench, AStartIndoorsPowersTheGpsForTenMinutesOnce) {
  GpsClockRun run = {};
  const uint32_t boot = g_ms;
  int powered = 0;
  for (int i = 0; i < 7200; i++) {
    tick(false);
    hook(&run, &gps, g_ms - boot, clock.getCurrentTime());
    powered += g_pin[POWER] == HIGH;
  }
  EXPECT_NEAR(600, powered, 1);
  EXPECT_EQ(LOW, g_pin[POWER]);
}

TEST_F(Bench, TheTimeFromElsewhereSwitchesTheGpsOff) {
  GpsClockRun run = {};
  const uint32_t boot = g_ms;
  for (int i = 0; i < 40; i++) { tick(false); hook(&run, &gps, g_ms - boot, clock.getCurrentTime()); }
  ASSERT_EQ(HIGH, g_pin[POWER]);
  clock.setCurrentTime(NOON + 5000);
  hook(&run, &gps, g_ms - boot, clock.getCurrentTime());
  EXPECT_EQ(LOW, g_pin[POWER]);
  EXPECT_NEAR((double)(NOON + 5000), (double)clock.getCurrentTime(), 1);
}

// `gettingGpsTime` holds a node awake for as long as `running` is true.
TEST_F(Bench, SwitchedOnOrOffByItsOwnerTheRunIsOver) {
  for (bool on : {false, true}) {
    GpsClockRun run = {};
    const uint32_t boot = g_ms;
    gps.setGpsOn(false);
    for (int i = 0; i < 40; i++) { tick(false); hook(&run, &gps, g_ms - boot, clock.getCurrentTime()); }
    ASSERT_TRUE(run.running);
    gps.setGpsOn(on);
    tick(false);
    hook(&run, &gps, g_ms - boot, clock.getCurrentTime());
    EXPECT_FALSE(run.running) << on;
    EXPECT_EQ(on ? HIGH : LOW, g_pin[POWER]) << "as its owner left it";
  }
}

// A board where flipping the GPS switch turns the GPS on in software (GPS_SWITCH_TURNS_GPS_ON).
struct SwitchedDriver : NmeaGpsDriver {
  bool flipped = false;
  using NmeaGpsDriver::NmeaGpsDriver;
  bool pollGpsSwitch() override { bool f = flipped; flipped = false; return f; }
};

TEST(GpsSwitch, FlippedOnMeanwhileItIsAnOrdinaryGpsFromThen) {
  Clock clock;
  SwitchedDriver driver(Serial1, -1, -1, -1, POWER);
  MicroNMEALocationProvider gps(driver, &clock);
  ASSERT_TRUE(gps.startForTime());
  driver.flipped = true;
  gps.loop();
  EXPECT_FALSE(gps.isGettingTime());
  EXPECT_TRUE(gps.isGpsOn());
  gps.stopForTime();
  EXPECT_EQ(HIGH, g_pin[POWER]) << "switched on by hand, so the end of the run leaves it on";
  gps.setGpsOn(false);
}

// A provider that does not know the mode: the hook gives up and never touches it again.
struct OldProvider : LocationProvider {
  int stops = 0;
  long getLatitude() override { return 0; }
  long getLongitude() override { return 0; }
  long getAltitude() override { return 0; }
  long satellitesCount() override { return 0; }
  bool isValid() override { return false; }
  long getTimestamp() override { return 0; }
  void reset() override {}
  void begin() override { FAIL() << "not to be powered"; }
  void stop() override { stops++; }
  void loop() override {}
  bool isActive() override { return false; }
};

TEST(GpsHook, AProviderWithoutTheModeIsLeftAlone) {
  OldProvider gps;
  GpsClockRun run = {};
  hook(&run, &gps, GPS_CLOCK_WAIT_MS, LOST);
  EXPECT_FALSE(run.running) << "or an ESP32 would not sleep for ten minutes for nothing";
  hook(&run, &gps, GPS_CLOCK_WAIT_MS + GPS_CLOCK_LIMIT_MS, LOST);
  gps.stopForTime();
  EXPECT_FALSE(gps.isGettingTime());
  EXPECT_EQ(0, gps.stops);
}

struct Prefs : CommonGpsPrefs {
  bool on = false;
  bool isGpsEnabled() const override { return on; }
  void setGpsEnabled(bool e) override { on = e; }
  uint32_t getGpsPeriod() const override { return 0; }
  void setGpsPeriod(uint32_t) override {}
  void structure() override {}
};

TEST_F(Bench, TheConsoleSaysOffAndWhyThePowerIsOnAndGivesNoPosition) {
  Prefs prefs;
  char reply[160];
  prefs.handleCommand("gps", sensors, reply);
  EXPECT_STREQ("> off, continuous", reply);
  ASSERT_TRUE(gps.startForTime());
  for (int i = 0; i < 10; i++) tick(true);
  prefs.handleCommand("gps", sensors, reply);
  EXPECT_STREQ("> off (getting the time), continuous", reply);
  prefs.handleCommand("gps fix", sensors, reply);
  EXPECT_EQ(0, strncmp("> No fix", reply, 8)) << reply;
  EXPECT_FALSE(prefs.on) << "the saved setting is untouched";
}

// The RAK provider chooses between a u-blox on I2C and a serial receiver.
struct Rak : ::testing::Test {
  Clock clock;
  RakI2cGpsDriver ublox;
  RakLocationProvider gps{ublox, &clock};
  void SetUp() override {
    g_ms += 60000;
    clock.setCurrentTime(LOST);
    Serial1.in.clear();
    g_ublox_there = true; g_ublox_fix = false; g_ublox_month = 12; g_ublox_year = 2026;
  }
  void TearDown() override { g_ublox_there = false; }
  void run(int seconds) { for (int i = 0; i < seconds; i++) { g_ms += 1000; gps.loop(); } }
  void expectNoPosition() {
    EXPECT_FALSE(gps.isGpsOn());
    EXPECT_FALSE(gps.isValid());
    EXPECT_FALSE(gps.hasValidFix());
    EXPECT_FALSE(gps.getLastFix().valid);
    EXPECT_NE(57123456, gps.getLatitude());
    EXPECT_NE(14654321, gps.getLongitude());
  }
};

TEST_F(Rak, UbloxSetsTheClockAndKeepsNoPosition) {
  ASSERT_TRUE(gps.autoDetect());
  EXPECT_FALSE(gps.isActive());
  gps.setGpsPeriod(60);                       // a saved period must not begin an ordinary round
  ASSERT_TRUE(gps.startForTime());
  EXPECT_TRUE(gps.isActive());
  EXPECT_TRUE(gps.isGettingTime());
  run(10);
  EXPECT_LT(clock.getCurrentTime(), LOST + 60);
  g_ublox_fix = true;
  run(1);
  EXPECT_NEAR((double)NOON, (double)clock.getCurrentTime(), 1);
  expectNoPosition();
  gps.stopForTime();
  EXPECT_FALSE(gps.isActive());
  run(120);
  EXPECT_FALSE(gps.isActive());
  expectNoPosition();
}

TEST_F(Rak, UbloxOnAsUsualKeepsTheFix) {
  ASSERT_TRUE(gps.autoDetect());
  gps.setGpsOn(true);
  EXPECT_FALSE(gps.startForTime());
  gps.stopForTime();
  EXPECT_TRUE(gps.isActive());
  g_ublox_fix = true;
  run(1);
  EXPECT_EQ(57123456, gps.getLatitude());
  EXPECT_GE(clock.getCurrentTime(), NOON);
}

TEST_F(Rak, UbloxWithAnImpossibleDateLeavesTheClock) {
  ASSERT_TRUE(gps.autoDetect());
  ASSERT_TRUE(gps.startForTime());
  g_ublox_fix = true;
  g_ublox_month = 13;
  run(5);
  EXPECT_GE(clock.getCurrentTime(), LOST) << "not set to 1970 either";
  EXPECT_LT(clock.getCurrentTime(), LOST + 60);
}

TEST_F(Rak, UbloxWithADateFarAheadLeavesTheClock) {
  ASSERT_TRUE(gps.autoDetect());
  ASSERT_TRUE(gps.startForTime());
  g_ublox_fix = true;
  g_ublox_year = 2046;
  run(5);
  EXPECT_LT(clock.getCurrentTime(), LOST + 60);
  g_ublox_year = 2026;
  run(1);
  EXPECT_NEAR((double)NOON, (double)clock.getCurrentTime(), 1);
}

TEST_F(Rak, UbloxSwitchedOnOrOffMeanwhileEndsTheRun) {
  ASSERT_TRUE(gps.autoDetect());
  ASSERT_TRUE(gps.startForTime());
  gps.setGpsOn(true);
  EXPECT_FALSE(gps.isGettingTime());
  gps.stopForTime();
  EXPECT_TRUE(gps.isActive());
  gps.setGpsOn(false);
  ASSERT_TRUE(gps.startForTime());
  gps.setGpsOn(false);
  EXPECT_FALSE(gps.isGettingTime());
  EXPECT_FALSE(gps.isActive());
}

TEST_F(Rak, WithoutAGpsNothingIsStarted) {
  g_ublox_there = false;
  EXPECT_FALSE(gps.autoDetect());
  EXPECT_FALSE(gps.startForTime());
  EXPECT_FALSE(gps.isGettingTime());
  gps.stopForTime();
}

TEST_F(Rak, ASerialReceiverRunsForTheTimeToo) {
  g_ublox_there = false;
  say("GPTXT,01,01,02,hello");
  ASSERT_TRUE(gps.autoDetect());
  ASSERT_TRUE(gps.startForTime());
  EXPECT_TRUE(gps.isGettingTime());
  for (int i = 0; i < 10; i++) {
    char line[120];
    snprintf(line, sizeof(line), "GPGGA,1200%02d.00,5707.4074,N,01439.2593,E,1,09,1.0,210.0,M,35.0,M,,", i);
    say(line);
    snprintf(line, sizeof(line), "GPRMC,1200%02d.00,A,5707.4074,N,01439.2593,E,0.0,0.0,241226,,,A", i);
    say(line);
    run(1);
  }
  EXPECT_NEAR((double)NOON + 9, (double)clock.getCurrentTime(), 4);
  expectNoPosition();
  gps.stopForTime();
  EXPECT_FALSE(gps.isActive());
  EXPECT_FALSE(gps.isGettingTime());
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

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

struct SleepingGps : Bench {
  void sleep() {
    gps.setGpsPeriod(1800);
    gps.setGpsOn(true);
    for (int i = 0; i < 120 && gps.isActive(); i++) tick(true);
    ASSERT_EQ(LOW, g_pin[POWER]) << "asleep after a good fix";
  }
};

TEST_F(SleepingGps, APeriodOfNoughtWakesItForGood) {
  sleep();
  gps.setGpsPeriod(0);
  for (int i = 0; i < 600; i++) tick(true);
  EXPECT_EQ(HIGH, g_pin[POWER]);
}

TEST_F(SleepingGps, APeriodOfNoughtDoesNotKeepASingleFixRunning) {
  gps.setGpsOn(false);
  gps.setGpsPeriod(1800);
  ASSERT_TRUE(gps.startOnce());
  for (int i = 0; i < 300 && g_pin[POWER] == HIGH; i++) tick(true);
  ASSERT_TRUE(gps.isGpsOn()) << "asleep, and the run not yet over";
  gps.setGpsPeriod(0);
  for (int i = 0; i < 600; i++) tick(true);
  EXPECT_EQ(LOW, g_pin[POWER]);
  EXPECT_FALSE(gps.isGpsOn());
}

TEST_F(SleepingGps, APeriodOfNoughtLeavesOneThatIsOffOff) {
  gps.setGpsPeriod(0);
  for (int i = 0; i < 60; i++) tick(true);
  EXPECT_EQ(LOW, g_pin[POWER]);
}

// `gps nav`: what the receiver said in one second, and nothing it did not say.
struct Nav : Bench {
  Prefs prefs;
  // One second of the receiver, the two sentences given whole.
  void hear(const char* gga, const char* rmc, uint32_t ms = 1000) {
    g_ms += ms;
    if (gga) say(gga);
    if (rmc) say(rmc);
    sensors.loop();
  }
  std::string nav() {
    char reply[160];
    memset(reply, 'x', sizeof(reply));
    EXPECT_TRUE(prefs.handleCommand("gps nav", sensors, reply));
    return reply;
  }
};
#define GGA "GPGGA,120000.00,5707.4074,N,01439.2593,E,1,09,1.2,210.4,M,35.0,M,,"
#define RMC "GPRMC,120000.00,A,5707.4074,N,01439.2593,E,10.0,271.5,241226,,,A"

TEST_F(Nav, EverythingTheReceiverSaidIsInOneLine) {
  EXPECT_EQ("> No fix, gps off", nav());
  gps.setGpsOn(true);
  EXPECT_EQ("> No fix", nav());
  say("GPGSA,A,3,01,02,03,04,05,06,07,08,09,,,,1.8,1.0,1.5");
  hear(GGA, RMC);
  EXPECT_EQ("> t=1798113600 pos=57.123456,14.654321 alt=210.4 alt_age=0.0 kmh=18.5 course=271.5 sats=9 hdop=1.2 fix=3D age=0.0", nav());
  g_ms += 2300;
  EXPECT_NE(std::string::npos, nav().find("alt_age=2.3 ")) << nav();
  EXPECT_NE(std::string::npos, nav().find(" age=2.3")) << nav();
  gps.setGpsOn(false);
  EXPECT_NE(std::string::npos, nav().find(" age=2.3")) << "off, the last one is still told, with its age";
  EXPECT_FALSE(prefs.on);
}

TEST_F(Nav, AnOldHeightSaysItsAgeAndIsNotTheNewFixs) {
  gps.setGpsOn(true);
  hear(GGA, RMC);
  for (int i = 0; i < 40; i++) hear("GPGGA,120000.00,5707.4074,N,01439.2593,E,1,04,3.0,,M,,M,,", RMC);
  const std::string line = nav();
  EXPECT_NE(std::string::npos, line.find("alt=210.4 alt_age=40.0 ")) << line;
  EXPECT_NE(std::string::npos, line.find("sats=4 hdop=3.0 fix=- age=0.0")) << line;
}

TEST_F(Nav, WhatWasNeverSaidIsALine) {
  gps.setGpsOn(true);
  // Standing still, many receivers leave the course out; this one leaves out all it may.
  hear("GPGGA,120000.00,5707.4074,N,01439.2593,E,1,04,,,M,,M,,", "GPRMC,120000.00,A,5707.4074,N,01439.2593,E,,,241226,,,A");
  EXPECT_NE(std::string::npos, nav().find(" alt=- alt_age=- kmh=- course=- sats=4 hdop=- fix=- ")) << nav();
}

TEST_F(Nav, StandingStillIsASpeedAndNorthIsACourse) {
  gps.setGpsOn(true);
  hear(GGA, "GPRMC,120000.00,A,5707.4074,N,01439.2593,E,0.0,0.0,241226,,,A");
  EXPECT_NE(std::string::npos, nav().find(" kmh=0.0 course=0.0 ")) << nav();
}

// Each line is one second of the receiver's. A lost sentence is a gap, not the value from before.
#define GGA1 "GPGGA,120001.00,5707.4174,N,01439.2593,E,1,05,2.0,211.0,M,35.0,M,,"
#define RMC1 "GPRMC,120001.00,A,5707.4174,N,01439.2593,E,20.0,90.0,241226,,,A"
#define RMC2 "GPRMC,120002.00,A,5707.4274,N,01439.2593,E,30.0,80.0,241226,,,A"

TEST_F(Nav, ASecondIsToldWhenItIsWholeAndUntilThenTheOneBefore) {
  for (bool gga_first : {true, false}) {
    gps.setGpsOn(true);
    hear(GGA, RMC);
    const std::string first = nav();
    hear(gga_first ? GGA1 : nullptr, gga_first ? nullptr : RMC1);
    EXPECT_NE(std::string::npos, nav().find("t=1798113600 pos=57.123456,")) << nav();
    EXPECT_NE(std::string::npos, nav().find(" kmh=18.5 course=271.5 sats=9 hdop=1.2 ")) << nav();
    EXPECT_NE(std::string::npos, nav().find(" age=1.0")) << nav();
    hear(gga_first ? nullptr : GGA1, gga_first ? RMC1 : nullptr, 100);
    EXPECT_NE(std::string::npos, nav().find("t=1798113601 pos=57.123623,")) << nav();
    EXPECT_NE(std::string::npos, nav().find(" alt=211.0 ")) << nav();
    EXPECT_NE(std::string::npos, nav().find(" kmh=37.0 course=90.0 sats=5 hdop=2.0 ")) << nav();
    EXPECT_NE(std::string::npos, nav().find(" age=0.0")) << nav();
    g_ms += 5000;
  }
}

TEST_F(Nav, ALostSentenceIsAGap) {
  gps.setGpsOn(true);
  hear(GGA, RMC);
  hear(nullptr, RMC1);
  g_ms += 999;
  EXPECT_NE(std::string::npos, nav().find(" sats=9 hdop=1.2 ")) << "still the whole one: " << nav();
  g_ms += 1;
  EXPECT_NE(std::string::npos, nav().find("t=1798113601 pos=57.123623,")) << nav();
  EXPECT_NE(std::string::npos, nav().find(" alt=210.4 alt_age=2.0 kmh=37.0 course=90.0 sats=- hdop=- ")) << nav();
  // the same when the next second comes on time
  hear(nullptr, RMC2, 0);
  EXPECT_NE(std::string::npos, nav().find("t=1798113601 ")) << nav();
  EXPECT_NE(std::string::npos, nav().find(" sats=- hdop=- ")) << nav();
}

TEST_F(Nav, ASpeedTheReceiverNoLongerSaysIsNotTold) {
  gps.setGpsOn(true);
  hear(GGA, RMC);
  hear(GGA1, nullptr);
  g_ms += 1000;
  EXPECT_EQ(0u, nav().find("> t=0 pos=57.123623,")) << nav();
  EXPECT_NE(std::string::npos, nav().find(" kmh=- course=- sats=5 hdop=2.0 ")) << nav();
}

TEST_F(Nav, MidnightIsNotADayBack) {
  gps.setGpsOn(true);
  hear("GPGGA,235959.00,5707.4074,N,01439.2593,E,1,09,1.2,210.4,M,35.0,M,,", "GPRMC,235959.00,A,5707.4074,N,01439.2593,E,10.0,271.5,241226,,,A");
  EXPECT_EQ(0u, nav().find("> t=1798156799 ")) << nav();
  hear("GPGGA,000000.00,5707.4074,N,01439.2593,E,1,09,1.2,210.4,M,35.0,M,,", nullptr);
  EXPECT_EQ(0u, nav().find("> t=1798156799 ")) << nav();
  g_ms += 1000;
  EXPECT_EQ(0u, nav().find("> t=0 ")) << nav();
  hear(nullptr, "GPRMC,000000.00,A,5707.4074,N,01439.2593,E,10.0,271.5,251226,,,A", 0);
  EXPECT_EQ(0u, nav().find("> t=1798156800 ")) << nav();
}

TEST_F(Nav, WithoutATimeOrADateThereIsNoTime) {
  gps.setGpsOn(true);
  hear(GGA, RMC);
  hear(nullptr, "GPRMC,,A,5707.4174,N,01439.2593,E,20.0,90.0,241226,,,A");
  g_ms += 1000;
  EXPECT_EQ(0u, nav().find("> t=0 ")) << nav();
  hear(nullptr, "GPRMC,120005.00,A,5707.4174,N,01439.2593,E,20.0,90.0,,,,A");
  g_ms += 1000;
  EXPECT_EQ(0u, nav().find("> t=0 ")) << nav();
}

TEST_F(Nav, TheFirstSentenceIsToldAtOnce) {
  gps.setGpsOn(true);
  hear(GGA, nullptr);
  EXPECT_NE(std::string::npos, nav().find(" kmh=- course=- sats=9 hdop=1.2 ")) << "there is no whole second to wait with: " << nav();
}

TEST_F(Nav, SentencesWithoutATimeAreNotPutTogether) {
  gps.setGpsOn(true);
  hear("GPGGA,,5707.4074,N,01439.2593,E,1,09,1.2,210.4,M,35.0,M,,", nullptr);
  hear(nullptr, "GPRMC,,A,5707.4174,N,01439.2593,E,20.0,90.0,241226,,,A", 100);
  g_ms += 1000;
  EXPECT_NE(std::string::npos, nav().find(" kmh=37.0 course=90.0 sats=- hdop=- ")) << nav();
}

TEST_F(Nav, TheSameTimeADayLaterIsAnotherSecond) {
  gps.setGpsOn(true);
  hear(GGA, RMC);
  hear(nullptr, "GPRMC,120000.00,A,5707.4174,N,01439.2593,E,20.0,90.0,251226,,,A", 86400000);
  g_ms += 1000;
  EXPECT_EQ(0u, nav().find("> t=1798200000 ")) << nav();
  EXPECT_NE(std::string::npos, nav().find(" kmh=37.0 course=90.0 sats=- hdop=- ")) << nav();
}

// A receiver that says two places a second: the hundredths tell them apart.
TEST_F(Nav, TwiceASecondAreTwoFixes) {
  gps.setGpsOn(true);
  hear(GGA, RMC);
  hear("GPGGA,120000.50,5707.4174,N,01439.2593,E,1,05,2.0,211.0,M,35.0,M,,", nullptr, 500);
  EXPECT_NE(std::string::npos, nav().find(" sats=9 hdop=1.2 ")) << nav();
}

// On a radio the clock goes on between two lines of the same round.
TEST_F(Nav, SpeedIsTheFixsOwnAlsoWhenTheClockTicksMeanwhile) {
  gps.setGpsOn(true);
  g_tick = 1;
  hear(GGA, RMC);
  const std::string line = nav();
  g_tick = 0;
  EXPECT_NE(std::string::npos, line.find(" kmh=18.5 course=271.5 ")) << line;
}

TEST_F(Nav, ItIsTheNewest2DFixAndNotTheKept3DOne) {
  gps.setGpsOn(true);
  say("GPGSA,A,3,01,02,03,04,05,06,07,08,09,,,,1.8,1.0,1.5");
  hear(GGA, RMC);
  for (int i = 0; i < 5; i++) {
    say("GPGSA,A,2,01,02,03,,,,,,,,,,3.8,3.0,2.5");
    hear("GPGGA,120005.00,5708.4074,N,01439.2593,E,1,03,3.0,210.4,M,35.0,M,,", "GPRMC,120005.00,A,5708.4074,N,01439.2593,E,10.0,271.5,241226,,,A");
  }
  EXPECT_NE(std::string::npos, nav().find("t=1798113605 pos=57.140123,14.654321 ")) << nav();
  EXPECT_NE(std::string::npos, nav().find(" fix=2D age=0.0")) << nav();
  EXPECT_NEAR(57123456, gps.getLastFix().latitude, 100) << "the map still has the better one";
}

TEST_F(Nav, BrokenSentencesChangeNothing) {
  gps.setGpsOn(true);
  hear(GGA, RMC);
  const std::string before = nav();
  const std::string wrong = "$GPGGA,120001.00,5807.4074,N,01439.2593,E,1,09,1.2,999.0,M,35.0,M,,*00\r\n";   // a wrong checksum
  for (char c : wrong) Serial1.in.push_back(c);
  say("GPGGA,120001.00,5807");                               // cut off
  say("GPRMC,120001.00,V,5807.4074,N,01439.2593,E,99.0,99.0,241226,,,N");   // says itself that it has no fix
  sensors.loop();
  EXPECT_EQ(before, nav());
}

TEST_F(Nav, WithoutADateTheTimeIsNotAnOldOne) {
  gps.setGpsOn(true);
  hear(GGA, RMC);
  gps.setGpsOn(false);
  gps.setGpsOn(true);
  hear(GGA1, nullptr);
  EXPECT_NE(std::string::npos, nav().find(" age=1.0")) << "still the one from before, with its age";
  g_ms += 1000;
  EXPECT_EQ(0u, nav().find("> t=0 pos=57.123623")) << nav();
}

TEST_F(Nav, ForTheClockAloneNothingIsTold) {
  ASSERT_TRUE(gps.startForTime());
  for (int i = 0; i < 10; i++) tick(true);
  EXPECT_EQ("> No fix, gps off", nav());
}

TEST_F(Nav, TheLongestLineFits) {
  gps.setGpsOn(true);
  say("GPGSA,A,3,01,02,03,04,05,06,07,08,09,,,,1.8,1.0,1.5");
  hear("GPGGA,235959.00,8959.9999,S,17959.9999,W,1,99,25.0,-99999.9,M,35.0,M,,", "GPRMC,235959.00,A,8959.9999,S,17959.9999,W,53995.6,359.9,311299,,,A");
  g_ms += 0xFFFFFFFFUL - 1000;
  EXPECT_NE(std::string::npos, nav().find(" alt=-99999.9 alt_age=4294966.2 kmh=99999.8 course=359.9 sats=99 hdop=25.0 fix=3D age=4294966.2")) << nav();
  EXPECT_LE(nav().size(), 156u) << "with the three characters an app may put before a question";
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

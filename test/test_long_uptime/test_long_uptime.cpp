// The uptime the MQTT status, the web page and "get wifi.status" show, across the points where a
// 32-bit counter starts over: microseconds after 71.6 minutes, milliseconds after 49.7 days.
#include <gtest/gtest.h>
#include "helpers/LongUptime.h"

static const int64_t SEC = 1000000;
static const int64_t DAY = 86400 * SEC;

TEST(LongUptime, CountsPastTheMillisecondWrap) {
  const int64_t wrap = (int64_t)4294967296LL * 1000;   // 2^32 ms in microseconds
  EXPECT_EQ(4294967u, uptimeSecsFromMicros(wrap - 1));
  EXPECT_EQ(4294967u, uptimeSecsFromMicros(wrap));     // 4,294,967.296 s: not back to 0
  EXPECT_EQ(4294968u, uptimeSecsFromMicros(wrap + SEC));
  EXPECT_EQ(400u * 86400, uptimeSecsFromMicros(400 * DAY));
}

TEST(LongUptime, CountsPastTheMicrosecondWrap) {
  EXPECT_EQ(4294u, uptimeSecsFromMicros(4294967296LL));
  EXPECT_EQ(4295u, uptimeSecsFromMicros(4295 * SEC));
}

TEST(LongUptime, WholeSecondsOnly) {
  EXPECT_EQ(0u, uptimeSecsFromMicros(0));
  EXPECT_EQ(0u, uptimeSecsFromMicros(SEC - 1));
  EXPECT_EQ(1u, uptimeSecsFromMicros(SEC));
}

TEST(LongUptime, ALinkUpInTheFirstSecondIsStillUp) {
  EXPECT_EQ(1u, linkUpStamp(0));                       // 0 would mean "not connected"
  EXPECT_EQ(1u, linkUpStamp(1));
  EXPECT_EQ(77u, linkUpStamp(77));
  EXPECT_EQ(0u, linkUpFor(0, linkUpStamp(0)));         // and its age is not 136 years
}

TEST(LongUptime, ALinkUpBeforeTheWrapKeepsItsAge) {
  const uint32_t up = linkUpStamp(uptimeSecsFromMicros(1 * DAY));
  EXPECT_EQ(59u * 86400, linkUpFor(uptimeSecsFromMicros(60 * DAY), up));
  EXPECT_EQ(5u, linkUpFor(up + 5, up));
  EXPECT_EQ(0u, linkUpFor(up, up));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

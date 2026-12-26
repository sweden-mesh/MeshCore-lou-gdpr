// A moment set a little ahead, around the places where millis() starts over.
#include <gtest/gtest.h>
#include "helpers/TimeCame.h"

static const uint32_t NRF52_END = 4194304000UL;   // the last millis() of an nRF52 before it is 0 again
static const uint32_t DAY = 86400000UL;

TEST(TimeCame, AMomentAheadComesWhenItComes) {
  EXPECT_FALSE(timeCame(1000, 9000, 8000));
  EXPECT_FALSE(timeCame(8999, 9000, 8000));
  EXPECT_TRUE(timeCame(9000, 9000, 8000));
  EXPECT_TRUE(timeCame(9001, 9000, 8000));
}

TEST(TimeCame, FurtherAheadThanItCanBeSetIsAnOldOne) {
  EXPECT_FALSE(timeCame(1000, 9000, 8000));
  EXPECT_TRUE(timeCame(1000, 9001, 8000));
}

TEST(TimeCame, AcrossTheEsp32WrapItComesOnTime) {
  const uint32_t now = 0xFFFFFFFFUL - 2999;   // 3 s before the wrap
  const uint32_t at = now + 8000;             // 5 s after it
  EXPECT_FALSE(timeCame(now, at, 8000));
  EXPECT_FALSE(timeCame(0, at, 8000));
  EXPECT_FALSE(timeCame(at - 1, at, 8000));
  EXPECT_TRUE(timeCame(at, at, 8000));
}

// The low battery check: set 8 s ahead just before the nRF52 starts over, a time that never comes.
TEST(TimeCame, AcrossTheNrf52WrapItIsNotWaitedForForEver) {
  const uint32_t at = NRF52_END - 100 + 8000;
  EXPECT_FALSE(timeCame(NRF52_END - 1, at, 8000));
  EXPECT_TRUE(timeCame(0, at, 8000));
  EXPECT_TRUE(timeCame(10 * DAY, at, 8000));
}

// The popup, the backlight and the last Bluetooth write, long ago: after the wrap they are smaller
// numbers' future, and stay past here.
TEST(TimeCame, AnOldMomentDoesNotComeBack) {
  const uint32_t at = 40 * DAY;
  for (uint32_t day = 0; day < 40; day++) EXPECT_TRUE(timeCame(day * DAY + 5, at, 60000)) << day;
  EXPECT_TRUE(timeCame(45 * DAY, at, 60000));
}

TEST(TimeCame, ZeroMeansNowAtAnyUptime) {
  for (uint32_t day = 0; day < 50; day++) EXPECT_TRUE(timeCame(day * 85000000UL, 0, 60000)) << day;
  EXPECT_TRUE(timeCame(30 * DAY, 100, 60000));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

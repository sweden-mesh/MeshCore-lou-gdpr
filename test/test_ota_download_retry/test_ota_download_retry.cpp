#include <gtest/gtest.h>
#include "helpers/OtaDownloadRetry.h"

namespace R = OtaDownloadRetry;

static const uint32_t kDeadline = 360000;

TEST(OtaDownloadRetry, WaitsForTheLinkThenGoesAfterTheBackoff) {
  // Broken at 100 s, link down for 20 s: no pass while it is down, however long.
  EXPECT_EQ(R::Wait::Wait, R::waitStep(false, 100000, 100000, 1, 0, kDeadline));
  EXPECT_EQ(R::Wait::Wait, R::waitStep(false, 100000, 119999, 1, 0, kDeadline));
  // Back at 120 s, well past the first backoff (2 s): go.
  EXPECT_EQ(R::Wait::Go, R::waitStep(true, 100000, 120000, 1, 0, kDeadline));
}

TEST(OtaDownloadRetry, ALinkThatStaysUpStillWaitsTheBackoff) {
  EXPECT_EQ(R::Wait::Wait, R::waitStep(true, 50000, 51999, 1, 0, kDeadline));
  EXPECT_EQ(R::Wait::Go, R::waitStep(true, 50000, 52000, 1, 0, kDeadline));
  EXPECT_EQ(R::Wait::Wait, R::waitStep(true, 50000, 57999, 3, 0, kDeadline));
  EXPECT_EQ(R::Wait::Go, R::waitStep(true, 50000, 58000, 3, 0, kDeadline));
}

TEST(OtaDownloadRetry, BackoffDoublesAndStopsAtThirtyTwoSeconds) {
  EXPECT_EQ(0u, R::backoffMs(0));
  EXPECT_EQ(2000u, R::backoffMs(1));
  EXPECT_EQ(4000u, R::backoffMs(2));
  EXPECT_EQ(8000u, R::backoffMs(3));
  EXPECT_EQ(16000u, R::backoffMs(4));
  EXPECT_EQ(32000u, R::backoffMs(5));
  EXPECT_EQ(32000u, R::backoffMs(9));
}

TEST(OtaDownloadRetry, GivesUpBeforeTheDeadlineSoTheFetchCanSayWhy) {
  const uint32_t last = kDeadline - R::kMarginMs;  // 350 s after the start
  EXPECT_EQ(R::Wait::Wait, R::waitStep(false, 100000, last - 1, 1, 0, kDeadline));
  EXPECT_EQ(R::Wait::GiveUp, R::waitStep(false, 100000, last, 1, 0, kDeadline));
  EXPECT_EQ(R::Wait::GiveUp, R::waitStep(true, 100000, last, 1, 0, kDeadline));
}

TEST(OtaDownloadRetry, TheDeadlineCountsFromUpdateModesStartAcrossTheClockWrap) {
  const uint32_t start = 0xFFFF0000u;  // about 65 s before millis() wraps
  EXPECT_EQ(R::Wait::Go, R::waitStep(true, start + 100000, start + 110000, 1, start, kDeadline));
  EXPECT_EQ(R::Wait::GiveUp, R::waitStep(true, start + 100000, start + 350000, 1, start, kDeadline));
}

TEST(OtaDownloadRetry, RetriesAreCapped) {
  EXPECT_EQ(R::Wait::Go, R::waitStep(true, 0, 40000, R::kMaxRetries, 0, kDeadline));
  EXPECT_EQ(R::Wait::GiveUp, R::waitStep(true, 0, 40000, R::kMaxRetries + 1, 0, kDeadline));
  EXPECT_EQ(R::Wait::GiveUp, R::waitStep(true, 0, 40000, 0, 0, kDeadline));
}

TEST(OtaDownloadRetry, OnlyATransportFailureOrAServerErrorIsRetried) {
  EXPECT_TRUE(R::retryable(-1));    // connection refused / lost
  EXPECT_TRUE(R::retryable(-11));   // read timeout
  EXPECT_TRUE(R::retryable(502));   // a proxy with nothing behind it
  EXPECT_TRUE(R::retryable(503));
  EXPECT_FALSE(R::retryable(404));
  EXPECT_FALSE(R::retryable(403));
  EXPECT_FALSE(R::retryable(416));
  EXPECT_FALSE(R::retryable(200));
}

TEST(OtaDownloadRetry, ContentRangeParses) {
  long f, l, t;
  ASSERT_TRUE(R::parseContentRange("bytes 884736-1765519/1765520", &f, &l, &t));
  EXPECT_EQ(884736, f);
  EXPECT_EQ(1765519, l);
  EXPECT_EQ(1765520, t);
  EXPECT_FALSE(R::parseContentRange("bytes 884736-1765519/*", &f, &l, &t));
  EXPECT_FALSE(R::parseContentRange("bytes */1765520", &f, &l, &t));
  EXPECT_FALSE(R::parseContentRange("bytes 10-5/100", &f, &l, &t));
  EXPECT_FALSE(R::parseContentRange("bytes 10-100/100", &f, &l, &t));
  EXPECT_FALSE(R::parseContentRange("bytes 1-2/3x", &f, &l, &t));
  EXPECT_FALSE(R::parseContentRange("items 1-2/3", &f, &l, &t));
  EXPECT_FALSE(R::parseContentRange("", &f, &l, &t));
  EXPECT_FALSE(R::parseContentRange(nullptr, &f, &l, &t));
}

TEST(OtaDownloadRetry, APartialAnswerResumesOnlyExactlyWhereTheImageStopped) {
  const long total = 1765520, at = 884736;
  EXPECT_EQ(R::Resume::Range,
            R::resumeHow(206, "bytes 884736-1765519/1765520", total - at, at, total));
  EXPECT_EQ(R::Resume::Range,   // no Content-Length (-1): the range alone decides
            R::resumeHow(206, "bytes 884736-1765519/1765520", -1, at, total));
  EXPECT_EQ(R::Resume::Fail,    // another start
            R::resumeHow(206, "bytes 884735-1765519/1765520", -1, at, total));
  EXPECT_EQ(R::Resume::Fail,    // not to the end
            R::resumeHow(206, "bytes 884736-1000000/1765520", 115265, at, total));
  EXPECT_EQ(R::Resume::Fail,    // another image size
            R::resumeHow(206, "bytes 884736-1765520/1765521", total - at + 1, at, total));
  EXPECT_EQ(R::Resume::Fail,    // a length that disagrees with the range
            R::resumeHow(206, "bytes 884736-1765519/1765520", 1000, at, total));
  EXPECT_EQ(R::Resume::Fail, R::resumeHow(206, "", total - at, at, total));
}

TEST(OtaDownloadRetry, AWholeAnswerIsSkippedToWhereTheImageStoppedIfItIsTheSameLength) {
  EXPECT_EQ(R::Resume::Skip, R::resumeHow(200, "", 1765520, 884736, 1765520));
  EXPECT_EQ(R::Resume::Fail, R::resumeHow(200, "", 1765521, 884736, 1765520));
  EXPECT_EQ(R::Resume::Fail, R::resumeHow(200, "", -1, 884736, 1765520));
  EXPECT_EQ(R::Resume::Fail, R::resumeHow(404, "", 9, 884736, 1765520));
  EXPECT_EQ(R::Resume::Fail, R::resumeHow(416, "bytes */1765520", 0, 884736, 1765520));
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

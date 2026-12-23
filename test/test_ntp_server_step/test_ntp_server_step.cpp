#include <gtest/gtest.h>

#include "helpers/NtpServerStep.h"

// The clamp lou-gdpr's MQTTBridge::syncTimeWithNTP applies to a server's answer (L24-65).
namespace {

constexpr uint32_t kNow = 1789000000;

TEST(NtpServerStep, BackwardStepAfterAValidatedReplyIsClamped) {
  bool validated_once = true;
  const auto step = NtpServerStep::apply(kNow, kNow - 30, /*allow_step_back=*/false, validated_once);
  EXPECT_TRUE(step.clamped);
  EXPECT_EQ(kNow - NtpSyncPolicy::kMaxRoutineStepBackSec, step.applied);
}

TEST(NtpServerStep, ClampLimitsAreTheGdprForks) {
  bool validated_once = true;
  // Drift up to 5 s is applied in full, as is a misset clock more than 60 s ahead.
  EXPECT_EQ(kNow - 5, NtpServerStep::apply(kNow, kNow - 5, false, validated_once).applied);
  EXPECT_FALSE(NtpServerStep::apply(kNow, kNow - 5, false, validated_once).clamped);
  EXPECT_TRUE(NtpServerStep::apply(kNow, kNow - 6, false, validated_once).clamped);
  EXPECT_TRUE(NtpServerStep::apply(kNow, kNow - 60, false, validated_once).clamped);
  const auto far = NtpServerStep::apply(kNow, kNow - 61, false, validated_once);
  EXPECT_FALSE(far.clamped);
  EXPECT_EQ(kNow - 61, far.applied);
}

TEST(NtpServerStep, ForwardStepPassesUnchanged) {
  for (bool validated : {false, true}) {
    for (bool forced : {false, true}) {
      bool validated_once = validated;
      for (uint32_t ahead : {1u, 30u, 3600u, 86400u * 300}) {
        const auto step = NtpServerStep::apply(kNow, kNow + ahead, forced, validated_once);
        EXPECT_FALSE(step.clamped);
        EXPECT_EQ(kNow + ahead, step.applied);
      }
    }
  }
}

TEST(NtpServerStep, FirstReplySinceBootStepsBackInFull) {
  bool validated_once = false;
  const auto first = NtpServerStep::apply(kNow, kNow - 30, false, validated_once);
  EXPECT_FALSE(first.clamped);
  EXPECT_EQ(kNow - 30, first.applied);
  EXPECT_TRUE(validated_once);
  // The next one is routine and is clamped.
  EXPECT_TRUE(NtpServerStep::apply(kNow, kNow - 30, false, validated_once).clamped);
}

TEST(NtpServerStep, ForcedSyncStepsBackInFull) {
  bool validated_once = true;
  const auto step = NtpServerStep::apply(kNow, kNow - 30, /*allow_step_back=*/true, validated_once);
  EXPECT_FALSE(step.clamped);
  EXPECT_EQ(kNow - 30, step.applied);
}

TEST(NtpServerStep, AppliedEqualsNtpClockSyncsDecision) {
  // Same rule as the gdpr fork's own path (NtpClockSync::sync).
  for (bool forced : {false, true}) {
    for (bool validated : {false, true}) {
      for (int32_t off : {-120, -61, -60, -30, -6, -5, -1, 0, 1, 60}) {
        bool validated_once = validated;
        const auto ours = NtpServerStep::apply(kNow, kNow + off, forced, validated_once);
        const auto theirs = NtpSyncPolicy::decideStep(
            kNow, kNow + off, NtpSyncPolicy::allowFullStepBack(forced, validated));
        EXPECT_EQ(theirs.applied, ours.applied);
        EXPECT_EQ(theirs.clamped, ours.clamped);
      }
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

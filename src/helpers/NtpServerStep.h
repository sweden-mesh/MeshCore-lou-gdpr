#pragma once

#include <stdint.h>

#include "NtpSyncPolicy.h"

// lou-gdpr (L24-65): the gdpr fork's backward-step clamp, applied to the epoch a validated
// server reply proposes inside lou's clock-trust sync (MQTTBridge::syncTimeWithNTP). The rule
// is NtpSyncPolicy's, as NtpClockSync::sync applies it: the first validated reply since boot
// and a forced sync (`set mqtt.ntp`) step back in full; after that a backward offset of 6-60 s
// moves the clock back 5 s per sync. A forward step, and a fallback to the existing clock,
// pass unchanged.
namespace NtpServerStep {

inline NtpSyncPolicy::StepDecision apply(uint32_t current, uint32_t proposed,
                                         bool allow_step_back, bool& validated_once) {
  const auto step = NtpSyncPolicy::decideStep(
      current, proposed, NtpSyncPolicy::allowFullStepBack(allow_step_back, validated_once));
  validated_once = true;
  return step;
}

}  // namespace NtpServerStep

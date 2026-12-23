#pragma once

#include <stdint.h>

namespace OtaCheckPolicy {

constexpr uint32_t kRefreshMs = 60000;
// The check task's FreeRTOS priority: the idle task's. Its TLS handshake is seconds of CPU on
// core 0; at priority 1, beside the MQTT slots' own handshakes after a boot, it filled every
// gap they left, IDLE0 never ran and the task watchdog restarted the node (L24-60). At the
// idle priority it shares those gaps with IDLE0 and runs only when nothing else wants core 0.
constexpr unsigned kTaskPriority = 0;
enum class Activity : uint8_t { Idle, Check, Update };
enum class Reply : uint8_t { Started, Running, Cached, Busy };

struct State {
  uint32_t completed_ms = 0;
  uint8_t channel = 0;
  bool cached = false;
  Activity activity = Activity::Idle;
};

struct Read {
  Reply reply;
  bool start;
  uint32_t age_ms;
};

inline Read read(State& state, uint32_t now, uint8_t channel) {
  const bool cached = state.cached && state.channel == channel;
  const uint32_t age = now - state.completed_ms;
  const bool start = state.activity == Activity::Idle &&
                     (!cached || age >= kRefreshMs);
  if (start) state.activity = Activity::Check;
  // A fresh result answers at once; a refresh in progress answers Started/Running.
  return {start ? Reply::Started :
          (cached && age < kRefreshMs) ? Reply::Cached :
          state.activity == Activity::Check ? Reply::Running :
          cached ? Reply::Cached : Reply::Busy,
          start, age};
}

// The cached answer's age, for a report that must not start a check (`get ota`).
inline bool peek(const State& state, uint32_t now, uint8_t channel, uint32_t* age_ms) {
  if (!state.cached || state.channel != channel) return false;
  *age_ms = now - state.completed_ms;
  return true;
}

// `get ota` names the newer of the last `ota check` and the last automatic check.
inline bool manualIsLatest(bool manual, uint32_t manual_age_s, bool automatic, uint32_t auto_age_s) {
  return manual && (!automatic || manual_age_s <= auto_age_s);
}

inline void complete(State& state, uint32_t now, uint8_t channel) {
  state.completed_ms = now;
  state.channel = channel;
  state.cached = true;
  state.activity = Activity::Idle;
}

inline bool beginUpdate(State& state) {
  if (state.activity != Activity::Idle) return false;
  state.activity = Activity::Update;
  return true;
}

inline void endUpdate(State& state) { state.activity = Activity::Idle; }

} // namespace OtaCheckPolicy

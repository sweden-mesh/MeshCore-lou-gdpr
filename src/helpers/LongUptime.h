#pragma once
#include <stdint.h>
#if defined(ESP_PLATFORM)
  #include <esp_timer.h>
#endif

// Seconds since boot for the parts that run outside the mesh loop (MQTT, the web page, the
// network link). millis() starts over after 49.7 days; the ESP32's own timer counts microseconds
// in 64 bits and may be read from any task, so nothing has to be shared or updated.
inline uint32_t uptimeSecsFromMicros(int64_t us) { return (uint32_t)(us / 1000000); }

// When a link came up, as it is stored: 0 means "not connected", so second 0 is stored as 1.
inline uint32_t linkUpStamp(uint32_t uptime_secs) { return uptime_secs ? uptime_secs : 1; }
inline uint32_t linkUpFor(uint32_t uptime_secs, uint32_t stamp) {
  return uptime_secs > stamp ? uptime_secs - stamp : 0;
}

#if defined(ESP_PLATFORM)
inline uint32_t longUptimeSecs() { return uptimeSecsFromMicros(esp_timer_get_time()); }
#endif

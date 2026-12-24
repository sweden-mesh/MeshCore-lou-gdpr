#pragma once

// RTClib's DateTime, only what GpsGuard::epochFromFields uses. The real library pulls in I2C.
#include <cstdint>
#include <ctime>

class DateTime {
  uint32_t _epoch;
public:
  DateTime(uint16_t year, uint8_t month, uint8_t day, uint8_t hour, uint8_t minute, uint8_t second) {
    struct tm t = {};
    t.tm_year = year - 1900; t.tm_mon = month - 1; t.tm_mday = day;
    t.tm_hour = hour; t.tm_min = minute; t.tm_sec = second;
    _epoch = (uint32_t)timegm(&t);
  }
  DateTime(const char*, const char*) : _epoch(0) {}   // the build day: GPS_GUARD only, not built here
  uint32_t unixtime() const { return _epoch; }
};

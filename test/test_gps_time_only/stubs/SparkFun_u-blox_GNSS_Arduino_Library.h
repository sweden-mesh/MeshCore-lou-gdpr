#pragma once

#include <Wire.h>

// The RAK12500 (u-blox over I2C) as the test plays it: answers only when it is there and powered.
#define COM_TYPE_UBX 1
#define VAL_CFG_SUBSEC_IOPORT 1
enum { SFE_UBLOX_GNSS_ID_GPS, SFE_UBLOX_GNSS_ID_GALILEO, SFE_UBLOX_GNSS_ID_GLONASS, SFE_UBLOX_GNSS_ID_SBAS,
       SFE_UBLOX_GNSS_ID_BEIDOU, SFE_UBLOX_GNSS_ID_IMES, SFE_UBLOX_GNSS_ID_QZSS };

inline bool g_ublox_there = false, g_ublox_fix = false;
inline int g_ublox_month = 12;
inline int g_ublox_year = 2026;

struct SFE_UBLOX_GNSS {
  bool begin(TwoWire&) { return g_ublox_there; }
  void setI2COutput(int) {}
  void enableGNSS(bool, int) {}
  void setMeasurementRate(int) {}
  void saveConfigSelective(int) {}
  bool getPVT(int) { return true; }
  bool getGnssFixOk(int) { return g_ublox_fix; }
  long getLatitude(int) { return 571234560L; }
  long getLongitude(int) { return 146543210L; }
  long getAltitude(int) { return 210000L; }
  long getSIV(int) { return 9; }
  int getYear(int) { return g_ublox_year; }
  int getMonth(int) { return g_ublox_month; }
  int getDay(int) { return 24; }
  int getHour(int) { return 12; }
  int getMinute(int) { return 0; }
  int getSecond(int) { return 0; }
};

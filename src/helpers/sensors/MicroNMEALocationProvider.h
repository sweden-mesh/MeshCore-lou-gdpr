#pragma once

#include "NmeaGpsDriver.h"
#include "LocationProvider.h"
#include <MicroNMEA.h>
#include <RTClib.h>
#include <string.h>
#include <helpers/GpsClockLogic.h>
#include "GpsGuard.h"   // epochFromFields(); the guard itself only with GPS_GUARD

#ifndef GPS_PERIODIC_ACQUISITION_TIMEOUT_MS
    #define GPS_PERIODIC_ACQUISITION_TIMEOUT_MS 300000UL
#endif
// default limit for the periodic window before the first fix since boot (a cold start
// can take up to ~30 min with a weak sky view); 0 = keep searching until a fix.
// Can be changed at runtime with `gps firstfix`.
#ifndef GPS_FIRST_FIX_TIMEOUT_MS
    #define GPS_FIRST_FIX_TIMEOUT_MS 3600000UL
#endif

// in periodic mode, keep reading after the first valid fix until enough satellites
// are used or the settle time has elapsed
#ifndef GPS_MIN_SATS_FOR_FIX
    #define GPS_MIN_SATS_FOR_FIX 5
#endif
#ifndef GPS_FIX_SETTLE_MS
    #define GPS_FIX_SETTLE_MS 10000UL
#endif

// a 2D fix does not replace a 3D fix younger than this (it is less precise)
#ifndef GPS_3D_FIX_PREFERRED_MS
    #define GPS_3D_FIX_PREFERRED_MS 300000UL
#endif

class MicroNMEALocationProvider : public LocationProvider {
    // MicroNMEA never writes past the length it is given, but its fixed-width field
    // skips can read a few bytes past the end of a malformed sentence. The zeroed tail
    // lets those reads stop on NUL bytes instead of reading the members that follow.
    static constexpr size_t NMEA_BUFFER_LEN = 100;
    static constexpr size_t NMEA_BUFFER_TAIL = 16;
    char _nmeaBuffer[NMEA_BUFFER_LEN + NMEA_BUFFER_TAIL] = {};
    MicroNMEA nmea;
    mesh::RTCClock* _clock;
    NmeaGpsDriver* _driver;
    unsigned long next_check = 0;
    long time_valid = 0;
    unsigned long _last_time_sync = 0;
    uint32_t _gpsPeriodSeconds = 0;
    uint32_t _firstFixTimeoutSeconds = GPS_FIRST_FIX_TIMEOUT_MS / 1000UL;
    unsigned long _nextAcquisition = 0;
    unsigned long _acquisitionStarted = 0;
    unsigned long _firstFixInWindow = 0;
    bool _goodFixInWindow = false;   // a fix that lets the GPS sleep (3D, or fix mode unknown)
    bool _acquiringPeriodically = false;
    unsigned long _onceDeadline = 0;
    bool _forTime = false;           // lou: on for the clock alone (startForTime)
    static const unsigned long TIME_SYNC_INTERVAL = 1800000;

    uint32_t _uart_bytes = 0;
    uint32_t _nmea_checksum_ok = 0;
    uint32_t _nmea_checksum_bad = 0;
    uint32_t _begin_calls = 0;
    uint32_t _stop_calls = 0;
    unsigned long _last_uart_ms = 0;
    unsigned long _last_nmea_ms = 0;
    bool _uart_seen = false;
    bool _nmea_seen = false;
    uint8_t _gsa_fix_mode = 0;      // fix mode from the last GSA: 1 = none, 2 = 2D, 3 = 3D
    unsigned long _gsa_ms = 0;

    LastFix _newestFix;             // lou: also the 2D fixes _lastFix leaves out
#ifndef GPS_NO_NAV
    // lou: what the sentences of one GPS second said, and of the second before it. Nothing goes from
    // one second to the next but the height, which has its own age.
    struct NavSecond {
        Nav nav;
        char time[12] = "";         // hhmmss.ss as the receiver wrote it
        bool gga = false, rmc = false;
    };
    NavSecond _nav, _navBefore;
#endif

    // The n:th field of a sentence the parser has taken, or NULL when it is empty. The parser reads an
    // empty field as 0, which is a height and a speed of its own.
    static const char* field(const char* s, int n) {
        for (; n > 0 && s != NULL; n--) {
            s = strchr(s, ',');
            if (s != NULL) s++;
        }
        return s == NULL || *s == ',' ? NULL : s;
    }

#ifndef GPS_NO_NAV
    // Satellites, precision and height come in GGA; speed, course and the date in RMC.
    void saveNav(bool gga) {
        const char* s = nmea.getSentence();
        char time[sizeof(_nav.time)] = "";
        if (const char* at = field(s, 1)) {
            size_t n = strcspn(at, ",*");
            if (n >= sizeof(time)) n = sizeof(time) - 1;
            memcpy(time, at, n);
            time[n] = 0;
        }
        if (time[0] == 0 || strcmp(time, _nav.time) != 0 || (uint32_t)(millis() - _nav.nav.fix.acquiredAt) > 1000) {
            _navBefore = _nav;
            _nav = NavSecond();
            strcpy(_nav.time, time);
            _nav.nav.altitude = _navBefore.nav.altitude;
            _nav.nav.altitudeAt = _navBefore.nav.altitudeAt;
            _nav.nav.hasAltitude = _navBefore.nav.hasAltitude;
        }
        Nav& nav = _nav.nav;
        nav.fix = _newestFix;
        if (gga) {
            _nav.gga = true;
            nav.satellites = nmea.getNumSatellites();
            nav.hdop = field(s, 8) != NULL ? nmea.getHDOP() : 255;
            long altitude;
            if (field(s, 9) != NULL && nmea.getAltitude(altitude)) {
                nav.altitude = altitude;
                nav.altitudeAt = nav.fix.acquiredAt;
                nav.hasAltitude = true;
            }
        } else {
            _nav.rmc = true;
            // GGA has no date: just after midnight the one the parser holds is yesterday's
            nav.epoch = time[0] != 0 && field(s, 9) != NULL ? currentEpoch() : 0;
            nav.speed = field(s, 7) != NULL ? nmea.getSpeed() : -1;
            nav.course = field(s, 8) != NULL ? nmea.getCourse() : -1;
        }
    }
#endif

    static bool isGsa(const char* id) {   // GPGSA, GNGSA, BDGSA, ...
        const size_t n = strlen(id);
        return n >= 3 && strcmp(id + n - 3, "GSA") == 0;
    }
    // $--GSA,<mode A/M>,<fix 1/2/3>,...
    void parseGsa(const char* s) {
        s = strchr(s, ',');
        if (s != NULL) s = strchr(s + 1, ',');
        if (s != NULL && s[1] >= '1' && s[1] <= '3') {
            _gsa_fix_mode = s[1] - '0';
            _gsa_ms = millis();
        }
    }
    // 0 (unknown) if the receiver does not send GSA, or sent none recently
    uint8_t currentFixMode() const {
        return (_gsa_fix_mode != 0 && (uint32_t)(millis() - _gsa_ms) <= 2000) ? _gsa_fix_mode : 0;
    }
#ifdef GPS_GUARD
    GpsGuard _guard;
#endif

    static uint32_t ageMs(unsigned long timestamp) {
        return (uint32_t)(millis() - timestamp);
    }

    static void formatAge(char* out, size_t out_size, bool seen, unsigned long timestamp) {
        if (!seen) {
            snprintf(out, out_size, "never");
        } else {
            snprintf(out, out_size, "%lu", (unsigned long)ageMs(timestamp));
        }
    }

    void startPeriodicAcquisition() {
        nmea.clear();
        time_valid = 0;
        _driver->begin();
        _driver->reset();
        _acquiringPeriodically = true;
        _acquisitionStarted = millis();
        _firstFixInWindow = 0;
        _goodFixInWindow = false;
    }

    void finishPeriodicAcquisition() {
        if (_firstFixInWindow == 0) fixStatsMiss();
        _driver->stop();
        nmea.clear();      // the parser keeps the last time as valid otherwise
        time_valid = 0;
        _acquiringPeriodically = false;
        _nextAcquisition = millis() + _gpsPeriodSeconds * 1000UL;
    }

    bool saveFix() {
        // only store a fix when the snapshot is coherent (sats > 0).
        // Returns true if the fix was accepted (stored, or kept out by a recent 3D fix).
        if (nmea.getNumSatellites() == 0) return false;
#ifdef GPS_GUARD
        // only plausible, stable fixes become the last fix (position, telemetry, time sync)
        if (!_guard.acceptFix(nmea.getLatitude(), nmea.getLongitude(), nmea.getNumSatellites(),
                              nmea.getHDOP(), getTimestamp())) return false;
#endif
        const uint8_t mode = currentFixMode();
        LastFix fix;
        fix.latitude = nmea.getLatitude();
        fix.longitude = nmea.getLongitude();
        // altitude comes from GGA only: keep the previous one if not available
        if (!nmea.getAltitude(fix.altitude)) {
            fix.altitude = _lastFix.valid ? _lastFix.altitude : 0;
        }
        fix.satellites = nmea.getNumSatellites();
        fix.timestamp = getTimestamp();
        fix.acquiredAt = millis();
        fix.fixMode = mode;
        fix.valid = true;
        _newestFix = fix;
        // a 2D fix is valid but less precise: keep a recent 3D fix instead
        if (mode == 2 && _lastFix.valid && _lastFix.fixMode == 3 &&
            (uint32_t)(millis() - _lastFix.acquiredAt) < GPS_3D_FIX_PREFERRED_MS) return true;
        _lastFix = fix;
        return true;
    }

    void updateTime() {
        if (!nmea.isValid() || (millis() - _last_nmea_ms) > 2000) time_valid = 0;   // no stale time

        if ((long)(millis() - next_check) <= 0) return;
        next_check = millis() + 1000;

        if (!_time_sync_needed && _clock != nullptr &&
            (millis() - _last_time_sync) > TIME_SYNC_INTERVAL) {
            _time_sync_needed = true;
        }
        if (_time_sync_needed && time_valid > 2 && _clock != nullptr && currentEpoch() != 0 && timeSyncAllowed() &&
            (!_forTime || gpsClockUsable(getTimestamp(), rtcBuildDayEpoch(__DATE__)))) {
            _clock->setCurrentTime(getTimestamp());
            _time_sync_needed = false;
            _last_time_sync = millis();
        }
        if (nmea.isValid()) time_valid++;
    }

    // the time sync has had its chance: done, not needed, or refused by GPS_GUARD.
    // updateTime() tries it on the tick where time_valid goes from 3 to 4.
    bool timeSyncSettled() const {
        return _clock == nullptr || !_time_sync_needed || time_valid > 3;
    }

    // the receiver's current date and time, or 0 if a field is out of range
    uint32_t currentEpoch() {
        return GpsGuard::epochFromFields(nmea.getYear(), nmea.getMonth(), nmea.getDay(),
                                         nmea.getHour(), nmea.getMinute(), nmea.getSecond());
    }

    bool timeSyncAllowed() {
#ifdef GPS_GUARD
        return _guard.acceptTime(getTimestamp(), _clock->getCurrentTime());
#else
        return true;
#endif
    }

public:
    MicroNMEALocationProvider(NmeaGpsDriver& driver, mesh::RTCClock* clock = nullptr)
        : nmea(_nmeaBuffer, NMEA_BUFFER_LEN), _clock(clock), _driver(&driver) {}

    void begin() override {
        _begin_calls++;
        _forTime = false;
        _onceDeadline = 0;
        const bool wasActive = _driver->isActive();
        _driver->begin();
        if (!wasActive) {
            _acquisitionStarted = millis();
            _firstFixInWindow = 0;
            _goodFixInWindow = false;
        }
        if (_gpsPeriodSeconds > 0 && _driver->isActive()) {
            nmea.clear();
            time_valid = 0;
            _acquiringPeriodically = true;
            _acquisitionStarted = millis();
            _firstFixInWindow = 0;
            _goodFixInWindow = false;
        }
    }

    void reset() override {
        _driver->reset();
    }

    void stop() override {
        _stop_calls++;
        _forTime = false;
        _onceDeadline = 0;
        _acquiringPeriodically = false;
        _driver->stop();
        nmea.clear();
        time_valid = 0;
    }

    bool isActive() override {
        return _driver->isActive();
    }

    bool hasHardwareEnableState() const override {
        return _driver->hasHardwareEnableState();
    }

    bool isHardwareEnabled() const override {
        return _driver->isHardwareEnabled();
    }

    bool detect(uint32_t timeout_ms) override {
        return _driver->detect(timeout_ms);
    }

    LastFix getNewestFix() const override { return _newestFix; }

#ifndef GPS_NO_NAV
    bool getNav(Nav& nav) const override {
        // until the other sentence of this second is here, or a second has passed without it
        const bool whole = (_nav.gga && _nav.rmc) || (uint32_t)(millis() - _nav.nav.fix.acquiredAt) >= 1000;
        nav = whole || !_navBefore.nav.fix.valid ? _nav.nav : _navBefore.nav;
        return nav.fix.valid;
    }
#endif

    void setGpsPeriod(uint32_t seconds) override {
        _gpsPeriodSeconds = seconds;
        _nextAcquisition = millis();
        _acquiringPeriodically = false;
        // 0 is "always on": a GPS asleep between two looks has no next one to wait for. One that
        // runs for a single fix goes off after it.
        if (seconds == 0 && _gpsOn && _onceDeadline == 0 && !_driver->isActive()) {
            begin();
            reset();
        }
    }

    uint32_t getGpsPeriod() const override {
        return _gpsPeriodSeconds;
    }

    void setFirstFixTimeout(uint32_t seconds) override {
        _firstFixTimeoutSeconds = seconds;
    }

    uint32_t getFirstFixTimeout() const override {
        return _firstFixTimeoutSeconds;
    }

    uint32_t getAcquisitionAge() const override {
        return (uint32_t)(millis() - _acquisitionStarted) / 1000UL;
    }

    bool startOnce() override {
        if (_gpsOn) { // already on, acquire now
            _nextAcquisition = millis();
            return true;
        }
        setGpsOn(true);
        _onceDeadline = millis() + GPS_PERIODIC_ACQUISITION_TIMEOUT_MS;
        return true;
    }

    bool startForTime() override {
        if (_gpsOn) return false;   // on already: it sets the clock itself
        begin();
        if (!_driver->isActive()) {   // the board's own GPS switch is off
            stop();
            return false;
        }
        reset();
        syncTime();
        time_valid = 0;
        _acquiringPeriodically = false;
        _forTime = true;
        return true;
    }

    void stopForTime() override {
        if (_forTime) stop();
    }

    bool isGettingTime() const override { return _forTime; }

    void syncTime() override {
        nmea.clear();
        LocationProvider::syncTime();
    }

    // Position, altitude and satellite count describe the last saved fix
    // Before the first saved fix, fall back to the live parser state
    // (not with GPS_GUARD: an unverified position is never reported).
#ifdef GPS_GUARD
    GpsGuard* getGuard() override { return &_guard; }
    bool hasValidFix() override { return _lastFix.valid; }
    long getLatitude() override { return _lastFix.latitude; }
    long getLongitude() override { return _lastFix.longitude; }
    long getAltitude() override { return _lastFix.altitude; }
#else
    long getLatitude() override {
        return _lastFix.valid || _forTime ? _lastFix.latitude : nmea.getLatitude();
    }
    long getLongitude() override {
        return _lastFix.valid || _forTime ? _lastFix.longitude : nmea.getLongitude();
    }
    long getAltitude() override {
        if (_lastFix.valid || _forTime) return _lastFix.altitude;
        long alt = 0;
        nmea.getAltitude(alt);
        return alt;
    }
#endif

    // GPS time minus clock time, from a current fix with a settled time
    bool getClockOffset(long& offset) override {
        if (_clock == nullptr || !isValid() || time_valid < 3 || currentEpoch() == 0) return false;
        offset = (long)getTimestamp() - (long)_clock->getCurrentTime();
        return true;
    }

    // write the current GPS time to the clock now (caller has done its own checks)
    bool applyTimeNow() override {
        if (_clock == nullptr || !isValid() || time_valid < 3 || currentEpoch() == 0) return false;
        _clock->setCurrentTime(getTimestamp());
        _time_sync_needed = false;
        _last_time_sync = millis();
        return true;
    }
    long satellitesCount() override {
        return _lastFix.valid ? _lastFix.satellites : nmea.getNumSatellites();
    }
    bool isValid() override { return !_forTime && nmea.isValid(); }

    long getTimestamp() override {
        if (!nmea.isValid()) return _lastFix.timestamp;
        uint32_t t = currentEpoch();
        return t != 0 ? t : _lastFix.timestamp;
    }

    void drain() override { _driver->drain(); }
    const char* getSentence() const { return nmea.getSentence(); }

    void sendSentence(const char* sentence) override {
        _driver->sendNmeaSentence(sentence);
    }

    bool waitFor(const char* prefix, uint32_t timeout_ms) override {
        const size_t prefixLength = strlen(prefix);
        const uint32_t deadline = millis() + timeout_ms;
        while ((int32_t)(millis() - deadline) < 0) {
            if (_driver->available() > 0) {
                const char c = (char)_driver->read();
#ifdef GPS_NMEA_DEBUG
                Serial.print(c);
#endif
                if (nmea.process(c) && strncmp(nmea.getSentence(), prefix, prefixLength) == 0) {
                    return true;
                }
            } else {
                yield();
            }
        }
        return false;
    }

    void loop() override {
        if (_driver->pollGpsSwitch()) {
            _gpsOn = true;
            _forTime = false;
        }

        if (_onceDeadline != 0) {
            if (_goodFixInWindow && (long)(_onceDeadline - (millis() + GPS_FIX_SETTLE_MS)) > 0) {
                _onceDeadline = millis() + GPS_FIX_SETTLE_MS;
            }
            if ((long)(millis() - _onceDeadline) >= 0) {
                if (_driver->isActive()) {
                    setGpsOn(false);
                } else { // do not stop twice
                    _gpsOn = false;
                    _onceDeadline = 0;
                    _acquiringPeriodically = false;
                }
            }
        }

        if (_gpsOn && _gpsPeriodSeconds > 0 && !_acquiringPeriodically &&
            (long)(millis() - _nextAcquisition) >= 0) {
            startPeriodicAcquisition();
        }

        while (_driver->available() > 0) {
            const char c = (char)_driver->read();
            _uart_bytes++;
            _last_uart_ms = millis();
            _uart_seen = true;
#ifdef GPS_NMEA_DEBUG
            Serial.print(c);
#endif
            const bool parsed = nmea.process(c);

            if ((c == '\0' || c == '\r' || c == '\n') && nmea.getSentence()[0] != '\0') {
                if (MicroNMEA::testChecksum(nmea.getSentence())) {
                    _nmea_checksum_ok++;
                    _last_nmea_ms = millis();
                    _nmea_seen = true;

                    const char* messageId = nmea.getMessageID();
                    if (isGsa(messageId)) parseGsa(nmea.getSentence());
#ifdef GPS_GUARD
                    if (parsed && !nmea.isValid() &&
                        (strcmp(messageId, "GGA") == 0 || strcmp(messageId, "RMC") == 0)) {
                        _guard.noFix(nmea.getNumSatellites());
                    }
#endif
                    if (parsed && nmea.isValid() &&
                        (strcmp(messageId, "GGA") == 0 || strcmp(messageId, "RMC") == 0)) {
                        if (_forTime) {   // the clock alone: the fix is not kept
#ifdef GPS_GUARD
                            _guard.acceptFix(nmea.getLatitude(), nmea.getLongitude(), nmea.getNumSatellites(),
                                             nmea.getHDOP(), getTimestamp());
#endif
                            continue;
                        }
                        if (!saveFix()) continue;  // incoherent snapshot
#ifndef GPS_NO_NAV
                        saveNav(strcmp(messageId, "GGA") == 0);
#endif
                        if (_firstFixInWindow == 0) {
                            _firstFixInWindow = millis();
                            fixStatsFix((uint32_t)(_firstFixInWindow - _acquisitionStarted));
                        }
                        // after a 2D fix the GPS stays on (up to the acquisition timeout)
                        // to give the receiver a chance to get a 3D fix
                        const uint8_t mode = currentFixMode();
                        if (mode == 0 || mode == 3) _goodFixInWindow = true;
                        if (_acquiringPeriodically && _goodFixInWindow) {
                            // stay on until a pending time sync has been tried, even past the settle
                            // time: after a hot start the fix can come before the time is steady, and
                            // the window would close unsynced until the next period. The acquisition
                            // timeout below still bounds it.
                            if (timeSyncSettled() &&
                                (nmea.getNumSatellites() >= GPS_MIN_SATS_FOR_FIX ||
                                 (uint32_t)(millis() - _firstFixInWindow) >= GPS_FIX_SETTLE_MS)) {
                                finishPeriodicAcquisition();
                            }
                        }
                    }
                } else {
                    _nmea_checksum_bad++;
                }
            }
        }

        // a longer limit until a first fix has been obtained (cold start can be long)
        if (_acquiringPeriodically) {
            const uint32_t limit = _lastFix.valid ? GPS_PERIODIC_ACQUISITION_TIMEOUT_MS
                                                  : _firstFixTimeoutSeconds * 1000UL;
            if (limit > 0 && (uint32_t)(millis() - _acquisitionStarted) >= limit) {
                finishPeriodicAcquisition();
            }
        }

        updateTime();
    }

    void formatDiagnostics(char* out, size_t out_size) override {
        if (out_size == 0) return;

        char uart_age[11];
        char nmea_age[11];
        char fix_age[11];
        formatAge(uart_age, sizeof(uart_age), _uart_seen, _last_uart_ms);
        formatAge(nmea_age, sizeof(nmea_age), _nmea_seen, _last_nmea_ms);
        formatAge(fix_age, sizeof(fix_age), _lastFix.valid, _lastFix.acquiredAt);

        snprintf(out, out_size,
            "en:%u ub:%lu ua:%s ok:%lu bad:%lu na:%s sat:%ld fix:%u fa:%s bc:%lu sc:%lu",
            isActive() ? 1U : 0U,
            (unsigned long)_uart_bytes,
            uart_age,
            (unsigned long)_nmea_checksum_ok,
            (unsigned long)_nmea_checksum_bad,
            nmea_age,
            satellitesCount(),
            isValid() ? 1U : 0U,
            fix_age,
            (unsigned long)_begin_calls,
            (unsigned long)_stop_calls);
        // fix mode from GSA (1 none, 2 2D, 3 3D, 0 no recent GSA)
        const size_t len = strlen(out);
        if (len < out_size) snprintf(out + len, out_size - len, " fm:%u", currentFixMode());
    }
};

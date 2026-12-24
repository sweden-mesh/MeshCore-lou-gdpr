# Tests for the clock from the GPS at a start without the time

Scope: `GpsClockLogic.h` (lou-lib) with `test_gps_clock`, and the time-only mode in `MicroNMEALocationProvider`, `RakLocationProvider`,
`LocationProvider` and `CommonGpsPrefs` with `test_gps_time_only` (`pio test -e native_gps`). The suites did not exist before.
`test_gps_time_only` runs the real provider, driver, sensor manager and NMEA parser against a played receiver.

## [QA Architect] Initial review

16 tests (7 and 9), all pass. `python3 mutgps.py` broke 18 rules one at a time, 17 were noticed.

| Finding | Severity | Suggested fix | Status |
|---|---|---|---|
| A saved GPS period could end the run through the first-fix limit, no test noticed | Medium | Set a limit shorter than the run in the period test | Fixed |
| The RAK provider's u-blox path was untested | High | Play the u-blox library | Fixed, 6 tests |
| Rule and provider were never run together | Medium | Run a whole start: with a fix, indoors, and with the time from elsewhere | Fixed, 3 tests |
| The console's answer was untested | Low | Ask `gps` and `gps fix` during a run | Fixed, 1 test |

## [Senior Test Engineer] First round

The whole start is counted in seconds with power on: 600 indoors, at most 135 with a fix two and a half minutes in. Counting the
power pin, and not a flag, is what shows that the GPS really is off again.

## [QA Architect] Second review

19 tests in `native_gps`. Added lines run (`gcov`, compared with `git diff ceacf654`): 49 of 54. 31 rules broken, 29 noticed.

| Finding | Severity | Suggested fix | Status |
|---|---|---|---|
| A board's own GPS switch flipped on during the run was untested | Medium | A driver that reports the flip | Fixed |
| A provider without the mode was untested | Low | A provider that fails the test if it is powered | Fixed |
| "The clock is not set by an impossible date" also accepted a clock set to 1970 | Medium | Ask for a lower bound too | Fixed, both providers |
| One line in the RAK provider had no effect | Low | Remove it | Fixed |

## [QA Architect] Final verdict

Approved. 28 tests (7 and 21), all pass. Added lines in the four provider files: 54 of 54 run. `GpsClockLogic.h`: 13 of 13 lines and 12 of
12 branches. All 30 broken rules are noticed. The good and the bad path are 11 and 17: 11 tests of a run that works or a GPS that
is on as usual, 17 of refusals, no fix, impossible dates and interruptions.

Not measured: the call in `UpkeepHooks.cpp` and the sleep stop in `MyMesh::hasPendingWork` need the whole mesh. The test repeats the
hook's lines, so a later change to one must be made in the other. They are checked by the builds (Heltec V4, RAK4631, T1000-E) and
on a real Heltec V4 with a GPS. How long a cold receiver takes, and what it draws, is for that bench too.

#pragma once

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// What update mode does when the image download breaks (L24-61). A Wi-Fi drop at half the
// image used to fail the update within milliseconds, though update mode has six minutes. Now
// the fetch waits for the link, then asks for the rest of the image (a Range request) or, from
// a server that ignores Range, the whole image again, of which it throws the part it has away.
// The SHA-256 the signed manifest names still decides whether the slot is ever made bootable,
// and every failure leaves the old image. Outside update mode a break still fails at once: there
// the mesh loop waits on the fetch.
namespace OtaDownloadRetry {

// Passes after the first, at most.
constexpr uint8_t kMaxRetries = 5;
// An open connection that brings no byte for this long counts as broken.
constexpr uint32_t kStallMs = 30000;
// After break n the next pass starts no sooner than kBackoffMs << (n - 1), and only on a link
// that is up: 2, 4, 8, 16, 32 s. A server that is down cannot eat every retry in a second.
constexpr uint32_t kBackoffMs = 2000;
// The wait ends this long before update mode's deadline, so that the fetch reports why.
constexpr uint32_t kMarginMs = 10000;

inline uint32_t backoffMs(uint8_t retry) {
  if (retry == 0) return 0;
  const uint8_t shift = retry - 1 < 4 ? retry - 1 : 4;
  return kBackoffMs << shift;
}

// A pass that ended in this HTTP code (negative: no answer at all) may be tried again.
inline bool retryable(int http_code) { return http_code < 0 || http_code >= 500; }

enum class Wait : uint8_t { Wait, Go, GiveUp };

// One look while waiting before retry `retry` (1 for the first): `broke_ms` is when the pass
// ended, `started_ms` when update mode started, `deadline_ms` its length.
inline Wait waitStep(bool link_up, uint32_t broke_ms, uint32_t now_ms, uint8_t retry,
                     uint32_t started_ms, uint32_t deadline_ms) {
  if (retry == 0 || retry > kMaxRetries) return Wait::GiveUp;
  if ((uint64_t)(uint32_t)(now_ms - started_ms) + kMarginMs >= deadline_ms) return Wait::GiveUp;
  if (link_up && (uint32_t)(now_ms - broke_ms) >= backoffMs(retry)) return Wait::Go;
  return Wait::Wait;
}

// "bytes <first>-<last>/<total>" (RFC 9110 14.4); false for anything else, "*" included.
inline bool parseContentRange(const char* s, long* first, long* last, long* total) {
  if (!s || strncmp(s, "bytes ", 6) != 0) return false;
  const char* p = s + 6;
  char* end;
  if (*p < '0' || *p > '9') return false;
  *first = strtol(p, &end, 10);
  if (*end != '-' || end[1] < '0' || end[1] > '9') return false;
  *last = strtol(end + 1, &end, 10);
  if (*end != '/' || end[1] < '0' || end[1] > '9') return false;
  *total = strtol(end + 1, &end, 10);
  return *end == '\0' && *first <= *last && *last < *total;
}

enum class Resume : uint8_t { Range, Skip, Fail };

// The answer to a retry that asked for the image from byte `written` of `total`: the rest of
// it (206, exactly from there), the whole image again (200, the same length), or neither.
inline Resume resumeHow(int http_code, const char* content_range, long length, long written,
                        long total) {
  if (http_code == 206) {
    long first, last, size;
    if (parseContentRange(content_range, &first, &last, &size) && first == written &&
        last == total - 1 && size == total && (length < 0 || length == total - written)) {
      return Resume::Range;
    }
    return Resume::Fail;
  }
  if (http_code == 200 && length == total) return Resume::Skip;
  return Resume::Fail;
}

}  // namespace OtaDownloadRetry

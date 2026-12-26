#pragma once

#include "helpers/MQTTPacketFilter.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Personal-data forwarding switches (`gdpr.*`). Pure helpers shared by the CLI,
// the /mqtt.json serializer and the bridge; no Arduino or crypto dependencies.
//
// Each switch is one bit of MQTTPrefs::gdpr_flags. A set bit WITHHOLDS that kind
// of data from MQTT, so the all-zero default is the stock Observer and a node
// that never touches these settings publishes exactly what it did before.
// The main switches only set defaults: `gdpr enable` sets every standard bit
// once and any of them can then be cleared on its own; `gdpr.extra` does the
// same for the extra group and is never touched by `gdpr`.
namespace MQTTGdpr {

// Bit positions are persisted in /mqtt.json (gdpr.flags): append only.
// Standard group, set by `gdpr enable`.
static const uint16_t kPublic = 1u << 0;          // gdpr.forward_public off
static const uint16_t kHashChannels = 1u << 1;    // gdpr.forward_hash_channels off
static const uint16_t kPrivateChannels = 1u << 2; // gdpr.forward_private_channels off
static const uint16_t kPositions = 1u << 3;       // gdpr.forward_positions off
static const uint16_t kDirect = 1u << 4;          // gdpr.forward_direct off
static const uint16_t kUnknown = 1u << 5;         // gdpr.forward_unknown off
static const uint16_t kBrokerEmail = 1u << 6;     // gdpr.broker_email off
// Extra group, set by `gdpr.extra enable`.
static const uint16_t kWardriving = 1u << 8;        // gdpr.extra.forward_wardriving off
static const uint16_t kHashNames = 1u << 9;         // gdpr.extra.hash_names on
static const uint16_t kPath = 1u << 10;             // gdpr.extra.forward_path off
static const uint16_t kSignal = 1u << 11;           // gdpr.extra.forward_signal off
static const uint16_t kCompanionAdverts = 1u << 12; // gdpr.extra.forward_companion_adverts off
static const uint16_t kTelemetry = 1u << 13;        // gdpr.extra.forward_telemetry off
static const uint16_t kTrace = 1u << 14;            // gdpr.extra.forward_trace off
static const uint16_t kDiscovery = 1u << 15;        // gdpr.extra.forward_discovery off

static const uint16_t kStandardMask = 0x007Fu;
static const uint16_t kExtraMask = 0xFF00u;
static const uint16_t kAllMask = kStandardMask | kExtraMask;

// Hashtag channels named by `gdpr.channels`. The name holds the leading '#',
// which is part of the key derivation (sha256("#name")[0:16]), so it fits the
// same 23 characters as alert.hashtag.
static const size_t kMaxChannels = 8;
static const size_t kChannelNameSize = 24;

struct Switch {
  const char *name; // CLI name after "gdpr."
  uint16_t flag;
  bool withholdWhenOn; // hash_names withholds when on; forward_* and broker_email when off
};

inline const Switch *switches(size_t *countOut) {
  static const Switch kSwitches[] = {
    { "forward_public", kPublic, false },
    { "forward_hash_channels", kHashChannels, false },
    { "forward_private_channels", kPrivateChannels, false },
    { "forward_positions", kPositions, false },
    { "forward_direct", kDirect, false },
    { "forward_unknown", kUnknown, false },
    { "broker_email", kBrokerEmail, false },
    { "extra.forward_wardriving", kWardriving, false },
    { "extra.hash_names", kHashNames, true },
    { "extra.forward_path", kPath, false },
    { "extra.forward_signal", kSignal, false },
    { "extra.forward_companion_adverts", kCompanionAdverts, false },
    { "extra.forward_telemetry", kTelemetry, false },
    { "extra.forward_trace", kTrace, false },
    { "extra.forward_discovery", kDiscovery, false },
  };
  if (countOut != nullptr) *countOut = sizeof(kSwitches) / sizeof(kSwitches[0]);
  return kSwitches;
}

inline const Switch *findSwitch(const char *name, size_t len) {
  if (name == nullptr) return nullptr;
  size_t count = 0;
  const Switch *all = switches(&count);
  for (size_t i = 0; i < count; ++i) {
    if (strlen(all[i].name) == len && memcmp(all[i].name, name, len) == 0) return &all[i];
  }
  return nullptr;
}

// The value `get gdpr.<name>` reports: "on" or "off" in the switch's own sense.
inline bool switchIsOn(const Switch &sw, uint16_t flags) {
  const bool withheld = (flags & sw.flag) != 0;
  return sw.withholdWhenOn ? withheld : !withheld;
}

inline uint16_t setSwitch(uint16_t flags, const Switch &sw, bool on) {
  const bool withhold = sw.withholdWhenOn ? on : !on;
  return withhold ? static_cast<uint16_t>(flags | sw.flag) : static_cast<uint16_t>(flags & ~sw.flag);
}

// The `email` claim of the broker login token: none when gdpr.broker_email is
// off or no email is set. The `owner` claim is not a gdpr switch and stays.
inline const char *brokerEmail(uint16_t flags, const char *configured) {
  if ((flags & kBrokerEmail) != 0 || configured == nullptr || configured[0] == '\0') return nullptr;
  return configured;
}

// `get gdpr` / `get gdpr.extra`: on when the whole group withholds, off when
// none of it does, partial in between.
inline const char *groupState(uint16_t flags, uint16_t groupMask) {
  const uint16_t set = flags & groupMask;
  if (set == 0) return "off";
  return set == groupMask ? "on" : "partial";
}

// `gdpr enable|disable` and `gdpr.extra enable|disable` touch only their group.
inline uint16_t setGroup(uint16_t flags, uint16_t groupMask, bool enable) {
  return enable ? static_cast<uint16_t>(flags | groupMask) : static_cast<uint16_t>(flags & ~groupMask);
}

// `value` without the white space around it: where it begins, and its length.
inline size_t trimmed(const char *value, size_t len, const char **beginOut) {
  while (len > 0 && MQTTPacketFilter::isAsciiSpace(*value)) {
    value++;
    len--;
  }
  while (len > 0 && MQTTPacketFilter::isAsciiSpace(value[len - 1])) len--;
  *beginOut = value;
  return len;
}

// `yes` or `no` as the whole value: "enable"/"disable" for the main switches,
// "on"/"off" for the others.
inline bool parseChoice(const char *value, const char *yes, const char *no, bool *out) {
  const char *begin = nullptr;
  const size_t len = trimmed(value, strlen(value), &begin);
  *out = MQTTPacketFilter::tokenEquals(begin, len, yes);
  return *out || MQTTPacketFilter::tokenEquals(begin, len, no);
}

// A stored channel name: '#' plus 1..22 printable ASCII characters, no space,
// comma (the list separator) or second '#'.
inline bool channelNameValid(const char *name) {
  if (name == nullptr || name[0] != '#') return false;
  const size_t len = strlen(name);
  if (len < 2 || len >= kChannelNameSize) return false;
  for (size_t i = 1; i < len; ++i) {
    const char c = name[i];
    if (c <= ' ' || c > '~' || c == ',' || c == '#') return false;
  }
  return true;
}

// Parse `gdpr.channels <#a,#b,...>`. Each entry may omit its '#'; an empty
// value (or "none") clears the list. At most kMaxChannels entries, each a
// valid name once the '#' is added; a repeated name is stored once. Unused
// entries are zeroed. Leaves `names` untouched on failure.
inline bool parseChannelList(const char *input, char names[kMaxChannels][kChannelNameSize],
                             size_t *countOut) {
  const char *begin = nullptr;
  const size_t len = trimmed(input, strlen(input), &begin);
  char parsed[kMaxChannels][kChannelNameSize] = {};
  size_t count = 0;

  if (len != 0 && !MQTTPacketFilter::tokenEquals(begin, len, "none")) {
    for (const char *cursor = input;; cursor++) {
      const size_t span = strcspn(cursor, ",");
      const int n = static_cast<int>(trimmed(cursor, span, &begin));
      char name[kChannelNameSize];
      const int written = snprintf(name, sizeof(name), "%s%.*s", *begin == '#' ? "" : "#", n, begin);
      if (written >= static_cast<int>(sizeof(name)) || !channelNameValid(name)) return false;
      size_t i = 0;
      while (i < count && strcmp(parsed[i], name) != 0) i++;
      if (i == kMaxChannels) return false;
      if (i == count) strcpy(parsed[count++], name);
      cursor += span;
      if (*cursor == '\0') break;
    }
  }

  memcpy(names, parsed, sizeof(parsed));
  *countOut = count;
  return true;
}

// "#a,#b" for `get gdpr.channels`; empty string for an empty list. Returns
// false (and an empty string) if outSize cannot hold the whole list.
inline bool formatChannelList(const char names[kMaxChannels][kChannelNameSize], char *out, size_t outSize) {
  out[0] = '\0';
  size_t used = 0;
  for (size_t i = 0; i < kMaxChannels; ++i) {
    if (names[i][0] == '\0') continue;
    used += snprintf(out + used, outSize - used, "%s%s", used > 0 ? "," : "", names[i]);
    if (used >= outSize) {
      out[0] = '\0';
      return false;
    }
  }
  return true;
}

} // namespace MQTTGdpr

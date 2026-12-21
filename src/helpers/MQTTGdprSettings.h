#pragma once

#include <stddef.h>
#include <stdint.h>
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
  bool withhold_when_on; // hash_names withholds when on; forward_* and broker_email when off
};

inline const Switch *switches(size_t *count_out) {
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
  if (count_out != nullptr) *count_out = sizeof(kSwitches) / sizeof(kSwitches[0]);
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
  return sw.withhold_when_on ? withheld : !withheld;
}

inline uint16_t setSwitch(uint16_t flags, const Switch &sw, bool on) {
  const bool withhold = sw.withhold_when_on ? on : !on;
  return withhold ? static_cast<uint16_t>(flags | sw.flag) : static_cast<uint16_t>(flags & ~sw.flag);
}

// The `email` claim of the broker login token: none when gdpr.broker_email is
// off or no email is set. The `owner` claim is not a gdpr switch and stays.
inline const char *brokerEmail(uint16_t flags, const char *configured) {
  if ((flags & kBrokerEmail) != 0 || configured == nullptr || configured[0] == '\0') return nullptr;
  return configured;
}

enum class GroupState : uint8_t { Off, Partial, On };

// `get gdpr` / `get gdpr.extra`: on when the whole group withholds, off when
// none of it does, partial in between.
inline GroupState groupState(uint16_t flags, uint16_t group_mask) {
  const uint16_t set = flags & group_mask;
  if (set == 0) return GroupState::Off;
  return set == group_mask ? GroupState::On : GroupState::Partial;
}

inline const char *groupStateName(GroupState state) {
  switch (state) {
  case GroupState::On:
    return "on";
  case GroupState::Partial:
    return "partial";
  default:
    return "off";
  }
}

// `gdpr enable|disable` and `gdpr.extra enable|disable` touch only their group.
inline uint16_t setGroup(uint16_t flags, uint16_t group_mask, bool enable) {
  return enable ? static_cast<uint16_t>(flags | group_mask) : static_cast<uint16_t>(flags & ~group_mask);
}

inline size_t trimmedLength(const char *value, const char **begin_out) {
  const char *begin = value;
  while (*begin == ' ' || *begin == '\t')
    begin++;
  const char *end = begin + strlen(begin);
  while (end > begin && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n'))
    end--;
  *begin_out = begin;
  return static_cast<size_t>(end - begin);
}

inline bool tokenIs(const char *value, const char *token) {
  if (value == nullptr) return false;
  const char *begin = nullptr;
  const size_t len = trimmedLength(value, &begin);
  return len == strlen(token) && memcmp(begin, token, len) == 0;
}

// "enable"/"disable" for the main switches, "on"/"off" for the others.
inline bool parseEnable(const char *value, bool *enable_out) {
  if (enable_out == nullptr) return false;
  if (tokenIs(value, "enable")) {
    *enable_out = true;
    return true;
  }
  if (tokenIs(value, "disable")) {
    *enable_out = false;
    return true;
  }
  return false;
}

inline bool parseOnOff(const char *value, bool *on_out) {
  if (on_out == nullptr) return false;
  if (tokenIs(value, "on")) {
    *on_out = true;
    return true;
  }
  if (tokenIs(value, "off")) {
    *on_out = false;
    return true;
  }
  return false;
}

// A stored channel name: '#' plus 1..22 printable ASCII characters, no space
// or comma (the list separator).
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
                             size_t *count_out) {
  if (input == nullptr || names == nullptr) return false;
  const char *begin = nullptr;
  const size_t len = trimmedLength(input, &begin);
  const char *end = begin + len;

  char parsed[kMaxChannels][kChannelNameSize];
  memset(parsed, 0, sizeof(parsed));
  size_t count = 0;

  if (len != 0 && !(len == 4 && memcmp(begin, "none", 4) == 0)) {
    const char *cursor = begin;
    for (;;) {
      const char *comma = cursor;
      while (comma < end && *comma != ',')
        comma++;
      const char *tb = cursor;
      const char *te = comma;
      while (tb < te && (*tb == ' ' || *tb == '\t'))
        tb++;
      while (te > tb && (te[-1] == ' ' || te[-1] == '\t'))
        te--;

      char name[kChannelNameSize + 1];
      size_t n = static_cast<size_t>(te - tb);
      const bool has_hash = n > 0 && *tb == '#';
      if (n == 0 || n + (has_hash ? 0 : 1) >= kChannelNameSize) return false;
      size_t pos = 0;
      if (!has_hash) name[pos++] = '#';
      memcpy(name + pos, tb, n);
      name[pos + n] = '\0';
      if (!channelNameValid(name)) return false;

      bool duplicate = false;
      for (size_t i = 0; i < count; ++i) {
        if (strcmp(parsed[i], name) == 0) duplicate = true;
      }
      if (!duplicate) {
        if (count >= kMaxChannels) return false;
        memcpy(parsed[count++], name, strlen(name) + 1);
      }

      if (comma >= end) break;
      cursor = comma + 1;
    }
  }

  memcpy(names, parsed, sizeof(parsed));
  if (count_out != nullptr) *count_out = count;
  return true;
}

// "#a,#b" for `get gdpr.channels`; empty string for an empty list. Returns
// false (and an empty string) if out_size cannot hold the whole list.
inline bool formatChannelList(const char names[kMaxChannels][kChannelNameSize], char *out, size_t out_size) {
  if (out == nullptr || out_size == 0) return false;
  out[0] = '\0';
  size_t used = 0;
  for (size_t i = 0; i < kMaxChannels; ++i) {
    if (names[i][0] == '\0') continue;
    const size_t n = strlen(names[i]);
    const size_t need = n + (used > 0 ? 1 : 0);
    if (used + need >= out_size) {
      out[0] = '\0';
      return false;
    }
    if (used > 0) out[used++] = ',';
    memcpy(out + used, names[i], n);
    used += n;
    out[used] = '\0';
  }
  return true;
}

} // namespace MQTTGdpr

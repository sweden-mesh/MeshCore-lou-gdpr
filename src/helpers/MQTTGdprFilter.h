#pragma once

#include <stddef.h>
#include <stdint.h>

#include "MQTTGdprSettings.h"

namespace mesh {
class Packet;
}

// What the gdpr.* switches do to one packet, before it is queued for MQTT.
//
// A kind of personal data that lives in the payload (message text, an advert's
// position or name) is dropped whole, never edited: editing a payload breaks the
// advert signature and splits the packet hash from every other observer's. Only
// data outside the hash is stripped in place: the path, the radio signal and the
// observer's own name (`origin`).
namespace MQTTGdpr {

// Which key a channel packet (GRP_TXT, GRP_DATA) verifies under. The node has no
// channel table, so it can only recognise the keys it is given: Public and
// #wardriving built in, plus gdpr.channels. Anything else counts as private.
enum class ChannelClass : uint8_t { None, Public, Wardriving, Hashtag, Private };

struct PacketFacts {
  uint8_t payload_type = 0;
  ChannelClass channel = ChannelClass::None;  // payload types 5 and 6 only
  uint8_t advert_type = 0;                    // ADV_TYPE_* of an advert's app data
  bool advert_has_position = false;
  bool own_advert = false;                    // the advert carries this observer's key
};

static const uint8_t kStripPath = 1u << 0;    // path_len 0, path gone from raw and JSON
static const uint8_t kStripSignal = 1u << 1;  // SNR, RSSI and score omitted
static const uint8_t kStripOrigin = 1u << 2;  // origin is the key prefix, not the name

struct Decision {
  bool keep;
  uint8_t strip;
};

// Payload types (src/Packet.h) and advert kinds (AdvertDataHelpers.h), restated
// so the decision stays a pure function the host tests can include on its own.
static const uint8_t kTypeReq = 0x00;
static const uint8_t kTypeResponse = 0x01;
static const uint8_t kTypeTxtMsg = 0x02;
static const uint8_t kTypeAck = 0x03;
static const uint8_t kTypeAdvert = 0x04;
static const uint8_t kTypeGrpTxt = 0x05;
static const uint8_t kTypeGrpData = 0x06;
static const uint8_t kTypeAnonReq = 0x07;
static const uint8_t kTypePath = 0x08;
static const uint8_t kTypeTrace = 0x09;
static const uint8_t kTypeMultipart = 0x0A;
static const uint8_t kTypeControl = 0x0B;
static const uint8_t kAdvertChat = 1;
static const uint8_t kAdvertSensor = 4;

inline bool channelWithheld(ChannelClass channel, uint16_t flags) {
  switch (channel) {
    case ChannelClass::Public: return (flags & kPublic) != 0;
    case ChannelClass::Wardriving: return (flags & kWardriving) != 0;
    case ChannelClass::Hashtag: return (flags & kHashChannels) != 0;
    default: return (flags & kPrivateChannels) != 0;  // matched by no known key
  }
}

inline bool payloadWithheld(const PacketFacts& facts, uint16_t flags) {
  switch (facts.payload_type) {
    case kTypeGrpTxt:
    case kTypeGrpData:
      return channelWithheld(facts.channel, flags);
    case kTypeAdvert:
      // The observer's own advert always goes out: an observer that hides its
      // own position should not advertise one.
      if (facts.own_advert) return false;
      if (facts.advert_type == kAdvertChat && (flags & kCompanionAdverts) != 0) return true;
      return facts.advert_has_position && (flags & kPositions) != 0 &&
             (facts.advert_type == kAdvertChat || facts.advert_type == kAdvertSensor);
    case kTypeTxtMsg:
    case kTypeAnonReq:
    case kTypeAck:
      return (flags & kDirect) != 0;
    case kTypeReq:
    case kTypeResponse:
      // Telemetry travels encrypted inside these and cannot be told apart.
      return (flags & kTelemetry) != 0;
    case kTypePath:
      return false;
    case kTypeTrace:
      // A trace's path is one SNR per hop and its payload is the route, and
      // path_len is part of its hash: it cannot be stripped, only dropped.
      return (flags & (kTrace | kPath | kSignal)) != 0;
    case kTypeControl:
      return (flags & kDiscovery) != 0;
    default:
      // MULTIPART, RAW_CUSTOM and the reserved 12-14: no documented layout.
      return (flags & kUnknown) != 0;
  }
}

inline Decision decide(const PacketFacts& facts, uint16_t flags) {
  Decision d = {true, 0};
  if (flags == 0) return d;
  if (payloadWithheld(facts, flags)) {
    d.keep = false;
    return d;
  }
  if (flags & kPath) d.strip |= kStripPath;
  if (flags & kSignal) d.strip |= kStripSignal;
  if (flags & kHashNames) d.strip |= kStripOrigin;
  return d;
}

// Which facts decide() needs for these flags: a channel MAC check costs an
// HMAC per candidate key, so it runs only when a channel switch is set.
static const uint16_t kChannelFlags = kPublic | kHashChannels | kPrivateChannels | kWardriving;

// A channel key the node can test a packet against: the first byte of
// sha256(key) (the packet's channel hash) and the 16-byte key itself.
struct ChannelKey {
  uint8_t hash;
  uint8_t key[16];
};

// Keys of gdpr.channels, derived once when the list changes rather than per
// packet. `from` holds the names they were derived from.
struct ChannelKeys {
  ChannelKey keys[kMaxChannels];
  uint8_t count;
  char from[kMaxChannels][kChannelNameSize];
};

// sha256("#name")[0:16] and its channel hash, as the companion app derives a
// hashtag channel.
ChannelKey hashtagKey(const char* name);

// Re-derive `keys` if `names` differs from what they were derived from.
// Returns true when it re-derived.
bool refreshChannelKeys(const char names[kMaxChannels][kChannelNameSize], ChannelKeys* keys);

// The built-in keys: Public and #wardriving.
const ChannelKey& publicKey();
const ChannelKey& wardrivingKey();

// True when a GRP_TXT/GRP_DATA payload ([channel hash][MAC][ciphertext])
// carries this key's hash and its MAC verifies, as Mesh::onRecvPacket checks it.
bool channelMatches(const ChannelKey& key, const uint8_t* payload, int payload_len);

ChannelClass classifyChannel(const uint8_t* payload, int payload_len, const ChannelKeys* listed);

// Facts of `packet` for `flags`. `own_pub_key` (32 bytes) may be null.
PacketFacts factsFor(const mesh::Packet& packet, uint16_t flags, const uint8_t* own_pub_key,
                     const ChannelKeys* listed);

// kStripPath, applied to a queued copy: path_len 0 in the packet, and the path
// cut out of its wire bytes `raw` (header, transport codes, path_len, path,
// payload) with `raw_len` shortened to match. The packet hash does not cover
// the path (except a TRACE's, which decide() drops instead), so it is unchanged.
// `raw` may be null. Returns false, with *raw_len 0, if `raw` does not hold the
// path its path_len announces; the caller then publishes the stripped packet
// re-serialized rather than bytes that still carry a path.
bool stripPath(mesh::Packet* packet, uint8_t* raw, uint8_t* raw_len);

// kStripOrigin: `origin` becomes the first 6 bytes of the node key as 12
// uppercase hex characters, the same digits that start `origin_id`.
static const size_t kHashedOriginLen = 12;
void hashedOrigin(const uint8_t* pub_key, char* out, size_t out_size);

}  // namespace MQTTGdpr

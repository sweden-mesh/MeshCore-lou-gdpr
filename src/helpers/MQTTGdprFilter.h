#pragma once

#include "MQTTGdprSettings.h"

#include <Packet.h>
#include <helpers/AdvertDataHelpers.h>
#include <stddef.h>
#include <stdint.h>

// What the gdpr.* switches do to one packet, before it is queued for MQTT.
//
// A kind of personal data that lives in the payload (message text, an advert's
// position or name) is dropped whole, never edited: editing a payload breaks the
// advert signature and splits the packet hash from every other observer's. Only
// data outside the hash is stripped in place: the path and the radio signal. The
// observer's own name (`origin`) is replaced where the bridge builds it (hashedOrigin).
namespace MQTTGdpr {

// Which key a channel packet (GRP_TXT, GRP_DATA) verifies under. The node has no
// channel table, so it can only recognise the keys it is given: Public,
// #wardriving and MeshMapper's pings built in, plus gdpr.channels. Anything else counts as private.
enum class ChannelClass : uint8_t { None, Public, Wardriving, MeshMapper, Hashtag, Private };

struct PacketFacts {
  uint8_t payloadType = 0;
  ChannelClass channel = ChannelClass::None; // payload types 5 and 6 only
  uint8_t advertType = 0;                    // ADV_TYPE_* of an advert's app data
  bool advertHasPosition = false;
  bool ownAdvert = false;    // the advert is signed by this observer's key
  uint8_t multipartType = 0; // MULTIPART only: the type of its parts
};

static const uint8_t kStripPath = 1u << 0;   // path_len 0, path gone from raw and JSON
static const uint8_t kStripSignal = 1u << 1; // SNR, RSSI and score omitted

struct Decision {
  bool keep;
  uint8_t strip;
};

inline bool channelWithheld(ChannelClass channel, uint16_t flags) {
  switch (channel) {
  case ChannelClass::Public:
    return (flags & kPublic) != 0;
  case ChannelClass::Wardriving:
    return (flags & kWardriving) != 0;
  case ChannelClass::MeshMapper:
    // Wardriving on a key of its own, not a channel anyone joined: either switch withholds it.
    return (flags & (kWardriving | kPrivateChannels)) != 0;
  case ChannelClass::Hashtag:
    return (flags & kHashChannels) != 0;
  default:
    return (flags & kPrivateChannels) != 0; // matched by no known key
  }
}

inline bool payloadWithheld(const PacketFacts &facts, uint16_t flags) {
  switch (facts.payloadType) {
  case PAYLOAD_TYPE_GRP_TXT:
  case PAYLOAD_TYPE_GRP_DATA:
    return channelWithheld(facts.channel, flags);
  case PAYLOAD_TYPE_ADVERT:
    // The observer's own advert always goes out: an observer that hides its
    // own position should not advertise one.
    if (facts.ownAdvert) return false;
    if (facts.advertType == ADV_TYPE_CHAT && (flags & kCompanionAdverts) != 0) return true;
    return facts.advertHasPosition && (flags & kPositions) != 0 &&
           (facts.advertType == ADV_TYPE_CHAT || facts.advertType == ADV_TYPE_SENSOR);
  case PAYLOAD_TYPE_TXT_MSG:
  case PAYLOAD_TYPE_ANON_REQ:
  case PAYLOAD_TYPE_ACK:
  case PAYLOAD_TYPE_PATH: // the return leg, often with the ACK inside (Mesh::createPathReturn)
    return (flags & kDirect) != 0;
  case PAYLOAD_TYPE_REQ:
  case PAYLOAD_TYPE_RESPONSE:
    // Telemetry travels encrypted inside these and cannot be told apart.
    return (flags & kTelemetry) != 0;
  case PAYLOAD_TYPE_TRACE:
    // A trace's path is one SNR per hop and its payload is the route, and
    // path_len is part of its hash: it cannot be stripped, only dropped.
    return (flags & (kTrace | kPath | kSignal)) != 0;
  case PAYLOAD_TYPE_CONTROL:
    return (flags & kDiscovery) != 0;
  case PAYLOAD_TYPE_MULTIPART:
    // Mesh::createMultiAck: an acknowledgement in parts is still one.
    if (facts.multipartType == PAYLOAD_TYPE_ACK && (flags & kDirect) != 0) return true;
    return (flags & kUnknown) != 0;
  default:
    // RAW_CUSTOM and the reserved 12-14: no documented layout.
    return (flags & kUnknown) != 0;
  }
}

inline Decision decide(const PacketFacts &facts, uint16_t flags) {
  Decision d = { true, 0 };
  if (payloadWithheld(facts, flags)) {
    d.keep = false;
    return d;
  }
  if (flags & kPath) d.strip |= kStripPath;
  if (flags & kSignal) d.strip |= kStripSignal;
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

// sha256("#name")[0:16] and its channel hash, as the companion app derives a
// hashtag channel.
ChannelKey hashtagKey(const char *name);

// The built-in keys: Public, #wardriving and MeshMapper's pings (GRP_DATA, app 1.5.0 and later).
extern const ChannelKey kPublicKey;
extern const ChannelKey kWardrivingKey;
extern const ChannelKey kMeshMapperKey;

// True when a GRP_TXT/GRP_DATA payload ([channel hash][MAC][ciphertext])
// carries this key's hash and its MAC verifies, as Mesh::onRecvPacket checks it.
bool channelMatches(const ChannelKey &key, const uint8_t *payload, int payloadLen);

// `listed` is gdpr.channels; an empty entry is unused.
ChannelClass classifyChannel(const uint8_t *payload, int payloadLen,
                             const char listed[kMaxChannels][kChannelNameSize]);

// Facts of `packet` for `flags`. `ownPubKey` (32 bytes) may be null.
PacketFacts factsFor(const mesh::Packet &packet, uint16_t flags, const uint8_t *ownPubKey,
                     const char listed[kMaxChannels][kChannelNameSize]);

// kStripPath, applied to a queued copy: path_len 0 in the packet, and `raw`
// (at least MAX_TRANS_UNIT bytes) rewritten as the stripped packet's wire bytes,
// `rawLen` to match. Re-serializing, rather than cutting the path out of the
// radio's bytes, keeps raw, len and the JSON path consistent with the copy even
// when the captured bytes are not what the packet's path_len announces. The
// packet hash does not cover the path (except a TRACE's, which decide() drops
// instead), so it is unchanged.
void stripPath(mesh::Packet &packet, uint8_t *raw, uint8_t &rawLen);

// gdpr.extra.hash_names: `origin` becomes the first 6 bytes of the node key as 12
// uppercase hex characters, the same digits that start `origin_id`.
static const size_t kHashedOriginLen = 12;
void hashedOrigin(const uint8_t *pubKey, char *out, size_t outSize);

} // namespace MQTTGdpr

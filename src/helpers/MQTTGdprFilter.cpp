#include "MQTTGdprFilter.h"

#include <string.h>

#include <MeshCore.h>
#include <Packet.h>
#include <Utils.h>
#include <helpers/AdvertDataHelpers.h>

namespace MQTTGdpr {

static_assert(kTypeGrpTxt == PAYLOAD_TYPE_GRP_TXT && kTypeGrpData == PAYLOAD_TYPE_GRP_DATA &&
              kTypeAdvert == PAYLOAD_TYPE_ADVERT && kTypeTrace == PAYLOAD_TYPE_TRACE &&
              kTypeControl == PAYLOAD_TYPE_CONTROL && kTypeAnonReq == PAYLOAD_TYPE_ANON_REQ,
              "MQTTGdpr payload types must match src/Packet.h");
static_assert(kAdvertChat == ADV_TYPE_CHAT && kAdvertSensor == ADV_TYPE_SENSOR,
              "MQTTGdpr advert kinds must match AdvertDataHelpers.h");

// Provenance, as for BANNED_ALERT_CHANNELS in AlertReporter.cpp:
//   echo 'izOH6cXN6mrJ5e26oRXNcg==' | base64 -d | xxd -p -c 16      (Public)
//   printf '#wardriving' | openssl dgst -sha256 | cut -c1-32
// and the hash byte is the first byte of sha256 over those 16 bytes.
static const ChannelKey kPublicKey = {
  0x11, {0x8b, 0x33, 0x87, 0xe9, 0xc5, 0xcd, 0xea, 0x6a, 0xc9, 0xe5, 0xed, 0xba, 0xa1, 0x15, 0xcd, 0x72}};
static const ChannelKey kWardrivingKey = {
  0x81, {0xe3, 0xc2, 0x64, 0x91, 0xe9, 0xcd, 0x32, 0x1e, 0x3a, 0x6b, 0xe5, 0x0d, 0x57, 0xd5, 0x4a, 0xcf}};

const ChannelKey& publicKey() { return kPublicKey; }
const ChannelKey& wardrivingKey() { return kWardrivingKey; }

ChannelKey hashtagKey(const char* name) {
  ChannelKey out;
  memset(&out, 0, sizeof(out));
  if (name == nullptr) return out;
  uint8_t digest[32];
  mesh::Utils::sha256(digest, sizeof(digest), reinterpret_cast<const uint8_t*>(name),
                      static_cast<int>(strlen(name)));
  memcpy(out.key, digest, sizeof(out.key));
  mesh::Utils::sha256(&out.hash, 1, out.key, sizeof(out.key));
  return out;
}

bool refreshChannelKeys(const char names[kMaxChannels][kChannelNameSize], ChannelKeys* keys) {
  if (names == nullptr || keys == nullptr) return false;
  if (memcmp(keys->from, names, sizeof(keys->from)) == 0) return false;
  memcpy(keys->from, names, sizeof(keys->from));
  keys->count = 0;
  for (size_t i = 0; i < kMaxChannels; ++i) {
    if (names[i][0] == '\0') continue;
    keys->keys[keys->count++] = hashtagKey(names[i]);
  }
  return true;
}

bool channelMatches(const ChannelKey& key, const uint8_t* payload, int payload_len) {
  // [channel hash][MAC][ciphertext]; Mesh::onRecvPacket needs at least this much.
  if (payload == nullptr || payload_len <= 1 + CIPHER_MAC_SIZE || payload[0] != key.hash) {
    return false;
  }
  // Same secret layout as a GroupChannel: the 16-byte key, zero padded.
  uint8_t secret[PUB_KEY_SIZE];
  memset(secret, 0, sizeof(secret));
  memcpy(secret, key.key, sizeof(key.key));
  uint8_t data[MAX_PACKET_PAYLOAD];
  return mesh::Utils::MACThenDecrypt(secret, data, payload + 1, payload_len - 1) > 0;
}

ChannelClass classifyChannel(const uint8_t* payload, int payload_len, const ChannelKeys* listed) {
  if (channelMatches(kPublicKey, payload, payload_len)) return ChannelClass::Public;
  // Before the listed names, so #wardriving follows its own switch even if listed.
  if (channelMatches(kWardrivingKey, payload, payload_len)) return ChannelClass::Wardriving;
  if (listed != nullptr) {
    for (uint8_t i = 0; i < listed->count && i < kMaxChannels; ++i) {
      if (channelMatches(listed->keys[i], payload, payload_len)) return ChannelClass::Hashtag;
    }
  }
  return ChannelClass::Private;
}

PacketFacts factsFor(const mesh::Packet& packet, uint16_t flags, const uint8_t* own_pub_key,
                     const ChannelKeys* listed) {
  PacketFacts facts;
  facts.payload_type = packet.getPayloadType();
  if (facts.payload_type == kTypeGrpTxt || facts.payload_type == kTypeGrpData) {
    if ((flags & kChannelFlags) != 0) {
      facts.channel = classifyChannel(packet.payload, packet.payload_len, listed);
    }
  } else if (facts.payload_type == kTypeAdvert) {
    // pub_key(32) + timestamp(4) + signature(64), then the app data's flags byte.
    const int flags_at = PUB_KEY_SIZE + 4 + SIGNATURE_SIZE;
    if (packet.payload_len > flags_at) {
      const uint8_t adv_flags = packet.payload[flags_at];
      facts.advert_type = adv_flags & 0x0F;
      facts.advert_has_position = (adv_flags & ADV_LATLON_MASK) != 0;
    }
    facts.own_advert = own_pub_key != nullptr && packet.payload_len >= PUB_KEY_SIZE &&
                       memcmp(packet.payload, own_pub_key, PUB_KEY_SIZE) == 0;
  }
  return facts;
}

bool stripPath(mesh::Packet* packet, uint8_t* raw, uint8_t* raw_len) {
  if (packet == nullptr) return false;
  packet->path_len = 0;
  if (raw == nullptr || raw_len == nullptr) return true;

  const uint8_t route = raw[0] & PH_ROUTE_MASK;
  const bool transport = route == ROUTE_TYPE_TRANSPORT_FLOOD || route == ROUTE_TYPE_TRANSPORT_DIRECT;
  const size_t at = transport ? 5 : 1;  // the path_len byte
  if (*raw_len <= at) {
    *raw_len = 0;
    return false;
  }
  const uint8_t encoded = raw[at];
  const size_t path_bytes = static_cast<size_t>(encoded & 63) * ((encoded >> 6) + 1);
  if (at + 1 + path_bytes > *raw_len) {
    *raw_len = 0;
    return false;
  }
  memmove(&raw[at + 1], &raw[at + 1 + path_bytes], *raw_len - (at + 1 + path_bytes));
  raw[at] = 0;
  *raw_len = static_cast<uint8_t>(*raw_len - path_bytes);
  return true;
}

void hashedOrigin(const uint8_t* pub_key, char* out, size_t out_size) {
  if (out == nullptr || out_size == 0) return;
  out[0] = '\0';
  if (pub_key == nullptr || out_size <= kHashedOriginLen) return;
  mesh::Utils::toHex(out, pub_key, kHashedOriginLen / 2);
}

}  // namespace MQTTGdpr

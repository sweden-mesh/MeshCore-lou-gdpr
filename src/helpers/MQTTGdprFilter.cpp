#include "MQTTGdprFilter.h"

#include <MeshCore.h>
#include <Packet.h>
#include <Utils.h>
#include <helpers/AdvertDataHelpers.h>
#include <helpers/AdvertSignature.h>
#include <string.h>

namespace MQTTGdpr {

static_assert(kTypeGrpTxt == PAYLOAD_TYPE_GRP_TXT && kTypeGrpData == PAYLOAD_TYPE_GRP_DATA &&
                  kTypeAdvert == PAYLOAD_TYPE_ADVERT && kTypeTrace == PAYLOAD_TYPE_TRACE &&
                  kTypeControl == PAYLOAD_TYPE_CONTROL && kTypeAnonReq == PAYLOAD_TYPE_ANON_REQ &&
                  kTypeMultipart == PAYLOAD_TYPE_MULTIPART && kTypeAck == PAYLOAD_TYPE_ACK,
              "MQTTGdpr payload types must match src/Packet.h");
static_assert(kAdvertChat == ADV_TYPE_CHAT && kAdvertSensor == ADV_TYPE_SENSOR,
              "MQTTGdpr advert kinds must match AdvertDataHelpers.h");

// Provenance, as for BANNED_ALERT_CHANNELS in AlertReporter.cpp:
//   echo 'izOH6cXN6mrJ5e26oRXNcg==' | base64 -d | xxd -p -c 16      (Public)
//   printf '#wardriving' | openssl dgst -sha256 | cut -c1-32
// and the hash byte is the first byte of sha256 over those 16 bytes.
static const ChannelKey kPublicKey = { 0x11,
                                       { 0x8b, 0x33, 0x87, 0xe9, 0xc5, 0xcd, 0xea, 0x6a, 0xc9, 0xe5, 0xed,
                                         0xba, 0xa1, 0x15, 0xcd, 0x72 } };
static const ChannelKey kWardrivingKey = { 0x81,
                                           { 0xe3, 0xc2, 0x64, 0x91, 0xe9, 0xcd, 0x32, 0x1e, 0x3a, 0x6b, 0xe5,
                                             0x0d, 0x57, 0xd5, 0x4a, 0xcf } };

const ChannelKey &publicKey() {
  return kPublicKey;
}
const ChannelKey &wardrivingKey() {
  return kWardrivingKey;
}

ChannelKey hashtagKey(const char *name) {
  ChannelKey out;
  memset(&out, 0, sizeof(out));
  if (name == nullptr) return out;
  uint8_t digest[32];
  mesh::Utils::sha256(digest, sizeof(digest), reinterpret_cast<const uint8_t *>(name),
                      static_cast<int>(strlen(name)));
  memcpy(out.key, digest, sizeof(out.key));
  mesh::Utils::sha256(&out.hash, 1, out.key, sizeof(out.key));
  return out;
}

bool refreshChannelKeys(const char names[kMaxChannels][kChannelNameSize], ChannelKeys *keys) {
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

bool channelMatches(const ChannelKey &key, const uint8_t *payload, int payloadLen) {
  // [channel hash][MAC][ciphertext]; Mesh::onRecvPacket needs at least this much.
  if (payload == nullptr || payloadLen <= 1 + CIPHER_MAC_SIZE || payload[0] != key.hash) {
    return false;
  }
  // Same secret layout as a GroupChannel: the 16-byte key, zero padded.
  uint8_t secret[PUB_KEY_SIZE];
  memset(secret, 0, sizeof(secret));
  memcpy(secret, key.key, sizeof(key.key));
  uint8_t data[MAX_PACKET_PAYLOAD];
  return mesh::Utils::MACThenDecrypt(secret, data, payload + 1, payloadLen - 1) > 0;
}

ChannelClass classifyChannel(const uint8_t *payload, int payloadLen, const ChannelKeys *listed) {
  if (channelMatches(kPublicKey, payload, payloadLen)) return ChannelClass::Public;
  // Before the listed names, so #wardriving follows its own switch even if listed.
  if (channelMatches(kWardrivingKey, payload, payloadLen)) return ChannelClass::Wardriving;
  if (listed != nullptr) {
    for (uint8_t i = 0; i < listed->count && i < kMaxChannels; ++i) {
      if (channelMatches(listed->keys[i], payload, payloadLen)) return ChannelClass::Hashtag;
    }
  }
  return ChannelClass::Private;
}

// Mesh::onRecvPacket's check, for an advert that claims this observer's key.
static bool advertSigned(const mesh::Packet &packet) {
  uint8_t message[AdvertSignature::kMaxMessageLen];
  const uint8_t *sig = nullptr;
  const int len = AdvertSignature::buildMessage(packet.payload, packet.payload_len, message, &sig);
  return len >= 0 && mesh::Identity(packet.payload).verify(sig, message, len);
}

PacketFacts factsFor(const mesh::Packet &packet, uint16_t flags, const uint8_t *ownPubKey,
                     const ChannelKeys *listed) {
  PacketFacts facts;
  facts.payloadType = packet.getPayloadType();
  if (facts.payloadType == kTypeGrpTxt || facts.payloadType == kTypeGrpData) {
    if ((flags & kChannelFlags) != 0) {
      facts.channel = classifyChannel(packet.payload, packet.payload_len, listed);
    }
  } else if (facts.payloadType == kTypeAdvert) {
    // pub_key(32) + timestamp(4) + signature(64), then the app data's flags byte.
    const int flagsAt = PUB_KEY_SIZE + 4 + SIGNATURE_SIZE;
    if (packet.payload_len > flagsAt) {
      const uint8_t advFlags = packet.payload[flagsAt];
      facts.advertType = advFlags & 0x0F;
      facts.advertHasPosition = (advFlags & ADV_LATLON_MASK) != 0;
    }
    // The key is public: only a signed advert is this observer's own, or anyone
    // could put the key in front of another node's position and have it forwarded.
    facts.ownAdvert = ownPubKey != nullptr && packet.payload_len >= PUB_KEY_SIZE &&
                      memcmp(packet.payload, ownPubKey, PUB_KEY_SIZE) == 0 && advertSigned(packet);
  } else if (facts.payloadType == kTypeMultipart && packet.payload_len > 0) {
    facts.multipartType = packet.payload[0] & 0x0F;
  }
  return facts;
}

void stripPath(mesh::Packet *packet, uint8_t *raw, uint8_t *rawLen) {
  if (packet == nullptr) return;
  packet->path_len = 0;
  if (raw != nullptr && rawLen != nullptr) *rawLen = packet->writeTo(raw);
}

void hashedOrigin(const uint8_t *pubKey, char *out, size_t outSize) {
  if (out == nullptr || outSize == 0) return;
  out[0] = '\0';
  if (pubKey == nullptr || outSize <= kHashedOriginLen) return;
  mesh::Utils::toHex(out, pubKey, kHashedOriginLen / 2);
}

} // namespace MQTTGdpr

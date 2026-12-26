#include "MQTTGdprFilter.h"

#include <MeshCore.h>
#include <Utils.h>
#include <helpers/AdvertSignature.h>
#include <string.h>

namespace MQTTGdpr {

// Provenance, as for BANNED_ALERT_CHANNELS in AlertReporter.cpp:
//   echo 'izOH6cXN6mrJ5e26oRXNcg==' | base64 -d | xxd -p -c 16      (Public)
//   printf '#wardriving' | openssl dgst -sha256 | cut -c1-32
//   printf 'MeshMapper/GRP_DATA/v1' | openssl dgst -sha256 | cut -c1-32   (its app's mapping_datagram.dart)
// and the hash byte is the first byte of sha256 over those 16 bytes.
const ChannelKey kPublicKey = { 0x11,
                                { 0x8b, 0x33, 0x87, 0xe9, 0xc5, 0xcd, 0xea, 0x6a, 0xc9, 0xe5, 0xed, 0xba,
                                  0xa1, 0x15, 0xcd, 0x72 } };
const ChannelKey kWardrivingKey = { 0x81,
                                    { 0xe3, 0xc2, 0x64, 0x91, 0xe9, 0xcd, 0x32, 0x1e, 0x3a, 0x6b, 0xe5, 0x0d,
                                      0x57, 0xd5, 0x4a, 0xcf } };
const ChannelKey kMeshMapperKey = { 0x1a,
                                    { 0x30, 0x1b, 0xb0, 0xcf, 0x9a, 0x14, 0x50, 0xc2, 0xe8, 0x1c, 0x43, 0xcc,
                                      0x66, 0xa7, 0x5f, 0x93 } };

ChannelKey hashtagKey(const char *name) {
  ChannelKey out;
  memset(&out, 0, sizeof(out));
  uint8_t digest[32];
  mesh::Utils::sha256(digest, sizeof(digest), reinterpret_cast<const uint8_t *>(name),
                      static_cast<int>(strlen(name)));
  memcpy(out.key, digest, sizeof(out.key));
  mesh::Utils::sha256(&out.hash, 1, out.key, sizeof(out.key));
  return out;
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

ChannelClass classifyChannel(const uint8_t *payload, int payloadLen,
                             const char listed[kMaxChannels][kChannelNameSize]) {
  if (channelMatches(kPublicKey, payload, payloadLen)) return ChannelClass::Public;
  // Before the listed names, so #wardriving follows its own switch even if listed.
  if (channelMatches(kWardrivingKey, payload, payloadLen)) return ChannelClass::Wardriving;
  if (channelMatches(kMeshMapperKey, payload, payloadLen)) return ChannelClass::MeshMapper;
  for (size_t i = 0; i < kMaxChannels; ++i) {
    if (listed[i][0] != '\0' && channelMatches(hashtagKey(listed[i]), payload, payloadLen)) {
      return ChannelClass::Hashtag;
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
                     const char listed[kMaxChannels][kChannelNameSize]) {
  PacketFacts facts;
  facts.payloadType = packet.getPayloadType();
  if (facts.payloadType == PAYLOAD_TYPE_GRP_TXT || facts.payloadType == PAYLOAD_TYPE_GRP_DATA) {
    if ((flags & kChannelFlags) != 0) {
      facts.channel = classifyChannel(packet.payload, packet.payload_len, listed);
    }
  } else if (facts.payloadType == PAYLOAD_TYPE_ADVERT) {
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
  } else if (facts.payloadType == PAYLOAD_TYPE_MULTIPART && packet.payload_len > 0) {
    facts.multipartType = packet.payload[0] & 0x0F;
  }
  return facts;
}

void stripPath(mesh::Packet &packet, uint8_t *raw, uint8_t &rawLen) {
  packet.path_len = 0;
  rawLen = packet.writeTo(raw);
}

void hashedOrigin(const uint8_t *pubKey, char *out, size_t outSize) {
  if (out == nullptr || outSize == 0) return;
  out[0] = '\0';
  if (pubKey == nullptr || outSize <= kHashedOriginLen) return;
  mesh::Utils::toHex(out, pubKey, kHashedOriginLen / 2);
}

} // namespace MQTTGdpr

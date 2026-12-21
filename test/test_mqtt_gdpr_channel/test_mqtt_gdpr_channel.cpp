#include "helpers/MQTTGdprFilter.h"

#include <Packet.h>
#include <Utils.h>
#include <ed_25519.h>
#include <gtest/gtest.h>
#include <helpers/AdvertSignature.h>
#include <vector>

using MQTTGdpr::ChannelClass;

namespace {

std::vector<uint8_t> fromHex(const char *hex) {
  std::vector<uint8_t> out;
  for (const char *p = hex; p[0] && p[1]; p += 2) {
    char byte[3] = { p[0], p[1], 0 };
    out.push_back(static_cast<uint8_t>(strtoul(byte, nullptr, 16)));
  }
  return out;
}

// [channel hash][MAC][16 bytes of ciphertext 00..0f]. The MACs were computed
// independently: HMAC-SHA256(key || 16 zero bytes, ciphertext)[0:2], in Python.
const char *kCiphertext = "000102030405060708090a0b0c0d0e0f";
std::vector<uint8_t> channelPayload(const char *hashAndMac) {
  std::vector<uint8_t> out = fromHex(hashAndMac);
  std::vector<uint8_t> ct = fromHex(kCiphertext);
  out.insert(out.end(), ct.begin(), ct.end());
  return out;
}
const char *kPublicMsg = "11470c";     // Public, MAC 470c
const char *kWardrivingMsg = "811964"; // #wardriving, MAC 1964
const char *kGdprTestMsg = "e87b72";   // #gdprtest, MAC 7b72

MQTTGdpr::ChannelKeys listOf(std::vector<const char *> names) {
  char table[MQTTGdpr::kMaxChannels][MQTTGdpr::kChannelNameSize] = {};
  for (size_t i = 0; i < names.size(); ++i)
    strcpy(table[i], names[i]);
  MQTTGdpr::ChannelKeys keys = {};
  MQTTGdpr::refreshChannelKeys(table, &keys);
  return keys;
}

mesh::Packet packetOf(uint8_t payloadType, const std::vector<uint8_t> &payload) {
  mesh::Packet p;
  p.header = static_cast<uint8_t>((payloadType << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD);
  p.path_len = 0;
  p.payload_len = static_cast<uint16_t>(payload.size());
  memcpy(p.payload, payload.data(), payload.size());
  return p;
}

std::vector<uint8_t> advertPayload(uint8_t keyByte, uint8_t appFlags) {
  std::vector<uint8_t> out(PUB_KEY_SIZE, keyByte);
  out.resize(PUB_KEY_SIZE + 4 + SIGNATURE_SIZE, 0);
  out.push_back(appFlags);
  if (appFlags & 0x10) out.resize(out.size() + 8, 0);
  return out;
}

// `payload` signed in place by a fixed test key, whose public key goes in `pubOut`.
void signAdvert(std::vector<uint8_t> *payload, uint8_t pubOut[PUB_KEY_SIZE]) {
  uint8_t seed[32];
  memset(seed, 0x5A, sizeof(seed));
  uint8_t prv[64];
  ed25519_create_keypair(pubOut, prv, seed);
  memcpy(payload->data(), pubOut, PUB_KEY_SIZE);
  uint8_t message[AdvertSignature::kMaxMessageLen];
  const uint8_t *sig = nullptr;
  const int len = AdvertSignature::buildMessage(payload->data(), (int)payload->size(), message, &sig);
  ed25519_sign(payload->data() + PUB_KEY_SIZE + 4, message, len, pubOut, prv);
}

} // namespace

TEST(MQTTGdprChannel, HashtagKeysAreSha256OfTheName) {
  const MQTTGdpr::ChannelKey test_jkg = MQTTGdpr::hashtagKey("#test-jkg");
  EXPECT_EQ(fromHex("6738858a342255208e78f50eb27e6f84"),
            std::vector<uint8_t>(test_jkg.key, test_jkg.key + 16));
  EXPECT_EQ(0x98, test_jkg.hash);

  // The built-in #wardriving key is exactly the derived one.
  const MQTTGdpr::ChannelKey wardriving = MQTTGdpr::hashtagKey("#wardriving");
  EXPECT_EQ(0, memcmp(&wardriving, &MQTTGdpr::wardrivingKey(), sizeof(wardriving)));

  // Public's hash byte is sha256 of its key, like any channel.
  uint8_t hash = 0;
  mesh::Utils::sha256(&hash, 1, MQTTGdpr::publicKey().key, 16);
  EXPECT_EQ(hash, MQTTGdpr::publicKey().hash);
  EXPECT_EQ(fromHex("8b3387e9c5cdea6ac9e5edbaa115cd72"),
            std::vector<uint8_t>(MQTTGdpr::publicKey().key, MQTTGdpr::publicKey().key + 16));
}

TEST(MQTTGdprChannel, MatchesOnHashAndMac) {
  const std::vector<uint8_t> pub = channelPayload(kPublicMsg);
  EXPECT_TRUE(MQTTGdpr::channelMatches(MQTTGdpr::publicKey(), pub.data(), (int)pub.size()));
  EXPECT_FALSE(MQTTGdpr::channelMatches(MQTTGdpr::wardrivingKey(), pub.data(), (int)pub.size()));

  // Right hash byte, wrong MAC: a different channel sharing the 1-byte hash.
  std::vector<uint8_t> badMac = channelPayload("11470d");
  EXPECT_FALSE(MQTTGdpr::channelMatches(MQTTGdpr::publicKey(), badMac.data(), (int)badMac.size()));
  // Right MAC, wrong hash byte.
  std::vector<uint8_t> badHash = channelPayload("12470c");
  EXPECT_FALSE(MQTTGdpr::channelMatches(MQTTGdpr::publicKey(), badHash.data(), (int)badHash.size()));
  // Ciphertext that is not whole blocks, and payloads too short to hold a MAC.
  std::vector<uint8_t> ragged = pub;
  ragged.pop_back();
  EXPECT_FALSE(MQTTGdpr::channelMatches(MQTTGdpr::publicKey(), ragged.data(), (int)ragged.size()));
  EXPECT_FALSE(MQTTGdpr::channelMatches(MQTTGdpr::publicKey(), pub.data(), 3));
  EXPECT_FALSE(MQTTGdpr::channelMatches(MQTTGdpr::publicKey(), nullptr, 0));
}

TEST(MQTTGdprChannel, ClassifiesPublicWardrivingListedAndPrivate) {
  const MQTTGdpr::ChannelKeys none = listOf({});
  const MQTTGdpr::ChannelKeys listed = listOf({ "#other", "#gdprtest" });
  const std::vector<uint8_t> pub = channelPayload(kPublicMsg);
  const std::vector<uint8_t> wd = channelPayload(kWardrivingMsg);
  const std::vector<uint8_t> tag = channelPayload(kGdprTestMsg);

  EXPECT_EQ(ChannelClass::Public, MQTTGdpr::classifyChannel(pub.data(), (int)pub.size(), &none));
  EXPECT_EQ(ChannelClass::Wardriving, MQTTGdpr::classifyChannel(wd.data(), (int)wd.size(), &none));
  EXPECT_EQ(ChannelClass::Hashtag, MQTTGdpr::classifyChannel(tag.data(), (int)tag.size(), &listed));
  // An unlisted hashtag channel cannot be told from a private one.
  EXPECT_EQ(ChannelClass::Private, MQTTGdpr::classifyChannel(tag.data(), (int)tag.size(), &none));
  EXPECT_EQ(ChannelClass::Private, MQTTGdpr::classifyChannel(tag.data(), (int)tag.size(), nullptr));

  // Listing #wardriving does not move it out from under its own switch.
  const MQTTGdpr::ChannelKeys withWd = listOf({ "#wardriving" });
  EXPECT_EQ(ChannelClass::Wardriving, MQTTGdpr::classifyChannel(wd.data(), (int)wd.size(), &withWd));
}

TEST(MQTTGdprChannel, KeysAreDerivedOnlyWhenTheListChanges) {
  char names[MQTTGdpr::kMaxChannels][MQTTGdpr::kChannelNameSize] = {};
  MQTTGdpr::ChannelKeys keys = {};
  EXPECT_FALSE(MQTTGdpr::refreshChannelKeys(names, &keys));
  EXPECT_EQ(0, keys.count);

  strcpy(names[0], "#test-jkg");
  strcpy(names[3], "#gdprtest"); // gaps are skipped
  EXPECT_TRUE(MQTTGdpr::refreshChannelKeys(names, &keys));
  ASSERT_EQ(2, keys.count);
  EXPECT_EQ(0x98, keys.keys[0].hash);
  EXPECT_EQ(0xe8, keys.keys[1].hash);
  EXPECT_FALSE(MQTTGdpr::refreshChannelKeys(names, &keys));

  memset(names[0], 0, sizeof(names[0]));
  EXPECT_TRUE(MQTTGdpr::refreshChannelKeys(names, &keys));
  ASSERT_EQ(1, keys.count);
  EXPECT_EQ(0xe8, keys.keys[0].hash);
}

TEST(MQTTGdprChannel, FactsOfChannelPackets) {
  const MQTTGdpr::ChannelKeys listed = listOf({ "#gdprtest" });
  const mesh::Packet pub = packetOf(PAYLOAD_TYPE_GRP_TXT, channelPayload(kPublicMsg));
  const mesh::Packet tag = packetOf(PAYLOAD_TYPE_GRP_DATA, channelPayload(kGdprTestMsg));

  MQTTGdpr::PacketFacts f = MQTTGdpr::factsFor(pub, MQTTGdpr::kPublic, nullptr, &listed);
  EXPECT_EQ(PAYLOAD_TYPE_GRP_TXT, f.payloadType);
  EXPECT_EQ(ChannelClass::Public, f.channel);
  f = MQTTGdpr::factsFor(tag, MQTTGdpr::kHashChannels, nullptr, &listed);
  EXPECT_EQ(ChannelClass::Hashtag, f.channel);
  // No channel switch set: no MAC is checked.
  f = MQTTGdpr::factsFor(tag, MQTTGdpr::kDirect | MQTTGdpr::kPath, nullptr, &listed);
  EXPECT_EQ(ChannelClass::None, f.channel);

  // End to end: Public withheld, the listed hashtag channel still forwarded.
  const uint16_t flags = MQTTGdpr::kPublic;
  EXPECT_FALSE(MQTTGdpr::decide(MQTTGdpr::factsFor(pub, flags, nullptr, &listed), flags).keep);
  EXPECT_TRUE(MQTTGdpr::decide(MQTTGdpr::factsFor(tag, flags, nullptr, &listed), flags).keep);
}

TEST(MQTTGdprChannel, FactsOfAdverts) {
  uint8_t ownKey[PUB_KEY_SIZE];
  memset(ownKey, 0xAB, sizeof(ownKey));

  const mesh::Packet chatPos = packetOf(PAYLOAD_TYPE_ADVERT, advertPayload(0x01, 0x80 | 0x10 | 1));
  MQTTGdpr::PacketFacts f = MQTTGdpr::factsFor(chatPos, MQTTGdpr::kPositions, ownKey, nullptr);
  EXPECT_EQ(1, f.advertType);
  EXPECT_TRUE(f.advertHasPosition);
  EXPECT_FALSE(f.ownAdvert);
  EXPECT_FALSE(MQTTGdpr::decide(f, MQTTGdpr::kPositions).keep);

  const mesh::Packet repeater = packetOf(PAYLOAD_TYPE_ADVERT, advertPayload(0x02, 0x80 | 2));
  f = MQTTGdpr::factsFor(repeater, MQTTGdpr::kPositions, ownKey, nullptr);
  EXPECT_EQ(2, f.advertType);
  EXPECT_FALSE(f.advertHasPosition);

  // The observer's own advert, as sent (tx) or heard back (rx), is kept.
  std::vector<uint8_t> ownPayload = advertPayload(0x00, 0x80 | 0x10 | 1);
  uint8_t signerKey[PUB_KEY_SIZE];
  signAdvert(&ownPayload, signerKey);
  const mesh::Packet own = packetOf(PAYLOAD_TYPE_ADVERT, ownPayload);
  f = MQTTGdpr::factsFor(own, MQTTGdpr::kAllMask, signerKey, nullptr);
  EXPECT_TRUE(f.ownAdvert);
  EXPECT_TRUE(MQTTGdpr::decide(f, MQTTGdpr::kAllMask).keep);
  EXPECT_FALSE(MQTTGdpr::factsFor(own, MQTTGdpr::kAllMask, nullptr, nullptr).ownAdvert);

  // The key is public: an advert that only carries it, unsigned, is withheld.
  const mesh::Packet forged = packetOf(PAYLOAD_TYPE_ADVERT, advertPayload(0xAB, 0x80 | 0x10 | 1));
  f = MQTTGdpr::factsFor(forged, MQTTGdpr::kPositions, ownKey, nullptr);
  EXPECT_FALSE(f.ownAdvert);
  EXPECT_FALSE(MQTTGdpr::decide(f, MQTTGdpr::kPositions).keep);
  mesh::Packet tampered = own;
  tampered.payload[tampered.payload_len - 1] ^= 0x01; // the position, after signing
  EXPECT_FALSE(MQTTGdpr::factsFor(tampered, MQTTGdpr::kPositions, signerKey, nullptr).ownAdvert);

  // An advert cut off before its app data has no kind or position to go on.
  std::vector<uint8_t> shortPayload(PUB_KEY_SIZE + 4 + SIGNATURE_SIZE, 0x01);
  mesh::Packet cut = packetOf(PAYLOAD_TYPE_ADVERT, shortPayload);
  cut.payload[shortPayload.size()] = 0x80 | 0x10 | 1; // stale byte past the end
  f = MQTTGdpr::factsFor(cut, MQTTGdpr::kPositions, ownKey, nullptr);
  EXPECT_EQ(0, f.advertType);
  EXPECT_FALSE(f.advertHasPosition);
}

TEST(MQTTGdprChannel, FactsOfMultipart) {
  // Mesh::createMultiAck: (parts remaining << 4) | ACK, then the 4-byte ack.
  const mesh::Packet multiAck = packetOf(PAYLOAD_TYPE_MULTIPART, { 0x23, 1, 2, 3, 4 });
  const MQTTGdpr::PacketFacts f = MQTTGdpr::factsFor(multiAck, MQTTGdpr::kDirect, nullptr, nullptr);
  EXPECT_EQ(PAYLOAD_TYPE_ACK, f.multipartType);
  EXPECT_FALSE(MQTTGdpr::decide(f, MQTTGdpr::kDirect).keep);
  EXPECT_EQ(0, MQTTGdpr::factsFor(packetOf(PAYLOAD_TYPE_MULTIPART, {}), MQTTGdpr::kDirect, nullptr, nullptr)
                   .multipartType);
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

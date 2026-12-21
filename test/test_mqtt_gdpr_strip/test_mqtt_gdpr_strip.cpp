#include <gtest/gtest.h>

#include <ArduinoJson.h>
#include <math.h>
#include <string>
#include <vector>

#include <Packet.h>
#include <Utils.h>
#include "helpers/MQTTGdprFilter.h"
#include "helpers/MQTTPayloadBuilder.h"

namespace {

std::string hex(const uint8_t* data, size_t len) {
  std::string out(len * 2, '\0');
  mesh::Utils::toHex(&out[0], data, len);
  return out;
}

// A packet as the radio delivers it: header, optional transport codes, path, payload.
mesh::Packet makePacket(uint8_t payload_type, uint8_t route, uint8_t path_len,
                        std::vector<uint8_t> payload) {
  mesh::Packet p;
  p.header = static_cast<uint8_t>((payload_type << PH_TYPE_SHIFT) | route);
  p.transport_codes[0] = 0x1234;
  p.transport_codes[1] = 0x5678;
  p.path_len = path_len;
  for (int i = 0; i < MAX_PATH_SIZE; ++i) p.path[i] = static_cast<uint8_t>(0xA0 + i);
  p.payload_len = static_cast<uint16_t>(payload.size());
  memcpy(p.payload, payload.data(), payload.size());
  return p;
}

struct Wire {
  uint8_t raw[MAX_TRANS_UNIT + 1];
  uint8_t len;
};

Wire wireOf(const mesh::Packet& p) {
  Wire w;
  w.len = p.writeTo(w.raw);
  return w;
}

std::string hashOf(const mesh::Packet& p) {
  uint8_t h[MAX_HASH_SIZE];
  p.calculatePacketHash(h);
  return hex(h, sizeof(h));
}

// The arguments MQTTMessageBuilder::buildPacketJSONFromRaw derives from the
// queued copy, for an rx packet.
JsonDocument packetJson(const mesh::Packet& p, const Wire& w, float snr, float rssi, float score) {
  const bool has_path = p.isRouteDirect() && p.getPathHashCount() > 0;
  const std::string raw = hex(w.raw, w.len);
  const std::string hash = hashOf(p);
  char buffer[2048];
  JsonDocument scratch;
  const int n = MQTTPayloadBuilder::buildPacketMessage(
      scratch, "origin", "ID", "ts", "rx", "12:00:00", "01/01/2027", w.len, p.getPayloadType(),
      p.isRouteDirect() ? "D" : "F", p.payload_len, raw.c_str(), snr, static_cast<int>(rssi), score,
      hash.c_str(), has_path ? p.path : nullptr, has_path ? p.getPathHashCount() : 0,
      has_path ? p.getPathHashSize() : 0, MAX_PATH_SIZE, buffer, sizeof(buffer));
  JsonDocument doc;
  EXPECT_GT(n, 0);
  deserializeJson(doc, buffer);
  return doc;
}

std::vector<uint8_t> somePayload() {
  std::vector<uint8_t> v;
  for (int i = 0; i < 40; ++i) v.push_back(static_cast<uint8_t>(i * 7));
  return v;
}

}  // namespace

TEST(MQTTGdprStrip, FloodPathLeavesRawAndLenButNotTheHash) {
  mesh::Packet p = makePacket(PAYLOAD_TYPE_GRP_TXT, ROUTE_TYPE_FLOOD, 3, somePayload());
  Wire w = wireOf(p);
  const std::string hash_before = hashOf(p);
  ASSERT_EQ(2 + 3 + 40, w.len);

  MQTTGdpr::stripPath(&p, w.raw, &w.len);
  EXPECT_EQ(0, p.path_len);
  EXPECT_EQ(2 + 40, w.len);
  const Wire expected = wireOf(p);
  EXPECT_EQ(hex(expected.raw, expected.len), hex(w.raw, w.len));
  EXPECT_EQ(hash_before, hashOf(p));

  JsonDocument doc = packetJson(p, w, -7.5f, -101.0f, 0.5f);
  EXPECT_EQ("42", doc["len"].as<std::string>());
  EXPECT_EQ(hex(w.raw, w.len), doc["raw"].as<std::string>());
  EXPECT_EQ(hash_before, doc["hash"].as<std::string>());
  EXPECT_FALSE(doc["path"].is<JsonArray>());
}

TEST(MQTTGdprStrip, DirectPathWithTransportCodesAndTwoByteHashes) {
  // path_len 0x42: two hops of two bytes each.
  mesh::Packet p = makePacket(PAYLOAD_TYPE_TXT_MSG, ROUTE_TYPE_TRANSPORT_DIRECT, 0x42, somePayload());
  Wire w = wireOf(p);
  ASSERT_EQ(1 + 4 + 1 + 4 + 40, w.len);
  JsonDocument before = packetJson(p, w, -7.5f, -101.0f, 0.5f);
  ASSERT_TRUE(before["path"].is<JsonArray>());
  EXPECT_EQ(2u, before["path"].as<JsonArray>().size());
  const std::string hash_before = hashOf(p);

  MQTTGdpr::stripPath(&p, w.raw, &w.len);
  EXPECT_EQ(1 + 4 + 1 + 40, w.len);
  EXPECT_EQ(0, w.raw[5]);
  const Wire expected = wireOf(p);
  EXPECT_EQ(hex(expected.raw, expected.len), hex(w.raw, w.len));

  JsonDocument doc = packetJson(p, w, -7.5f, -101.0f, 0.5f);
  EXPECT_FALSE(doc["path"].is<JsonArray>());
  EXPECT_EQ(hash_before, doc["hash"].as<std::string>());
  EXPECT_EQ("46", doc["len"].as<std::string>());
  EXPECT_EQ("D", doc["route"].as<std::string>());
}

TEST(MQTTGdprStrip, NoPathIsANoOp) {
  mesh::Packet p = makePacket(PAYLOAD_TYPE_ADVERT, ROUTE_TYPE_FLOOD, 0, somePayload());
  Wire w = wireOf(p);
  const std::string before = hex(w.raw, w.len);
  MQTTGdpr::stripPath(&p, w.raw, &w.len);
  EXPECT_EQ(before, hex(w.raw, w.len));
  MQTTGdpr::stripPath(nullptr, w.raw, &w.len);
  EXPECT_EQ(before, hex(w.raw, w.len));
}

TEST(MQTTGdprStrip, WithoutRawThePacketIsStillStripped) {
  mesh::Packet p = makePacket(PAYLOAD_TYPE_GRP_TXT, ROUTE_TYPE_FLOOD, 3, somePayload());
  MQTTGdpr::stripPath(&p, nullptr, nullptr);
  EXPECT_EQ(0, p.path_len);
}

TEST(MQTTGdprStrip, RawThatDoesNotMatchItsPacketIsRewrittenFromTheStrippedCopy) {
  mesh::Packet p = makePacket(PAYLOAD_TYPE_GRP_TXT, ROUTE_TYPE_FLOOD, 3, somePayload());
  Wire w = wireOf(p);
  w.raw[1] = 63;  // claims 63 hops, far more than the bytes present
  w.len = 20;
  MQTTGdpr::stripPath(&p, w.raw, &w.len);
  EXPECT_EQ(0, p.path_len);
  const Wire expected = wireOf(p);
  EXPECT_EQ(hex(expected.raw, expected.len), hex(w.raw, w.len));

  // Raw cut off at its header: never published empty.
  Wire tiny = wireOf(p);
  tiny.len = 1;
  MQTTGdpr::stripPath(&p, tiny.raw, &tiny.len);
  EXPECT_EQ(2 + 40, tiny.len);
}

TEST(MQTTGdprStrip, SignalStripOmitsSnrRssiAndScore) {
  mesh::Packet p = makePacket(PAYLOAD_TYPE_GRP_TXT, ROUTE_TYPE_FLOOD, 1, somePayload());
  const Wire w = wireOf(p);
  JsonDocument kept = packetJson(p, w, -7.5f, -101.0f, 0.5f);
  EXPECT_TRUE(kept["SNR"].is<const char*>());
  EXPECT_TRUE(kept["RSSI"].is<const char*>());
  EXPECT_TRUE(kept["score"].is<const char*>());

  // What MQTTBridge::applyGdprStrip leaves in the queued copy, and the score
  // publishPacket() then computes from a NaN SNR.
  JsonDocument stripped = packetJson(p, w, NAN, static_cast<float>(MQTT_RSSI_UNKNOWN), NAN);
  EXPECT_FALSE(stripped.containsKey("SNR"));
  EXPECT_FALSE(stripped.containsKey("RSSI"));
  EXPECT_FALSE(stripped.containsKey("score"));
  EXPECT_EQ(kept["raw"].as<std::string>(), stripped["raw"].as<std::string>());
  EXPECT_EQ(kept["hash"].as<std::string>(), stripped["hash"].as<std::string>());
}

TEST(MQTTGdprStrip, HashedOriginIsTheKeyPrefix) {
  uint8_t key[PUB_KEY_SIZE];
  for (int i = 0; i < PUB_KEY_SIZE; ++i) key[i] = static_cast<uint8_t>(0xF4 - i);
  char origin[32];
  MQTTGdpr::hashedOrigin(key, origin, sizeof(origin));
  EXPECT_STREQ("F4F3F2F1F0EF", origin);
  // The same digits that start origin_id.
  char origin_id[65];
  mesh::Utils::toHex(origin_id, key, PUB_KEY_SIZE);
  EXPECT_EQ(0, strncmp(origin, origin_id, MQTTGdpr::kHashedOriginLen));

  char small[12];
  MQTTGdpr::hashedOrigin(key, small, sizeof(small));
  EXPECT_STREQ("", small);
  MQTTGdpr::hashedOrigin(nullptr, origin, sizeof(origin));
  EXPECT_STREQ("", origin);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

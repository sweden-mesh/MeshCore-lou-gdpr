#include "helpers/MQTTGdprFilter.h"

#include <gtest/gtest.h>
#include <string>
#include <vector>

using MQTTGdpr::ChannelClass;
using MQTTGdpr::PacketFacts;

namespace {

PacketFacts type(uint8_t payloadType) {
  PacketFacts f;
  f.payloadType = payloadType;
  return f;
}

PacketFacts channel(ChannelClass c, uint8_t payloadType = MQTTGdpr::kTypeGrpTxt) {
  PacketFacts f = type(payloadType);
  f.channel = c;
  return f;
}

PacketFacts advert(uint8_t advType, bool position, bool own = false) {
  PacketFacts f = type(MQTTGdpr::kTypeAdvert);
  f.advertType = advType;
  f.advertHasPosition = position;
  f.ownAdvert = own;
  return f;
}

PacketFacts multipart(uint8_t partType) {
  PacketFacts f = type(MQTTGdpr::kTypeMultipart);
  f.multipartType = partType;
  return f;
}

bool kept(const PacketFacts &f, uint16_t flags) {
  return MQTTGdpr::decide(f, flags).keep;
}

const uint8_t kRepeater = 2;
const uint8_t kRoom = 3;

// One of every kind the switches tell apart.
struct Case {
  const char *label;
  PacketFacts facts;
};

std::vector<Case> everyKind() {
  return {
    { "req", type(0) },
    { "response", type(1) },
    { "txt_msg", type(2) },
    { "ack", type(3) },
    { "chat advert", advert(MQTTGdpr::kAdvertChat, false) },
    { "chat advert + position", advert(MQTTGdpr::kAdvertChat, true) },
    { "sensor advert + position", advert(MQTTGdpr::kAdvertSensor, true) },
    { "repeater advert + position", advert(kRepeater, true) },
    { "room advert + position", advert(kRoom, true) },
    { "own chat advert + position", advert(MQTTGdpr::kAdvertChat, true, true) },
    { "public grp_txt", channel(ChannelClass::Public) },
    { "public grp_data", channel(ChannelClass::Public, MQTTGdpr::kTypeGrpData) },
    { "wardriving grp_txt", channel(ChannelClass::Wardriving) },
    { "hashtag grp_txt", channel(ChannelClass::Hashtag) },
    { "private grp_txt", channel(ChannelClass::Private) },
    { "private grp_data", channel(ChannelClass::Private, MQTTGdpr::kTypeGrpData) },
    { "anon_req", type(7) },
    { "path", type(8) },
    { "trace", type(9) },
    { "multipart", type(10) },
    { "multipart ack", multipart(MQTTGdpr::kTypeAck) },
    { "control", type(11) },
    { "reserved 12", type(12) },
    { "reserved 13", type(13) },
    { "reserved 14", type(14) },
    { "raw_custom", type(15) },
  };
}

// Exactly the labels in `dropped` go, everything else is kept.
void expectDrops(uint16_t flags, std::vector<std::string> dropped) {
  for (const Case &c : everyKind()) {
    bool shouldDrop = false;
    for (const std::string &d : dropped)
      shouldDrop = shouldDrop || d == c.label;
    EXPECT_EQ(!shouldDrop, kept(c.facts, flags)) << c.label << " flags=0x" << std::hex << flags;
  }
}

} // namespace

TEST(MQTTGdprFilter, DefaultKeepsEverythingAndStripsNothing) {
  for (const Case &c : everyKind()) {
    const MQTTGdpr::Decision d = MQTTGdpr::decide(c.facts, 0);
    EXPECT_TRUE(d.keep) << c.label;
    EXPECT_EQ(0, d.strip) << c.label;
  }
}

TEST(MQTTGdprFilter, EachStandardSwitchDropsOnlyItsKinds) {
  expectDrops(MQTTGdpr::kPublic, { "public grp_txt", "public grp_data" });
  expectDrops(MQTTGdpr::kHashChannels, { "hashtag grp_txt" });
  expectDrops(MQTTGdpr::kPrivateChannels, { "private grp_txt", "private grp_data" });
  expectDrops(MQTTGdpr::kPositions, { "chat advert + position", "sensor advert + position" });
  expectDrops(MQTTGdpr::kDirect, { "txt_msg", "anon_req", "ack", "path", "multipart ack" });
  expectDrops(MQTTGdpr::kUnknown,
              { "multipart", "multipart ack", "raw_custom", "reserved 12", "reserved 13", "reserved 14" });
  expectDrops(MQTTGdpr::kBrokerEmail, {});
}

TEST(MQTTGdprFilter, EachExtraSwitchDropsOnlyItsKinds) {
  expectDrops(MQTTGdpr::kWardriving, { "wardriving grp_txt" });
  expectDrops(MQTTGdpr::kCompanionAdverts, { "chat advert", "chat advert + position" });
  expectDrops(MQTTGdpr::kTelemetry, { "req", "response" });
  expectDrops(MQTTGdpr::kTrace, { "trace" });
  expectDrops(MQTTGdpr::kDiscovery, { "control" });
  // A trace cannot lose its path or SNRs without changing its hash, so the
  // strip switches drop it instead.
  expectDrops(MQTTGdpr::kPath, { "trace" });
  expectDrops(MQTTGdpr::kSignal, { "trace" });
  expectDrops(MQTTGdpr::kHashNames, {});
}

TEST(MQTTGdprFilter, StripFlagsFollowTheirSwitches) {
  const PacketFacts f = channel(ChannelClass::Public);
  EXPECT_EQ(MQTTGdpr::kStripPath, MQTTGdpr::decide(f, MQTTGdpr::kPath).strip);
  EXPECT_EQ(MQTTGdpr::kStripSignal, MQTTGdpr::decide(f, MQTTGdpr::kSignal).strip);
  EXPECT_EQ(MQTTGdpr::kStripOrigin, MQTTGdpr::decide(f, MQTTGdpr::kHashNames).strip);
  EXPECT_EQ(0, MQTTGdpr::decide(f, MQTTGdpr::kStandardMask).strip);
  EXPECT_EQ(MQTTGdpr::kStripPath | MQTTGdpr::kStripSignal | MQTTGdpr::kStripOrigin,
            MQTTGdpr::decide(type(MQTTGdpr::kTypePath), MQTTGdpr::kExtraMask).strip);
}

TEST(MQTTGdprFilter, MainSwitchThenOneKindBackOn) {
  const uint16_t enabled = MQTTGdpr::kStandardMask;
  expectDrops(enabled,
              { "public grp_txt", "public grp_data", "hashtag grp_txt", "private grp_txt", "private grp_data",
                "chat advert + position", "sensor advert + position", "txt_msg", "anon_req", "ack", "path",
                "multipart", "multipart ack", "raw_custom", "reserved 12", "reserved 13", "reserved 14" });

  // Back on on its own; the rest of the group stays off.
  const MQTTGdpr::Switch *pub = MQTTGdpr::findSwitch("forward_public", 14);
  ASSERT_NE(nullptr, pub);
  const uint16_t publicBack = MQTTGdpr::setSwitch(enabled, *pub, true);
  EXPECT_TRUE(kept(channel(ChannelClass::Public), publicBack));
  EXPECT_FALSE(kept(channel(ChannelClass::Private), publicBack));
  EXPECT_FALSE(kept(type(MQTTGdpr::kTypeTxtMsg), publicBack));
  // Extra kinds were never touched by the main switch.
  EXPECT_TRUE(kept(channel(ChannelClass::Wardriving), publicBack));
  EXPECT_TRUE(kept(type(MQTTGdpr::kTypeTrace), publicBack));
}

TEST(MQTTGdprFilter, ExtraGroupIsIndependentOfTheMainSwitch) {
  const uint16_t extra = MQTTGdpr::kExtraMask;
  expectDrops(extra, { "wardriving grp_txt", "chat advert", "chat advert + position", "req", "response",
                       "trace", "control" });
  // Both groups: the union.
  expectDrops(MQTTGdpr::kAllMask, { "public grp_txt",
                                    "public grp_data",
                                    "hashtag grp_txt",
                                    "private grp_txt",
                                    "private grp_data",
                                    "wardriving grp_txt",
                                    "chat advert",
                                    "chat advert + position",
                                    "sensor advert + position",
                                    "txt_msg",
                                    "anon_req",
                                    "ack",
                                    "path",
                                    "req",
                                    "response",
                                    "trace",
                                    "control",
                                    "multipart",
                                    "multipart ack",
                                    "raw_custom",
                                    "reserved 12",
                                    "reserved 13",
                                    "reserved 14" });
}

TEST(MQTTGdprFilter, OwnAdvertIsAlwaysKept) {
  const PacketFacts ownChat = advert(MQTTGdpr::kAdvertChat, true, true);
  EXPECT_TRUE(kept(ownChat, MQTTGdpr::kAllMask));
  EXPECT_TRUE(kept(advert(kRepeater, true, true), MQTTGdpr::kAllMask));
  EXPECT_FALSE(kept(advert(MQTTGdpr::kAdvertChat, true, false), MQTTGdpr::kPositions));
}

TEST(MQTTGdprFilter, WardrivingFollowsOnlyItsOwnSwitch) {
  const PacketFacts wardriving = channel(ChannelClass::Wardriving);
  EXPECT_TRUE(kept(wardriving, MQTTGdpr::kStandardMask));
  EXPECT_FALSE(kept(wardriving, MQTTGdpr::kWardriving));
}

TEST(MQTTGdprFilter, AChannelPacketNoKeyWasTriedForCountsAsPrivate) {
  // factsFor() skips the MAC checks when no channel switch is set; if one is,
  // a packet left unclassified must not slip through as "not a channel".
  EXPECT_FALSE(kept(channel(ChannelClass::None), MQTTGdpr::kPrivateChannels));
  EXPECT_TRUE(kept(channel(ChannelClass::None), MQTTGdpr::kPublic));
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

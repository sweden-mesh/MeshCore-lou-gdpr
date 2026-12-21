#include "helpers/MQTTGdprSettings.h"

#include <gtest/gtest.h>
#include <string>

namespace {

const MQTTGdpr::Switch &sw(const char *name) {
  const MQTTGdpr::Switch *found = MQTTGdpr::findSwitch(name, strlen(name));
  EXPECT_NE(nullptr, found) << name;
  static const MQTTGdpr::Switch kNone = { "", 0, false };
  return found ? *found : kNone;
}

bool on(const char *name, uint16_t flags) {
  return MQTTGdpr::switchIsOn(sw(name), flags);
}

const char *kStandard[] = {
  "forward_public",    "forward_hash_channels", "forward_private_channels",
  "forward_positions", "forward_direct",        "forward_unknown",
  "broker_email",
};
const char *kExtra[] = {
  "extra.forward_wardriving",
  "extra.hash_names",
  "extra.forward_path",
  "extra.forward_signal",
  "extra.forward_companion_adverts",
  "extra.forward_telemetry",
  "extra.forward_trace",
  "extra.forward_discovery",
};

} // namespace

TEST(MQTTGdprSettings, EverySwitchHasItsOwnBitInItsGroup) {
  size_t count = 0;
  const MQTTGdpr::Switch *all = MQTTGdpr::switches(&count);
  ASSERT_EQ(15u, count);
  uint16_t seen = 0;
  for (size_t i = 0; i < count; ++i) {
    EXPECT_EQ(0, seen & all[i].flag) << all[i].name;
    EXPECT_EQ(1, __builtin_popcount(all[i].flag)) << all[i].name;
    seen |= all[i].flag;
  }
  EXPECT_EQ(MQTTGdpr::kAllMask, seen);
  for (const char *name : kStandard) {
    EXPECT_NE(0, sw(name).flag & MQTTGdpr::kStandardMask) << name;
  }
  for (const char *name : kExtra) {
    EXPECT_NE(0, sw(name).flag & MQTTGdpr::kExtraMask) << name;
  }
}

TEST(MQTTGdprSettings, DefaultForwardsEverything) {
  const uint16_t flags = 0;
  EXPECT_EQ(MQTTGdpr::GroupState::Off, MQTTGdpr::groupState(flags, MQTTGdpr::kStandardMask));
  EXPECT_EQ(MQTTGdpr::GroupState::Off, MQTTGdpr::groupState(flags, MQTTGdpr::kExtraMask));
  for (const char *name : kStandard)
    EXPECT_TRUE(on(name, flags)) << name;
  for (const char *name : kExtra) {
    // hash_names is the one switch whose privacy setting is "on".
    EXPECT_EQ(strcmp(name, "extra.hash_names") != 0, on(name, flags)) << name;
  }
}

TEST(MQTTGdprSettings, EnableSetsEveryStandardSwitchOnceAndLeavesExtraAlone) {
  uint16_t flags = MQTTGdpr::setGroup(0, MQTTGdpr::kStandardMask, true);
  EXPECT_EQ(MQTTGdpr::GroupState::On, MQTTGdpr::groupState(flags, MQTTGdpr::kStandardMask));
  EXPECT_EQ(MQTTGdpr::GroupState::Off, MQTTGdpr::groupState(flags, MQTTGdpr::kExtraMask));
  for (const char *name : kStandard)
    EXPECT_FALSE(on(name, flags)) << name;
  EXPECT_FALSE(on("extra.hash_names", flags));
  EXPECT_TRUE(on("extra.forward_path", flags));

  // A default, not an override: one switch turned back on makes it partial.
  flags = MQTTGdpr::setSwitch(flags, sw("forward_public"), true);
  EXPECT_TRUE(on("forward_public", flags));
  EXPECT_FALSE(on("forward_direct", flags));
  EXPECT_EQ(MQTTGdpr::GroupState::Partial, MQTTGdpr::groupState(flags, MQTTGdpr::kStandardMask));
  EXPECT_STREQ("partial", MQTTGdpr::groupStateName(MQTTGdpr::groupState(flags, MQTTGdpr::kStandardMask)));

  // Enabling again resets the group, disabling turns every standard switch on.
  flags = MQTTGdpr::setGroup(flags, MQTTGdpr::kStandardMask, true);
  EXPECT_FALSE(on("forward_public", flags));
  flags = MQTTGdpr::setGroup(flags, MQTTGdpr::kStandardMask, false);
  EXPECT_EQ(0, flags);
  EXPECT_STREQ("off", MQTTGdpr::groupStateName(MQTTGdpr::groupState(flags, MQTTGdpr::kStandardMask)));
}

TEST(MQTTGdprSettings, ExtraIsIndependentOfTheMainSwitch) {
  uint16_t flags = MQTTGdpr::setGroup(0, MQTTGdpr::kExtraMask, true);
  EXPECT_EQ(MQTTGdpr::GroupState::On, MQTTGdpr::groupState(flags, MQTTGdpr::kExtraMask));
  EXPECT_STREQ("on", MQTTGdpr::groupStateName(MQTTGdpr::groupState(flags, MQTTGdpr::kExtraMask)));
  EXPECT_TRUE(on("extra.hash_names", flags));
  EXPECT_FALSE(on("extra.forward_signal", flags));
  for (const char *name : kStandard)
    EXPECT_TRUE(on(name, flags)) << name;

  // gdpr enable/disable never changes the extra group.
  flags = MQTTGdpr::setGroup(flags, MQTTGdpr::kStandardMask, true);
  flags = MQTTGdpr::setGroup(flags, MQTTGdpr::kStandardMask, false);
  EXPECT_EQ(MQTTGdpr::kExtraMask, flags);

  flags = MQTTGdpr::setSwitch(flags, sw("extra.hash_names"), false);
  EXPECT_EQ(MQTTGdpr::GroupState::Partial, MQTTGdpr::groupState(flags, MQTTGdpr::kExtraMask));
  flags = MQTTGdpr::setGroup(flags, MQTTGdpr::kExtraMask, false);
  EXPECT_EQ(0, flags);
}

TEST(MQTTGdprSettings, SwitchNamesMatchExactly) {
  EXPECT_EQ(nullptr, MQTTGdpr::findSwitch("forward_pub", 11));
  EXPECT_EQ(nullptr, MQTTGdpr::findSwitch("extra", 5));
  EXPECT_EQ(nullptr, MQTTGdpr::findSwitch("channels", 8));
  EXPECT_EQ(nullptr, MQTTGdpr::findSwitch("forward_publicX", 15));
  // A CLI line passes the name with its value still attached.
  EXPECT_NE(nullptr, MQTTGdpr::findSwitch("forward_public off", 14));
  EXPECT_EQ(nullptr, MQTTGdpr::findSwitch(nullptr, 0));
}

TEST(MQTTGdprSettings, ParsesValues) {
  bool value = false;
  EXPECT_TRUE(MQTTGdpr::parseChoice("enable", "enable", "disable", &value));
  EXPECT_TRUE(value);
  EXPECT_TRUE(MQTTGdpr::parseChoice(" disable\r\n", "enable", "disable", &value));
  EXPECT_FALSE(value);
  EXPECT_FALSE(MQTTGdpr::parseChoice("on", "enable", "disable", &value));
  EXPECT_FALSE(MQTTGdpr::parseChoice("enabled", "enable", "disable", &value));
  EXPECT_FALSE(MQTTGdpr::parseChoice("", "enable", "disable", &value));

  EXPECT_TRUE(MQTTGdpr::parseChoice("on", "on", "off", &value));
  EXPECT_TRUE(value);
  EXPECT_TRUE(MQTTGdpr::parseChoice("off\n", "on", "off", &value));
  EXPECT_FALSE(value);
  EXPECT_FALSE(MQTTGdpr::parseChoice("ON", "on", "off", &value));
  EXPECT_FALSE(MQTTGdpr::parseChoice("enable", "on", "off", &value));
  EXPECT_FALSE(MQTTGdpr::parseChoice("of", "on", "off", &value));
}

// The login token takes this as its email claim; null leaves the claim out
// (JWTHelper::createAuthToken). The owner claim is not passed here.
TEST(MQTTGdprSettings, BrokerEmailOffWithholdsOnlyTheEmail) {
  EXPECT_STREQ("a@b.se", MQTTGdpr::brokerEmail(0, "a@b.se"));
  EXPECT_EQ(nullptr, MQTTGdpr::brokerEmail(MQTTGdpr::kBrokerEmail, "a@b.se"));
  EXPECT_STREQ("a@b.se", MQTTGdpr::brokerEmail(MQTTGdpr::kAllMask & ~MQTTGdpr::kBrokerEmail, "a@b.se"));
  EXPECT_EQ(nullptr, MQTTGdpr::brokerEmail(0, ""));
  EXPECT_EQ(nullptr, MQTTGdpr::brokerEmail(0, nullptr));
}

TEST(MQTTGdprSettings, ChannelListStoresHashtagNames) {
  char names[MQTTGdpr::kMaxChannels][MQTTGdpr::kChannelNameSize];
  size_t count = 0;
  ASSERT_TRUE(MQTTGdpr::parseChannelList(" #alpha, bravo ,#charlie-3", names, &count));
  EXPECT_EQ(3u, count);
  EXPECT_STREQ("#alpha", names[0]);
  EXPECT_STREQ("#bravo", names[1]);
  EXPECT_STREQ("#charlie-3", names[2]);
  EXPECT_STREQ("", names[3]);

  char text[160];
  ASSERT_TRUE(MQTTGdpr::formatChannelList(names, text, sizeof(text)));
  EXPECT_STREQ("#alpha,#bravo,#charlie-3", text);
  EXPECT_FALSE(MQTTGdpr::formatChannelList(names, text, 10));
  EXPECT_STREQ("", text);

  ASSERT_TRUE(MQTTGdpr::parseChannelList("", names, &count));
  EXPECT_EQ(0u, count);
  ASSERT_TRUE(MQTTGdpr::formatChannelList(names, text, sizeof(text)));
  EXPECT_STREQ("", text);
  ASSERT_TRUE(MQTTGdpr::parseChannelList("#a", names, &count));
  ASSERT_TRUE(MQTTGdpr::parseChannelList("none", names, &count));
  EXPECT_EQ(0u, count);
  EXPECT_STREQ("", names[0]);
}

TEST(MQTTGdprSettings, ChannelListHoldsEightNamesOfTwentyThreeCharacters) {
  char names[MQTTGdpr::kMaxChannels][MQTTGdpr::kChannelNameSize];
  size_t count = 0;
  ASSERT_TRUE(MQTTGdpr::parseChannelList("a,b,c,d,e,f,g,h", names, &count));
  EXPECT_EQ(8u, count);
  EXPECT_STREQ("#h", names[7]);
  EXPECT_FALSE(MQTTGdpr::parseChannelList("a,b,c,d,e,f,g,h,i", names, &count));
  // A repeated name is stored once and does not count twice.
  ASSERT_TRUE(MQTTGdpr::parseChannelList("a,b,c,d,e,f,g,h,#a", names, &count));
  EXPECT_EQ(8u, count);

  const std::string longest = "#" + std::string(22, 'x'); // 23 characters
  ASSERT_TRUE(MQTTGdpr::parseChannelList(longest.c_str(), names, &count));
  EXPECT_EQ(longest, names[0]);
  ASSERT_TRUE(MQTTGdpr::parseChannelList(std::string(22, 'x').c_str(), names, &count));
  EXPECT_EQ(longest, names[0]);
  EXPECT_FALSE(MQTTGdpr::parseChannelList(("#" + std::string(23, 'x')).c_str(), names, &count));
  EXPECT_FALSE(MQTTGdpr::parseChannelList(std::string(23, 'x').c_str(), names, &count));
}

TEST(MQTTGdprSettings, InvalidChannelListLeavesTheOldOneUntouched) {
  char names[MQTTGdpr::kMaxChannels][MQTTGdpr::kChannelNameSize];
  size_t count = 0;
  ASSERT_TRUE(MQTTGdpr::parseChannelList("#keep", names, &count));
  for (const char *bad : { "a,,b", "a,", ",a", "#", "##a", "two words", "a,b c", "#tab\tx" }) {
    EXPECT_FALSE(MQTTGdpr::parseChannelList(bad, names, &count)) << bad;
    EXPECT_STREQ("#keep", names[0]) << bad;
  }
  EXPECT_FALSE(MQTTGdpr::parseChannelList(nullptr, names, &count));
}

TEST(MQTTGdprSettings, ValidatesStoredNames) {
  EXPECT_TRUE(MQTTGdpr::channelNameValid("#wardriving"));
  EXPECT_FALSE(MQTTGdpr::channelNameValid("wardriving"));
  EXPECT_FALSE(MQTTGdpr::channelNameValid("#"));
  EXPECT_FALSE(MQTTGdpr::channelNameValid("#a,b"));
  EXPECT_FALSE(MQTTGdpr::channelNameValid("#a b"));
  EXPECT_FALSE(MQTTGdpr::channelNameValid(nullptr));
  EXPECT_TRUE(MQTTGdpr::channelNameValid(("#" + std::string(22, 'x')).c_str()));
  EXPECT_FALSE(MQTTGdpr::channelNameValid(("#" + std::string(23, 'x')).c_str()));
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

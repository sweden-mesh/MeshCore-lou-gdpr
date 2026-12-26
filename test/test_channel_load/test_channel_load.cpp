// The filter's `reserve=` compares with how busy the channel is. An image may have the filter without
// the retransmit rules (retx.*), which read the same number: if it were measured for retx only, such
// an image would accept a reserve rule that never matches. The hooks need a radio and are not compiled
// here, so this test reads which switches stand around them.
#include <gtest/gtest.h>
#include <fstream>
#include <string>
#include <vector>

// The #if conditions in force at the first line that holds `text`, outermost first.
static std::vector<std::string> guards(const char* file, const std::string& text) {
  std::ifstream in(std::string("examples/simple_repeater/") + file);
  std::vector<std::string> open;
  std::string line;
  while (std::getline(in, line)) {
    size_t at = line.find_first_not_of(" \t");
    std::string s = at == std::string::npos ? "" : line.substr(at);
    if (s.compare(0, 3, "#if") == 0) open.push_back(s);
    else if (s.compare(0, 5, "#else") == 0 && !open.empty()) open.back() = "not " + open.back();
    else if (s.compare(0, 6, "#endif") == 0 && !open.empty()) open.pop_back();
    else if (s.find(text) != std::string::npos) return open;
  }
  return {"not found: " + text};
}

static bool needsRetx(const std::vector<std::string>& g) {
  for (const auto& s : g) if (s.find("RETX") != std::string::npos || s.find("not found") == 0) return true;
  return false;
}

TEST(ChannelLoad, IsMeasuredWithoutTheRetransmitRules) {
  EXPECT_FALSE(needsRetx(guards("UpkeepHooks.cpp", "upkeepLoadAdd(")));
  EXPECT_FALSE(needsRetx(guards("Fork.h", "UpkeepLoad _load")));
  EXPECT_FALSE(needsRetx(guards("FilterHooks.cpp", "f.load_permille =")));
}

TEST(ChannelLoad, TheCopiesHeardStillBelongToTheRetransmitRules) {
  EXPECT_TRUE(needsRetx(guards("UpkeepHooks.cpp", "_upkeep.retx_dups == 0")));
  EXPECT_TRUE(needsRetx(guards("Fork.h", "UpkeepPending _pending")));
}

TEST(ChannelLoad, TheFilterAloneSwitchesItOn) {
  std::ifstream in("examples/simple_repeater/Fork.h");
  std::string line, before;
  while (std::getline(in, line) && line.find("#define FORK_LOAD") == std::string::npos) before = line;
  EXPECT_EQ("#if defined(FORK_RETX) || defined(FORK_FILTER)", before);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}

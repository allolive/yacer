// alsa-lib names the engine's card's devices "<card name>, <PCM name>": with
// snd-dummy's hard-coded names that was "Dummy, Dummy PCM". The linux patch
// of this group gives snd-dummy name and pcm_name options, and the package
// sets them, so it reads "YSE, HDMI". (Kodi shows the engine's device, the
// plugin, which reports no card, by its hint's description: the package's
// own one-line hint, AlsaConf.TheEnginesDeviceIsListedOnceOnOneLine.) And
// Kodi starts once the core is ready: before that the plugin hands a player
// the AML card's own PCM, which Kodi names after that card.

#include <fstream>
#include <regex>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

namespace
{
std::string Read(const std::string& path)
{
  std::ifstream f(path);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

std::string Uncommented(const std::string& s)
{
  return std::regex_replace(s, std::regex("#[^\n]*"), "");
}

const char* kPatch = "/linux/01-alsa-dummy-name-and-pcm_name-module-parameters.patch";
} // namespace

TEST(DeviceName, TheCardAndItsPcmAreNamedForTheEngine)
{
  const std::string conf = Uncommented(Read(std::string(YSE_PKG_DIR) + "/modprobe.d/yse.conf"));
  ASSERT_FALSE(conf.empty());
  std::smatch m;
  ASSERT_TRUE(std::regex_search(conf, m, std::regex("options snd-dummy ([^\n]*)"))) << conf;
  const std::string opts = " " + m[1].str() + " ";
  EXPECT_NE(opts.find(" id=YSE "), std::string::npos) << opts;
  EXPECT_NE(opts.find(" name=YSE "), std::string::npos) << opts;
  EXPECT_NE(opts.find(" pcm_name=HDMI "), std::string::npos) << opts;
}

TEST(DeviceName, TheKernelTakesTheOptionsTheCardIsNamedWith)
{
  const std::string patch = Read(std::string(YSE_GROUP_DIR) + kPatch);
  ASSERT_FALSE(patch.empty()) << YSE_GROUP_DIR << kPatch;
  EXPECT_NE(patch.find("+module_param_array(name, charp, NULL, 0444);"), std::string::npos);
  EXPECT_NE(patch.find("+module_param_array(pcm_name, charp, NULL, 0444);"), std::string::npos);
  // the card's name and its PCMs' names come from them
  EXPECT_NE(patch.find("+\tstrscpy(card->shortname, name[dev]"), std::string::npos);
  EXPECT_NE(patch.find("pcm_name[dev] && *pcm_name[dev] ? pcm_name[dev]"), std::string::npos);
  // the driver name stays: cards/Dummy.conf (the engine's device) is keyed by it
  EXPECT_FALSE(std::regex_search(patch, std::regex("\n[-+][^\n]*card->driver")));
  EXPECT_NE(Read(std::string(YSE_PKG_DIR) + "/config/Dummy.conf").find("Dummy.pcm.hdmi.0"), std::string::npos);
}

TEST(DeviceName, KodiStartsOnceTheCoreIsReady)
{
  const std::string unit = Uncommented(Read(std::string(YSE_PKG_DIR) + "/system.d/yse-core.service"));
  ASSERT_FALSE(unit.empty());
  EXPECT_NE(unit.find("Before=kodi.service"), std::string::npos) << unit;
  EXPECT_NE(unit.find("Type=notify"), std::string::npos) << unit;
  EXPECT_NE(unit.find("NotifyAccess=main"), std::string::npos) << unit;
  // a core that is never ready holds Kodi back only so long
  EXPECT_TRUE(std::regex_search(unit, std::regex("TimeoutStartSec=[0-9]+s"))) << unit;
  // and yse-start execs the core, so the notifying process is the unit's main one
  const std::string start = Read(std::string(YSE_PKG_DIR) + "/scripts/yse-start");
  EXPECT_NE(start.find("core) exec \"$bin/yse-core\""), std::string::npos);
}

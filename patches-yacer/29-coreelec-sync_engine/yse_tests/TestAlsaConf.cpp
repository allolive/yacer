// The yse package's ALSA config. The renderer writes FLOAT into yse_render; a
// plug converting it needs a slave it can map, and the engine's plugin is
// read/write only: without mmap_emul between them every conversion failed at
// hw_params on the box (image 062550) and Virtual Sound was silent. The
// layering is tested against the engine itself in yse's core tests
// (the_renderers_output_through_a_plug_converts_and_plays); this holds the
// package's definition to it.

#include <fstream>
#include <regex>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

namespace
{
std::string Find(const std::string& name)
{
  for (const char* d : {"/system.d/../", "/config/", "/"})
  {
    std::ifstream f(std::string(YSE_CONF_DIR) + d + name);
    if (f.good())
    {
      std::stringstream s;
      s << f.rdbuf();
      return s.str();
    }
  }
  return {};
}

std::string Squeezed(std::string s)
{
  s = std::regex_replace(s, std::regex("#[^\n]*"), "");
  return std::regex_replace(s, std::regex("\\s+"), " ");
}
} // namespace

TEST(AlsaConf, TheRenderersOutputIsAPlugOverMmapEmulOverThePlugin)
{
  std::string conf = Find("50-yse.conf");
  ASSERT_FALSE(conf.empty()) << "50-yse.conf not found under " << YSE_CONF_DIR;
  const std::string s = Squeezed(conf);
  EXPECT_NE(s.find("pcm.yse_render { type plug slave.pcm { type mmap_emul slave.pcm { type yse role \"render\" } } }"),
            std::string::npos)
      << s;
}

// Kodi's list (CAESinkALSA::EnumerateDevice): the engine's plugin reports no
// card (an ioplug's snd_pcm_info has card -1, and alsa-lib gives a plugin no
// way to fill it), so Kodi names it by its hint's description as it stands.
// alsa-lib's own for hdmi:CARD=YSE,DEV=0 is "YSE, HDMI" and hdmi.conf's "HDMI
// Audio Output" on two lines, which Kodi showed and stored whole. The device
// is listed by a hint of its own, one line, and alsa-lib's is hidden (a
// hint.device the card does not have: its namehint skips the entry, as it
// does the card's default). Seen on the box with these definitions (aplay -L):
// "default" / "Default (YSE, HDMI)" and "hdmi:CARD=YSE,DEV=0" / "YSE, HDMI",
// the AML card's entries as before.
TEST(AlsaConf, TheEnginesDeviceIsListedOnceOnOneLine)
{
  const std::string s = Squeezed(Find("50-yse.conf"));
  EXPECT_NE(s.find("namehint.pcm.yse \"hdmi:CARD=YSE,DEV=0|YSE, HDMI\""), std::string::npos) << s;
  const std::string d = Squeezed(Find("Dummy.conf"));
  // a definition, up to the next one
  auto block = [&d](const std::string& name) {
    const auto a = d.find(name + " {");
    return a == std::string::npos ? std::string() : d.substr(a, d.find("Dummy.pcm.", a + 1) - a);
  };
  const std::string hdmi = block("Dummy.pcm.hdmi.0");
  ASSERT_FALSE(hdmi.empty()) << d;
  EXPECT_NE(hdmi.find(" type yse "), std::string::npos) << hdmi;
  EXPECT_NE(hdmi.find(" hint.device 999 "), std::string::npos) << "alsa-lib's two-line hint shows: " << hdmi;
  const std::string def = block("Dummy.pcm.!default");
  ASSERT_FALSE(def.empty()) << d;
  EXPECT_NE(def.find(" hint.device 999 "), std::string::npos) << def;
}

// ALSA's default is the plugin, as the card's device is, and Kodi lists it as
// "Default (YSE, HDMI)" from its hint (the plugin reports no card); no
// argument list, so nothing names another card's default through it, and no
// hint.device, which would hide it. The type is what Kodi's
// AMLSyncEngine::DefaultIsEngine reads (kodi 11).
TEST(AlsaConf, ALSAsDefaultIsThePluginListedAsDefaultYSEHDMI)
{
  const std::string s = Squeezed(Find("50-yse.conf"));
  EXPECT_NE(s.find("pcm.!default { type yse holder \"@yse-holder\" ctl \"hw:CARD=YSE\" page \"/run/yse/page\" "
                   "hint.description \"Default (YSE, HDMI)\" }"),
            std::string::npos)
      << s;
  // the card's device and the default reach the same holder, control and page
  const std::string d = Squeezed(Find("Dummy.conf"));
  for (const char* f : {" holder \"@yse-holder\" ", " ctl \"hw:CARD=YSE\" ", " page \"/run/yse/page\" "})
    EXPECT_NE(d.find(f), std::string::npos) << f;
}

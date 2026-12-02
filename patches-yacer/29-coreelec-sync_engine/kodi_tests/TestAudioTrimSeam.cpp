/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Where Audio PLL trimming and the notice sit in the patched tree: the
// setting in the Yacer menu's Audio group with its old id and strings, the
// note shown off the engine's device, and the window system's calls.

#include <fstream>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

namespace
{
std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_SOURCE_DIR) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

std::string Between(const std::string& s, const std::string& from, const std::string& to, size_t at = 0)
{
  const size_t a = s.find(from, at);
  if (a == std::string::npos)
    return "";
  const size_t b = s.find(to, a + from.size());
  return s.substr(a, b == std::string::npos ? std::string::npos : b - a);
}
} // namespace

TEST(AudioTrimSeam, TheSettingIsInTheYacerMenusAudioGroup)
{
  const std::string xml = Read("system/settings/settings.xml");
  const std::string yacer = Between(xml, "<category id=\"yacer\"", "</category>");
  ASSERT_FALSE(yacer.empty());
  const std::string audio = Between(yacer, "<group id=\"2\" label=\"292\">", "</group>");
  const std::string setting =
      Between(audio, "<setting id=\"coreelec.amlogic.audiopll\" type=\"boolean\" label=\"60020\" help=\"60021\">",
              "</setting>");
  ASSERT_FALSE(setting.empty()) << audio;
  EXPECT_NE(setting.find("<default>true</default>"), std::string::npos) << setting;
  const std::string id = "<setting id=\"coreelec.amlogic.audiopll\"";
  EXPECT_EQ(xml.find(id, xml.find(id) + 1), std::string::npos) << "defined once";
}

TEST(AudioTrimSeam, TheNoteShowsOffTheEnginesDevice)
{
  const std::string xml = Read("system/settings/settings.xml");
  const std::string note =
      Between(xml, "<setting id=\"coreelec.amlogic.audiopllnote\"", "</setting>");
  ASSERT_FALSE(note.empty());
  EXPECT_NE(note.find("parent=\"coreelec.amlogic.audiopll\" label=\"60022\""), std::string::npos);
  EXPECT_NE(note.find("<dependency type=\"visible\" setting=\"audiooutput.audiodevice\" "
                      "operator=\"!contains\">CARD=YSE,</dependency>"),
            std::string::npos)
      << note;
}

TEST(AudioTrimSeam, TheStringsAreThere)
{
  const std::string po = Read("addons/resource.language.en_gb/resources/strings.po");
  for (const char* s : {"msgctxt \"#60020\"\nmsgid \"Audio PLL trimming\"",
                        "msgctxt \"#60022\"\nmsgid \"Needs the YSE audio output\"",
                        "msgctxt \"#60024\"\nmsgid \"Audio not on YSE\"",
                        "msgctxt \"#60026\"\nmsgid \"Sync engine not in use\"", "msgctxt \"#60021\"",
                        "msgctxt \"#60023\""})
    EXPECT_NE(po.find(s), std::string::npos) << s;
}

TEST(AudioTrimSeam, TheWindowSystemWiresItUp)
{
  const std::string src = Read("xbmc/windowing/amlogic/WinSystemAmlogic.cpp");
  // a change restarts the core from the message pump, never from the callback
  const std::string pump = Between(src, "bool CWinSystemAmlogic::MessagePump()", "\n}\n");
  EXPECT_NE(pump.find("AudioTrimPump();"), std::string::npos);
  EXPECT_NE(src.find("RegisterCallback(&audioTrimCallback"), std::string::npos);
  EXPECT_NE(src.find("UnregisterCallback(\n      &audioTrimCallback)"), std::string::npos);
  const std::string changed = Between(src, "void CWinSystemAmlogic::AudioTrimChanged(bool on)", "\n}\n");
  EXPECT_EQ(changed.find("systemctl"), std::string::npos) << changed;
  const std::string applied = Between(src, "void CWinSystemAmlogic::AudioTrimPump()", "\n}\n");
  EXPECT_NE(applied.find("Due(AppIsPlaying()"), std::string::npos) << applied;
  EXPECT_NE(applied.find("systemctl --no-block restart yse-core.service"), std::string::npos);
  // the notice: once per playback start
  const std::string announce = Between(src, "void CWinSystemAmlogic::Announce(", "\n}\n");
  EXPECT_NE(announce.find("message == \"OnPlay\")\n    CheckEngineRoute();"), std::string::npos)
      << announce;
}

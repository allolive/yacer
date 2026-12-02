/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <fstream>
#include <regex>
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
} // namespace

// The engine cuts a flushed tail at the mark: a flush without one plays the
// pre-seek sound, a mark before the flush returned cuts post-flush sound.
TEST(SyncEngineSeam, EveryAudioSinkFlushIsMarkedOnceItReturned)
{
  const std::string src = Read("xbmc/cores/VideoPlayer/VideoPlayerAudio.cpp");
  ASSERT_FALSE(src.empty());
  const std::regex flush(R"(m_audioSink\.Flush\(\);)");
  const std::regex marked(R"(m_audioSink\.Flush\(\);\s*CProcessInfo::AudioFlushed\(\);)");
  const auto count = [&src](const std::regex& r) {
    return std::distance(std::sregex_iterator(src.begin(), src.end(), r), std::sregex_iterator());
  };
  EXPECT_EQ(count(flush), 5);
  EXPECT_EQ(count(marked), count(flush));
}

// What the renderer decodes is decided before any passthrough setting is read.
TEST(SyncEngineSeam, TheRendererLeadsSupportsRaw)
{
  const std::string src = Read("xbmc/cores/AudioEngine/Engines/ActiveAE/ActiveAE.cpp");
  const size_t at = src.find("bool CActiveAE::SupportsRaw(AEAudioFormat &format)");
  ASSERT_NE(at, std::string::npos);
  const size_t renderer = src.find("CAESinkFactory::RendererDecodes", at);
  const size_t setting = src.find("SETTING_AUDIOOUTPUT_PASSTHROUGH)", at);
  ASSERT_NE(renderer, std::string::npos);
  ASSERT_NE(setting, std::string::npos);
  EXPECT_LT(renderer, setting);
  // a renderer that does not decode the bitstream refuses it before them too
  const size_t refuses = src.find("RendererTake::REFUSES", at);
  ASSERT_NE(refuses, std::string::npos);
  EXPECT_LT(refuses, setting);
  // and the settings are still all checked after it, unchanged
  for (const char* s : {"m_settings.ac3passthrough", "m_settings.dtspassthrough",
                        "m_settings.eac3passthrough", "m_settings.truehdpassthrough",
                        "m_settings.dtshdpassthrough", "AE_CONFIG_FIXED"})
    EXPECT_NE(src.find(s, renderer), std::string::npos) << s;
}

// The codec switch runs when the renderer's generation moves, as after a
// display reset.
TEST(SyncEngineSeam, ARendererChangeSwitchesTheCodec)
{
  const std::string src = Read("xbmc/cores/VideoPlayer/VideoPlayerAudio.cpp");
  EXPECT_NE(src.find("if (m_displayReset || rendererGen != m_rendererGen)"), std::string::npos);
}

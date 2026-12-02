/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// No silence of the sink's own on the sync engine's device (29_14): the accessor's default on a
// real IAESink, and where ActiveAE's sink thread and the ALSA sink use it, read from the patched
// tree (ActiveAESink needs the whole engine's threads to run).

#include "cores/AudioEngine/Interfaces/AESink.h"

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

size_t Count(const std::string& s, const std::string& what)
{
  size_t n = 0;
  for (size_t at = s.find(what); at != std::string::npos; at = s.find(what, at + 1))
    ++n;
  return n;
}

class COutput : public IAESink
{
public:
  const char* GetName() override { return "test"; }
  bool Initialize(AEAudioFormat&, std::string&) override { return true; }
  void Deinitialize() override {}
  double GetCacheTotal() override { return 0; }
  unsigned int AddPackets(uint8_t**, unsigned int frames, unsigned int) override { return frames; }
  void GetDelay(AEDelayStatus&) override {}
};

const char* const SINK = "xbmc/cores/AudioEngine/Engines/ActiveAE/ActiveAESink.cpp";
const char* const ALSA_H = "xbmc/cores/AudioEngine/Sinks/AESinkALSA.h";
const char* const ALSA = "xbmc/cores/AudioEngine/Sinks/AESinkALSA.cpp";
const char* const SILENCE = "OutputSamples(&m_sampleOfSilence);";
const char* const ASKED = "if (m_sink->NeedsSilence())\n";
} // namespace

// Every output keeps the silence unless it says otherwise
TEST(StartSilence, AnOutputGetsItUnlessItSaysNo)
{
  COutput output;
  EXPECT_TRUE(static_cast<const IAESink&>(output).NeedsSilence());
}

// Every silence the sink writes of its own asks the output first: both starts from idle (after a
// suspend, after standing idle) and the keep-alive while no stream plays
TEST(StartSilence, EverySilenceTheSinkWritesAsksTheOutput)
{
  const std::string src = Read(SINK);
  ASSERT_EQ(Count(src, SILENCE), 3u);
  EXPECT_EQ(Count(src, std::string(ASKED) + "              " + SILENCE), 1u); // after a suspend
  EXPECT_EQ(Count(src, std::string(ASKED) + "            " + SILENCE), 1u); // after idle
  const size_t keep = src.find("case S_TOP_CONFIGURED_SILENCE:");
  ASSERT_NE(keep, std::string::npos);
  const size_t asked = src.find("if (!m_sink->NeedsSilence())", keep);
  const size_t written = src.find(SILENCE, keep);
  ASSERT_NE(asked, std::string::npos);
  ASSERT_NE(written, std::string::npos);
  EXPECT_LT(asked, written);
  // without it the state goes round at the silence's own pace, not at once
  EXPECT_NE(src.find("m_extTimeout = SilenceDuration();", asked), std::string::npos);
  EXPECT_LT(src.find("m_extTimeout = SilenceDuration();", asked), written);
}

// The ALSA sink says no on the engine's device only
TEST(StartSilence, TheAlsaSinkSaysNoOnTheEnginesDevice)
{
  EXPECT_NE(Read(ALSA_H).find("bool NeedsSilence() const override { return !m_engine; }"),
            std::string::npos);
  const std::string src = Read(ALSA);
  const size_t engine = src.find("const bool engine = AMLSyncEngine::IsEngineDevice(device);");
  const size_t kept = src.find("m_engine = engine;");
  ASSERT_NE(engine, std::string::npos);
  ASSERT_NE(kept, std::string::npos);
  EXPECT_LT(engine, kept);
}

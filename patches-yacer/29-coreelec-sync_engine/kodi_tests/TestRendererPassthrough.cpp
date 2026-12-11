/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "ServiceBroker.h"
#include "cores/AudioEngine/AESinkFactory.h"
#include "cores/AudioEngine/Utils/AEUtil.h"
#include "utils/AMLSyncEngine.h"
#include "utils/StringUtils.h"

#include <cctype>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <string>
#include <thread>

#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <gtest/gtest.h>

// ordinary functions AESinkFactory.cpp and AEChannelInfo.cpp reach, defined here
CAEChannelInfo CAEUtil::GuessChLayout(const unsigned int)
{
  return CAEChannelInfo();
}
IAE* CServiceBroker::GetActiveAE()
{
  return nullptr;
}
bool StringUtils::EqualsNoCase(std::string_view a, std::string_view b) noexcept
{
  if (a.size() != b.size())
    return false;
  for (size_t i = 0; i < a.size(); ++i)
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i])))
      return false;
  return true;
}

using namespace AMLSyncEngine;
using T = CAEStreamInfo::DataType;

namespace
{

// what the renderer decodes: TrueHD, E-AC-3, AC-3 and the DTS family
constexpr uint32_t VS_ON = (1u << CODEC_DOLBY_DIGITAL) | (1u << CODEC_DTS) |
                           (1u << CODEC_DD_PLUS) | (1u << CODEC_DTS_HD) | (1u << CODEC_TRUEHD) |
                           (1u << CODEC_DTS_HD_MA);
constexpr uint32_t VS_OFF = 0;

const T BITSTREAMS[] = {T::STREAM_TYPE_AC3,      T::STREAM_TYPE_EAC3,     T::STREAM_TYPE_TRUEHD,
                        T::STREAM_TYPE_DTS_512,  T::STREAM_TYPE_DTS_1024, T::STREAM_TYPE_DTS_2048,
                        T::STREAM_TYPE_DTSHD_CORE, T::STREAM_TYPE_DTSHD,  T::STREAM_TYPE_DTSHD_MA};

// yse_shm.h YSE_RENDERER_PROTO, as the engine's renderer.rs writes it
constexpr uint32_t ENGINE_RENDERER_PROTO = 1;

// the engine's side of /run/yse/renderer
class Engine
{
public:
  explicit Engine(const std::string& path)
  {
    m_fd = open(path.c_str(), O_RDWR | O_CREAT, 0644);
    EXPECT_GE(m_fd, 0);
    EXPECT_EQ(ftruncate(m_fd, sizeof(RendererPage)), 0);
    m_page = static_cast<RendererPage*>(
        mmap(nullptr, sizeof(RendererPage), PROT_READ | PROT_WRITE, MAP_SHARED, m_fd, 0));
    // the renderer file's own version, as the engine writes it (yse_shm.h
    // YSE_RENDERER_PROTO 1), not the player page's PROTO: the two move apart
    m_page->proto = ENGINE_RENDERER_PROTO;
    __atomic_store_n(&m_page->magic, RENDERER_MAGIC, __ATOMIC_RELEASE);
  }
  ~Engine()
  {
    munmap(m_page, sizeof(RendererPage));
    close(m_fd);
  }
  void Renders(uint32_t codecs)
  {
    __atomic_store_n(&m_page->codecs, codecs, __ATOMIC_RELEASE);
    __atomic_store_n(&m_page->generation, m_page->generation + 1, __ATOMIC_RELEASE);
  }
  // what the device advertises changed for the renderer (engine/vscaps.rs)
  void CapsMoved()
  {
    __atomic_store_n(&m_page->capsGeneration, m_page->capsGeneration + 1, __ATOMIC_RELEASE);
  }
  // an engine from before capsGeneration: four words
  void Shrink() { EXPECT_EQ(ftruncate(m_fd, offsetof(RendererPage, capsGeneration)), 0); }

private:
  int m_fd = -1;
  RendererPage* m_page = nullptr;
};

class RendererPassthrough : public ::testing::Test
{
protected:
  void SetUp() override
  {
    char tmpl[] = "/tmp/yse-renderer-XXXXXX";
    ASSERT_NE(mkdtemp(tmpl), nullptr);
    m_dir = tmpl;
    m_path = m_dir + "/renderer";
  }
  void TearDown() override
  {
    unlink(m_path.c_str());
    rmdir(m_dir.c_str());
  }
  std::string m_dir;
  std::string m_path;
};

AEAudioFormat Raw(T type)
{
  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_RAW;
  f.m_streamInfo.m_type = type;
  return f;
}

} // namespace

TEST_F(RendererPassthrough, WithoutTheEngineNothingChanges)
{
  CRendererState state(m_path);
  EXPECT_EQ(state.Generation(), 0u);
  for (T t : BITSTREAMS)
    EXPECT_FALSE(RendererDecodes(state, "hdmi:CARD=YSE,DEV=0", t));
}

// VS On/Off x device x format. The passthrough settings are not an input here:
// with NONE, SupportsRaw goes on to them exactly as before.
TEST_F(RendererPassthrough, DecisionTable)
{
  Engine engine(m_path);
  CRendererState state(m_path);
  for (uint32_t vs : {VS_OFF, VS_ON})
  {
    engine.Renders(vs);
    for (const char* device : {"hdmi:CARD=YSE,DEV=0", "hdmi:CARD=AMLAUGESOUND,DEV=0",
                               "surround71:CARD=AMLAUGESOUND,DEV=0", "surround71:CARD=Loopback,DEV=0"})
    {
      const bool engineDevice = IsEngineDevice(device);
      for (T t : BITSTREAMS)
      {
        EXPECT_EQ(RendererDecodes(state, device, t), vs == VS_ON && engineDevice)
            << device << " type " << t << " vs " << vs;
        EXPECT_EQ(RendererTakes(state, device, t), vs == VS_ON && engineDevice ? Take::DECODES : Take::NONE)
            << device << " type " << t << " vs " << vs;
      }
      // PCM is never "decoded" by the renderer: it goes the PCM way as always
      EXPECT_FALSE(RendererDecodes(state, device, T::STREAM_TYPE_NULL));
    }
  }
}

TEST_F(RendererPassthrough, OnlyWhatTheRendererSaysItDecodes)
{
  Engine engine(m_path);
  CRendererState state(m_path);
  engine.Renders(1u << CODEC_TRUEHD);
  EXPECT_TRUE(RendererDecodes(state, "hdmi:CARD=YSE,DEV=0", T::STREAM_TYPE_TRUEHD));
  EXPECT_FALSE(RendererDecodes(state, "hdmi:CARD=YSE,DEV=0", T::STREAM_TYPE_EAC3));
  EXPECT_FALSE(RendererDecodes(state, "hdmi:CARD=YSE,DEV=0", T::STREAM_TYPE_DTSHD_MA));
  // what it renders and does not decode reaches it as PCM, whatever the
  // passthrough settings say (as the add-on's forcing made it before)
  EXPECT_EQ(RendererTakes(state, "hdmi:CARD=YSE,DEV=0", T::STREAM_TYPE_TRUEHD), Take::DECODES);
  EXPECT_EQ(RendererTakes(state, "hdmi:CARD=YSE,DEV=0", T::STREAM_TYPE_EAC3), Take::REFUSES);
  EXPECT_EQ(RendererTakes(state, "hdmi:CARD=YSE,DEV=0", T::STREAM_TYPE_DTSHD_MA), Take::REFUSES);
  EXPECT_EQ(RendererTakes(state, "hdmi:CARD=AMLAUGESOUND,DEV=0", T::STREAM_TYPE_EAC3), Take::NONE);
  // a PCM bit set by mistake decodes nothing
  engine.Renders(1u << CODEC_STEREO_PCM);
  EXPECT_FALSE(RendererDecodes(state, "hdmi:CARD=YSE,DEV=0", T::STREAM_TYPE_NULL));
}

TEST_F(RendererPassthrough, TheGenerationMovesWithEveryChange)
{
  Engine engine(m_path);
  CRendererState state(m_path);
  const unsigned int g0 = state.Generation();
  EXPECT_NE(g0, 0u); // a mapped page is never "no engine"
  engine.Renders(VS_ON);
  const unsigned int g1 = state.Generation();
  EXPECT_NE(g1, g0);
  EXPECT_EQ(state.Generation(), g1);
  engine.Renders(VS_OFF);
  EXPECT_NE(state.Generation(), g1);
}

// Before the engine has made its page the reader tries again at most once a
// second (it is asked on every decoded audio frame); the page appearing is a
// change of the generation.
TEST_F(RendererPassthrough, AnEngineThatComesLaterIsFound)
{
  CRendererState state(m_path);
  EXPECT_EQ(state.Generation(), 0u);
  Engine engine(m_path);
  engine.Renders(VS_ON);
  EXPECT_EQ(state.Generation(), 0u); // the next attempt waits its second
  std::this_thread::sleep_for(std::chrono::milliseconds(1100));
  EXPECT_NE(state.Generation(), 0u);
  EXPECT_TRUE(RendererDecodes(state, "hdmi:CARD=YSE,DEV=0", T::STREAM_TYPE_TRUEHD));
}

// CAESinkFactory hands the question to the device's driver, whatever form the
// setting's device string takes, and to no other.
TEST_F(RendererPassthrough, TheFactoryAsksTheDevicesDriver)
{
  Engine engine(m_path);
  CRendererState state(m_path);
  engine.Renders(VS_ON);
  AE::AESinkRegEntry alsa;
  alsa.sinkName = "ALSA";
  alsa.rendererDecodesFunc = [&state](const std::string& device, const AEAudioFormat& format)
  { return static_cast<AE::RendererTake>(RendererTakes(state, device, format.m_streamInfo.m_type)); };
  alsa.rendererGenerationFunc = [&state] { return state.Generation(); };
  AE::AESinkRegEntry other;
  other.sinkName = "PULSE";
  AE::CAESinkFactory::RegisterSink(alsa);
  AE::CAESinkFactory::RegisterSink(other);

  EXPECT_EQ(AE::RendererTake::DECODES, AE::CAESinkFactory::RendererDecodes("ALSA:hdmi:CARD=YSE,DEV=0",
                                                  Raw(T::STREAM_TYPE_TRUEHD)));
  EXPECT_EQ(AE::RendererTake::DECODES, AE::CAESinkFactory::RendererDecodes("ALSA:hdmi:CARD=YSE,DEV=0|Yacer",
                                                  Raw(T::STREAM_TYPE_DTSHD_MA)));
  EXPECT_EQ(AE::RendererTake::NONE, AE::CAESinkFactory::RendererDecodes("ALSA:hdmi:CARD=AMLAUGESOUND,DEV=0",
                                                   Raw(T::STREAM_TYPE_TRUEHD)));
  EXPECT_EQ(AE::RendererTake::NONE, AE::CAESinkFactory::RendererDecodes("PULSE:hdmi:CARD=YSE,DEV=0",
                                                   Raw(T::STREAM_TYPE_TRUEHD)));
  EXPECT_EQ(AE::RendererTake::NONE, AE::CAESinkFactory::RendererDecodes("", Raw(T::STREAM_TYPE_TRUEHD)));

  const unsigned int g = AE::CAESinkFactory::RendererGeneration();
  EXPECT_EQ(g, state.Generation());
  engine.Renders(VS_OFF);
  EXPECT_NE(AE::CAESinkFactory::RendererGeneration(), g);
  EXPECT_EQ(AE::RendererTake::NONE, AE::CAESinkFactory::RendererDecodes("ALSA:hdmi:CARD=YSE,DEV=0",
                                                   Raw(T::STREAM_TYPE_TRUEHD)));
  AE::CAESinkFactory::ClearSinks();
  EXPECT_EQ(AE::RendererTake::NONE, AE::CAESinkFactory::RendererDecodes("ALSA:hdmi:CARD=YSE,DEV=0",
                                                   Raw(T::STREAM_TYPE_TRUEHD)));
  EXPECT_EQ(AE::CAESinkFactory::RendererGeneration(), 0u);
}

// While Virtual Sound renders, a bitstream it does not decode is refused by
// the factory too: SupportsRaw then says no, Kodi decodes it and the renderer
// takes its PCM, whatever the per-format setting says.
TEST_F(RendererPassthrough, WhatTheRendererDoesNotDecodeComesAsPcm)
{
  Engine engine(m_path);
  CRendererState state(m_path);
  engine.Renders(1u << CODEC_TRUEHD);
  AE::AESinkRegEntry alsa;
  alsa.sinkName = "ALSA";
  alsa.rendererDecodesFunc = [&state](const std::string& device, const AEAudioFormat& format)
  { return static_cast<AE::RendererTake>(RendererTakes(state, device, format.m_streamInfo.m_type)); };
  AE::CAESinkFactory::RegisterSink(alsa);
  EXPECT_EQ(AE::RendererTake::REFUSES, AE::CAESinkFactory::RendererDecodes("ALSA:hdmi:CARD=YSE,DEV=0", Raw(T::STREAM_TYPE_AC3)));
  engine.Renders(VS_OFF);
  EXPECT_EQ(AE::RendererTake::NONE, AE::CAESinkFactory::RendererDecodes("ALSA:hdmi:CARD=YSE,DEV=0", Raw(T::STREAM_TYPE_AC3)));
  AE::CAESinkFactory::ClearSinks();
}

// What the engine's device advertises moving for the renderer is read from the
// page; an engine that writes four words reads as no move
// The renderer file is the engine's, at its own version: it maps whatever
// version the player page (PROTO) is at. On the box (batch 2) the page was at
// 3 and the file at 1: the file never mapped, so no codec the renderer decodes
// and no capabilities move ever reached Kodi
TEST_F(RendererPassthrough, TheEnginesFileMapsAtItsOwnVersion)
{
  static_assert(PROTO != ENGINE_RENDERER_PROTO, "the case this covers: the versions apart");
  Engine engine(m_path);
  engine.Renders(VS_ON);
  engine.CapsMoved();
  CRendererState state(m_path);
  EXPECT_TRUE(state.Renders());
  EXPECT_NE(state.Generation(), 0u);
  EXPECT_EQ(state.CapsGeneration(), 1u);
  EXPECT_TRUE(RendererDecodes(state, "hdmi:CARD=YSE,DEV=0", T::STREAM_TYPE_AC3));
}

TEST_F(RendererPassthrough, TheCapabilitiesCountIsTheEnginesFifthWord)
{
  {
    CRendererState none(m_path);
    EXPECT_EQ(none.CapsGeneration(), 0u);
  }
  Engine engine(m_path);
  CRendererState state(m_path);
  EXPECT_EQ(state.CapsGeneration(), 0u);
  engine.CapsMoved();
  EXPECT_EQ(state.CapsGeneration(), 1u);
  engine.Renders(VS_ON);
  EXPECT_EQ(state.CapsGeneration(), 1u) << "the codecs moving is not a capabilities move";
  engine.Shrink();
  CRendererState old(m_path);
  EXPECT_TRUE(old.Renders()) << "a four-word page still maps";
}

// When Kodi lists the devices again: every move at once, playing or not (a
// listing is no gap, and ActiveAE keeps a sink the device still offers); a
// reopen only with no player playing. Before 29_21 a move seen while a film
// played was not told until its pause, so the add-on paused a second for every
// On and Off whether Kodi then reopened or not.
TEST(EngineCapsFollower, AMoveIsToldAtOnceAndAReopenOnlyWithNoPlayerPlaying)
{
  using AMLSyncEngine::CapsAnswer;
  CCapsFollower f;
  EXPECT_FALSE(f.Due(3, false).due) << "the first look is what Kodi listed";
  EXPECT_EQ(f.Line(), "3 listed");
  auto ask = f.Due(4, false);
  EXPECT_TRUE(ask.due) << "Virtual Sound switched in the menus";
  EXPECT_TRUE(ask.mayReopen);
  EXPECT_EQ(f.Line(), "4 asked");
  EXPECT_FALSE(f.Due(4, false).due) << "once";
  f.Answered(ask.number, CapsAnswer::REOPENED);
  EXPECT_EQ(f.Line(), "4 reopened");

  // switched mid-film, the sink still offered: told at once, kept, nothing more
  ask = f.Due(5, true);
  EXPECT_TRUE(ask.due);
  EXPECT_FALSE(ask.mayReopen) << "no reopen while it plays";
  f.Answered(ask.number, CapsAnswer::KEPT);
  EXPECT_EQ(f.Line(), "5 kept");
  EXPECT_FALSE(f.Due(5, true).due);
  EXPECT_FALSE(f.Due(5, false).due) << "a pause after a kept sink asks nothing";

  // switched mid-film, a reopen needed: it waits, and is asked at the pause, once
  ask = f.Due(6, true);
  ASSERT_TRUE(ask.due);
  f.Answered(ask.number, CapsAnswer::WAITS);
  EXPECT_EQ(f.Line(), "6 waits");
  EXPECT_FALSE(f.Due(6, true).due) << "still playing";
  ask = f.Due(6, false);
  EXPECT_TRUE(ask.due) << "the pause";
  EXPECT_TRUE(ask.mayReopen);
  EXPECT_FALSE(f.Due(6, false).due) << "asked, no answer yet: not again";
  f.Answered(ask.number, CapsAnswer::REOPENED);
  EXPECT_EQ(f.Line(), "6 reopened");
  EXPECT_FALSE(f.Due(6, false).due);

  // the page mapping late (0 until then) is a move too
  CCapsFollower late;
  EXPECT_FALSE(late.Due(0, false).due);
  EXPECT_TRUE(late.Due(2, false).due);
}

// On and Off in quick succession: the answer to the first ask arriving after
// the second was made is not the answer to the second (the add-on would take
// it for the move it watches and not pause where a reopen waits).
TEST(EngineCapsFollower, AnAnswerIsTheAnswerToItsOwnAsk)
{
  using AMLSyncEngine::CapsAnswer;
  CCapsFollower f;
  f.Due(1, true);
  const auto first = f.Due(2, true);
  const auto second = f.Due(3, true);
  ASSERT_TRUE(first.due);
  ASSERT_TRUE(second.due);
  EXPECT_NE(first.number, second.number);
  f.Answered(first.number, CapsAnswer::KEPT);
  EXPECT_EQ(f.Line(), "3 asked") << "the first ask's answer";
  f.Answered(second.number, CapsAnswer::WAITS);
  EXPECT_EQ(f.Line(), "3 waits");
  EXPECT_TRUE(f.Due(3, false).due);
}

// 29_31: a reopen made under a paused film is said only once the player has put its stream
// back on the film's time; until then the line says what it said before
TEST(EngineCapsFollower, AReopenUnderAPausedFilmIsSaidOnceItsStreamIsBack)
{
  using AMLSyncEngine::CapsAnswer;
  CCapsFollower f;
  f.Due(1, false);
  auto ask = f.Due(2, true);
  ASSERT_TRUE(ask.due);
  f.Answered(ask.number, CapsAnswer::WAITS);
  ask = f.Due(2, false);
  ASSERT_TRUE(ask.due) << "the add-on's pause";
  f.Answered(ask.number, CapsAnswer::REOPENED);
  EXPECT_TRUE(f.TakeReopened());
  EXPECT_FALSE(f.TakeReopened()) << "once";
  f.HoldReopened(true);
  EXPECT_EQ(f.Line(), "2 waits") << "the add-on stays paused";
  f.HoldReopened(false);
  EXPECT_EQ(f.Line(), "2 reopened");
  // a sink kept is no reopen
  ask = f.Due(3, false);
  f.Answered(ask.number, CapsAnswer::KEPT);
  EXPECT_FALSE(f.TakeReopened());
  // an answer to an earlier ask is no reopen of the last
  const auto first = f.Due(4, true);
  const auto second = f.Due(5, true);
  f.Answered(first.number, CapsAnswer::REOPENED);
  EXPECT_FALSE(f.TakeReopened());
  f.Answered(second.number, CapsAnswer::REOPENED);
  EXPECT_TRUE(f.TakeReopened());
}

// 29_31: a move told while a reopen is held is said with its own generation, and held with the
// reopen: "asked" (still to wait for) until the restore seek is made, then its own answer. Never
// the newer generation with the word the earlier one said before its reopen.
TEST(EngineCapsFollower, AMoveDuringAHeldReopenIsSaidWithItsOwnGeneration)
{
  using AMLSyncEngine::CapsAnswer;
  for (const CapsAnswer answer : {CapsAnswer::KEPT, CapsAnswer::REOPENED})
  {
    const std::string word = answer == CapsAnswer::KEPT ? "kept" : "reopened";
    CCapsFollower f;
    f.Due(1, false);
    auto ask = f.Due(2, true);
    f.Answered(ask.number, CapsAnswer::WAITS);
    ask = f.Due(2, false);
    f.Answered(ask.number, CapsAnswer::REOPENED);
    ASSERT_TRUE(f.TakeReopened());
    f.HoldReopened(true);
    ASSERT_EQ(f.Line(), "2 waits");
    ask = f.Due(3, false);
    ASSERT_TRUE(ask.due);
    EXPECT_EQ(f.Line(), "3 asked") << word;
    f.Answered(ask.number, answer);
    EXPECT_EQ(f.Line(), "3 asked") << word << ": the restore seek is not made yet";
    f.HoldReopened(false);
    EXPECT_EQ(f.Line(), "3 " + word);
  }
}

// The player's restore seek, reached through the codec: none to ask without one, and nothing to
// wait for once it has gone
TEST(EngineCapsFollower, TheRestoreSeekIsAskedOfThePlayerWhileACodecHoldsIt)
{
  AMLSyncEngine::SetRestoreSeeker({});
  EXPECT_FALSE(AMLSyncEngine::AskRestoreSeek().has_value());
  EXPECT_TRUE(AMLSyncEngine::IsRestoreSeekMade(1));
  unsigned int asked = 0;
  unsigned int made = 0;
  AMLSyncEngine::SetRestoreSeeker({[&asked] { return ++asked; },
                                   [&made](unsigned int ask) { return made >= ask; }});
  const auto ask = AMLSyncEngine::AskRestoreSeek();
  ASSERT_TRUE(ask.has_value());
  EXPECT_EQ(*ask, 1u);
  EXPECT_FALSE(AMLSyncEngine::IsRestoreSeekMade(*ask));
  made = 1;
  EXPECT_TRUE(AMLSyncEngine::IsRestoreSeekMade(*ask));
  AMLSyncEngine::SetRestoreSeeker({});
  EXPECT_TRUE(AMLSyncEngine::IsRestoreSeekMade(2)) << "the codec gone: nothing to wait for";
}

// The answer travels in one word from ActiveAE's thread to the watcher's, taken once.
TEST(EngineCapsFollower, TheAnswerIsTakenWithItsAskOnce)
{
  using AMLSyncEngine::CapsAnswer;
  AMLSyncEngine::AnswerCaps(7, CapsAnswer::WAITS);
  const auto [ask, answer] = AMLSyncEngine::TakeCapsAnswer();
  EXPECT_EQ(ask, 7u);
  EXPECT_EQ(answer, CapsAnswer::WAITS);
  const auto [none, nothing] = AMLSyncEngine::TakeCapsAnswer();
  EXPECT_EQ(nothing, CapsAnswer::NONE);
  (void)none;
}

// The add-on's line, written whole where it reads it.
TEST_F(RendererPassthrough, TheCapsLineIsWrittenWhole)
{
  const std::string path = m_path + "-caps";
  ASSERT_TRUE(AMLSyncEngine::WriteCapsLine("12 waits", path));
  std::ifstream in(path);
  std::string line;
  std::getline(in, line);
  EXPECT_EQ(line, "12 waits");
  std::ifstream tmp(path + ".new");
  EXPECT_FALSE(tmp.good()) << "renamed over it";
  unlink(path.c_str());
}

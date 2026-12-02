/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The timed start's request and answer (29_15, the display grid 29_16): the page's start fields outside the seqlock, the
// answer file and the wait for it, and the un-pause asked with the clock still stopped. Where the
// player restarts the clock on the answer is read from the patched tree.

#include "utils/AMLSyncEngine.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

#include <fcntl.h>
#include <unistd.h>

#include <gtest/gtest.h>

using namespace AMLSyncEngine;

namespace
{
int64_t RawNow()
{
  struct timespec ts{};
  clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
  return static_cast<int64_t>(ts.tv_sec) * 1'000'000'000 + ts.tv_nsec;
}

std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_SOURCE_DIR) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

class TimedStart : public ::testing::Test
{
protected:
  void SetUp() override
  {
    char tmpl[] = "/tmp/yse-start-XXXXXX";
    ASSERT_NE(mkdtemp(tmpl), nullptr);
    m_dir = tmpl;
    m_page = m_dir + "/page";
    m_start = m_dir + "/start";
  }
  void TearDown() override
  {
    CPageWriter::GetInstance().Close();
    SetEngineStreamOpen(false);
    unlink(m_page.c_str());
    unlink(m_start.c_str());
    unlink((m_start + ".tmp").c_str());
    rmdir(m_dir.c_str());
  }

  // as the core writes it: whole, through a rename
  void Answer(uint32_t seq, int64_t atNs, uint32_t leadinMs, uint32_t cfgMs = 500,
              uint32_t magic = START_MAGIC, uint32_t proto = START_PROTO)
  {
    StartAnswer a{magic, proto, seq, leadinMs * 48, atNs, leadinMs, cfgMs};
    const std::string tmp = m_start + ".tmp";
    std::ofstream(tmp, std::ios::binary).write(reinterpret_cast<const char*>(&a), sizeof(a));
    ASSERT_EQ(rename(tmp.c_str(), m_start.c_str()), 0);
  }

  std::string m_dir;
  std::string m_page;
  std::string m_start;
};
} // namespace

TEST(TimedStartLayout, IsTheEnginesAnswer)
{
  EXPECT_EQ(sizeof(StartAnswer), 32u);
  EXPECT_EQ(offsetof(StartAnswer, seq), 8u);
  EXPECT_EQ(offsetof(StartAnswer, leadin), 12u);
  EXPECT_EQ(offsetof(StartAnswer, at_ns), 16u);
  EXPECT_EQ(offsetof(StartAnswer, leadin_ms), 24u);
  EXPECT_EQ(offsetof(StartAnswer, leadin_cfg_ms), 28u);
  EXPECT_EQ(START_MAGIC, 0x31545359u);
  EXPECT_EQ(START_UNPAUSE, 1u);
  EXPECT_EQ(START_SPOT, 2u);
  EXPECT_STREQ(START_PATH, "/run/yse/start");
}

// A request numbers itself, kind and frame in place before its number
TEST_F(TimedStart, ARequestNumbersItself)
{
  CPageWriter w;
  ASSERT_TRUE(w.Open(m_page));
  EXPECT_EQ(w.RequestStart(START_SPOT, 0), 1u);
  EXPECT_EQ(w.RequestStart(START_UNPAUSE, 0), 2u);
  const auto p = w.Read();
  ASSERT_TRUE(p);
  EXPECT_EQ(p->start_seq, 2u);
  EXPECT_EQ(p->start_kind, START_UNPAUSE);
  EXPECT_EQ(p->start_frame, 0u);
}

// The seqlocked writes leave the start fields alone: a frame published after a request does not
// take it back
TEST_F(TimedStart, PublishingLeavesTheRequestAlone)
{
  CPageWriter w;
  ASSERT_TRUE(w.Open(m_page));
  w.RequestStart(START_SPOT, 0);
  Picture pic;
  pic.clock_speed = 1.0;
  w.Publish(pic, std::nullopt);
  w.Flushed();
  w.ClockChanged(1, 2, 0.0);
  const auto p = w.Read();
  ASSERT_TRUE(p);
  EXPECT_EQ(p->start_seq, 1u);
  EXPECT_EQ(p->start_kind, START_SPOT);
}

TEST_F(TimedStart, NoPageNoRequest)
{
  CPageWriter w;
  EXPECT_EQ(w.RequestStart(START_UNPAUSE, 0), 0u);
}

// Only a whole answer of this layout counts; the core's own (seq 0) carries the lead-in configured
TEST_F(TimedStart, OnlyTheEnginesAnswerCounts)
{
  EXPECT_FALSE(ReadStartAnswer(m_start));
  EXPECT_FALSE(StartAnswerWaitNs(m_start));
  Answer(0, 0, 0, 500, 0x12345678);
  EXPECT_FALSE(ReadStartAnswer(m_start));
  Answer(0, 0, 0, 500, START_MAGIC, 2);
  EXPECT_FALSE(ReadStartAnswer(m_start));
  {
    std::ofstream(m_start, std::ios::binary | std::ios::trunc).write("YST1", 4);
  }
  EXPECT_FALSE(ReadStartAnswer(m_start));
  Answer(0, 0, 0, 500);
  ASSERT_TRUE(ReadStartAnswer(m_start));
  EXPECT_EQ(*StartAnswerWaitNs(m_start), 500'000'000);
}

// The wait takes the answer to its own request, not an earlier one, and gives up at the deadline
TEST_F(TimedStart, TheWaitTakesItsOwnAnswerOrNone)
{
  Answer(4, 123, 500);
  const int64_t t0 = RawNow();
  EXPECT_FALSE(WaitStartAnswer(5, t0 + 20'000'000, m_start));
  EXPECT_GE(RawNow() - t0, 20'000'000);
  EXPECT_FALSE(WaitStartAnswer(0, RawNow() + 20'000'000, m_start)); // 0 is never asked

  std::thread core([this] {
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    Answer(5, 777, 480);
  });
  const auto a = WaitStartAnswer(5, RawNow() + 2'000'000'000, m_start);
  core.join();
  ASSERT_TRUE(a);
  EXPECT_EQ(a->at_ns, 777);
  EXPECT_EQ(a->leadin_ms, 480u);
}

// Without a stream on the engine's device there is nothing to ask
TEST_F(TimedStart, NoEngineStreamNoTimedUnpause)
{
  ASSERT_TRUE(CPageWriter::GetInstance().Open(m_page));
  Answer(0, 0, 0, 500);
  SetEngineStreamOpen(false);
  EXPECT_FALSE(TimedUnpause(0, 0, m_start));
  EXPECT_EQ(CPageWriter::GetInstance().Read()->start_seq, 0u);
}

// The un-pause asks, with the request the core answers, and returns how long from now the clock
// reaches the stop: the instant the core gave, less now
TEST_F(TimedStart, AnUnpauseAsksAndTakesTheInstantAnswered)
{
  ASSERT_TRUE(CPageWriter::GetInstance().Open(m_page));
  Answer(0, 0, 0, 500);
  SetEngineStreamOpen(true);
  std::atomic<bool> stop{false};
  std::atomic<int64_t> answered{0};
  std::thread core([this, &stop, &answered] {
    // the core: on a new request, an answer placing the stop 300 ms out
    uint32_t seen = 0;
    while (!stop)
    {
      const auto p = CPageWriter::GetInstance().Read();
      if (p && p->start_seq != seen)
      {
        seen = p->start_seq;
        EXPECT_EQ(p->start_kind, START_UNPAUSE);
        EXPECT_EQ(p->start_frame, 0u); // the stop frame is the engine's own
        const int64_t now = RawNow();
        answered = now;
        Answer(seen, now + 300'000'000, 500);
      }
      std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
  });
  const auto in = TimedUnpause(0, 0, m_start);
  const int64_t done = RawNow();
  stop = true;
  core.join();
  ASSERT_TRUE(in);
  // the instant less the time it was read at, which lies between the answer and the return (a
  // fixed bound would be the test host's scheduling: 13 ms once, on a loaded host at nice 19)
  const int64_t at = answered + 300'000'000;
  EXPECT_GE(*in, (at - done) / 1e3); // microseconds
  EXPECT_LE(*in, (at - answered) / 1e3);
}

// No answer within the lead-in configured: the clock starts at once
TEST_F(TimedStart, NoAnswerTheClockStartsAtOnce)
{
  ASSERT_TRUE(CPageWriter::GetInstance().Open(m_page));
  Answer(0, 0, 0, 30);
  SetEngineStreamOpen(true);
  const int64_t t0 = RawNow();
  EXPECT_FALSE(TimedUnpause(0, 0, m_start));
  EXPECT_GE(RawNow() - t0, 30'000'000);
  EXPECT_EQ(CPageWriter::GetInstance().Read()->start_seq, 1u); // it did ask
}

// The request carries the display grid the start must land on, written before its number
TEST_F(TimedStart, TheRequestCarriesTheGrid)
{
  CPageWriter w;
  ASSERT_TRUE(w.Open(m_page));
  const uint32_t seq = w.RequestStart(START_UNPAUSE, 0, 1'234'567'890, 41'708'333);
  const auto p = w.Read();
  ASSERT_TRUE(p);
  EXPECT_EQ(p->start_seq, seq);
  EXPECT_EQ(p->start_grid_ns, 1'234'567'890);
  EXPECT_EQ(p->start_period_ns, 41'708'333);
}

// The grid point is where a start now would land at phase 0: the phase (DVD time, us) later.
// With the engine answering on the grid (a whole number of periods from it), the clock reads its
// start value where the picture is at phase 0, on 24p at 24 Hz and on 24p at 60 Hz (the vblank
// period) alike; an answer off the grid, as before 29_16, leaves the remainder as the picture's
// error against the clock.
TEST(TimedStartGrid, AnAnswerOnTheGridKeepsThePhase)
{
  for (const int64_t period : {int64_t{41'708'333}, int64_t{16'683'333}})
  {
    const int64_t now = 5'000'000'000;
    for (const double phaseUs : {-20'000.0, -3'000.0, 0.0, 7'500.0, 14'320.0})
    {
      if (std::abs(phaseUs) * 1000 > period / 2)
        continue;
      const int64_t grid = StartGridNs(now, phaseUs);
      EXPECT_EQ(grid, now + static_cast<int64_t>(phaseUs * 1000));
      // the phase a start at instant t would have: the phase now, plus how much later it is
      auto phaseAt = [&](int64_t t)
      { return std::remainder(phaseUs * 1000.0 - static_cast<double>(t - now), static_cast<double>(period)); };
      EXPECT_NEAR(phaseAt(grid), 0.0, 1.0);
      // the engine's earliest instant, rounded up onto the grid
      for (const int64_t earliest : {now + 23'365'000, now + 1'020'899'000})
      {
        int64_t at = grid + ((earliest - grid + period - 1) / period) * period;
        EXPECT_GE(at, earliest);
        EXPECT_LT(at - earliest, period);
        EXPECT_NEAR(phaseAt(at), 0.0, 1.0);
      }
    }
  }
}

// The AML codec gives the grid from the genlock's own phase, for the clock where it stopped and
// the frame last presented, with the refresh period
TEST(TimedStartSeam, TheAmlCodecGivesTheGrid)
{
  const std::string codec = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/AMLCodec.cpp");
  const size_t at = codec.find("m_processInfo.SetTimedResume(");
  ASSERT_NE(at, std::string::npos);
  const std::string resume = codec.substr(at, codec.find("});", at) - at);
  EXPECT_NE(resume.find("CAMLGenlock::Phase(rate, clock->GetClock(), m_processInfo,"), std::string::npos);
  EXPECT_NE(resume.find("grid = AMLSyncEngine::StartGridNs(now, *phase);"), std::string::npos);
  EXPECT_NE(resume.find("period = std::llround(1e9 / rate);"), std::string::npos);
  EXPECT_NE(resume.find("return AMLSyncEngine::TimedUnpause(grid, period);"), std::string::npos);
  EXPECT_NE(codec.find("m_presentedPts.store(static_cast<double>(omxPts), std::memory_order_relaxed);"),
            std::string::npos);
}

// The player asks with the clock still stopped, restarts it, and moves it so it reads the stop
// that much later; the stream players get the speed after
TEST(TimedStartSeam, ThePlayerRestartsTheClockOnTheAnswer)
{
  const std::string src = Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  const size_t handler = src.find("pMsg->IsType(CDVDMsg::PLAYER_SETSPEED)");
  ASSERT_NE(handler, std::string::npos);
  const size_t unpause = src.find(
      "const bool unpause = m_playSpeed == DVD_PLAYSPEED_PAUSE && speed == DVD_PLAYSPEED_NORMAL;",
      handler);
  const size_t assigned = src.find("m_playSpeed = speed;", handler);
  const size_t stopped = src.find("const double stoppedAt = m_clock.GetClock();", handler);
  const size_t asked = src.find("unpause ? m_processInfo->GetTimedResume() : std::nullopt;", handler);
  const size_t restart = src.find("m_clock.SetSpeed(speed);", handler);
  const size_t anchor =
      src.find("m_clock.Discontinuity(stoppedAt, m_clock.GetAbsoluteClock() + *resumeIn);", handler);
  const size_t audio = src.find("m_VideoPlayerAudio->SetSpeed(speed);", handler);
  for (size_t at : {unpause, assigned, stopped, asked, restart, anchor, audio})
    ASSERT_NE(at, std::string::npos);
  EXPECT_LT(unpause, assigned);
  EXPECT_LT(stopped, asked);
  EXPECT_LT(asked, restart);
  EXPECT_LT(restart, anchor);
  EXPECT_LT(anchor, audio);
}

// The AML codec offers the un-pause while it lives; the ALSA sink says when a stream is open on
// the engine's device
TEST(TimedStartSeam, TheAmlCodecAndTheSinkWireItUp)
{
  const std::string codec = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/AMLCodec.cpp");
  EXPECT_NE(codec.find("m_processInfo.SetTimedResume(nullptr);"), std::string::npos);
  const std::string sink = Read("xbmc/cores/AudioEngine/Sinks/AESinkALSA.cpp");
  EXPECT_NE(sink.find("if (m_engine)\n    AMLSyncEngine::SetEngineStreamOpen(true);"),
            std::string::npos);
  EXPECT_NE(sink.find("if (std::exchange(m_engine, false))\n    AMLSyncEngine::SetEngineStreamOpen(false);"),
            std::string::npos);
}

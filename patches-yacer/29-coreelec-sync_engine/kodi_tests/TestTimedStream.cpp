/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// A stream's timed start (29_24): a film's start, a seek and a saved spot on the sync engine's
// device ask the engine (page proto 4, start_kind SPOT, the first sample's offset) with the clock
// still stopped; the clock reads its start value at the instant answered and ActiveAE takes no
// correction from the first sample. A saved spot starts its sound the lead-in configured ahead of
// it. The request, the answer and the arming against a stand-in core; where the player, the audio
// player, ActiveAE and the AML codec take part, read from the patched tree.

#include "utils/AMLSyncEngine.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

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

// the text between two markers of a source, from the first
std::string Between(const std::string& src, const std::string& from, const std::string& to)
{
  const size_t a = src.find(from);
  if (a == std::string::npos)
    return {};
  const size_t b = src.find(to, a);
  return src.substr(a, b == std::string::npos ? std::string::npos : b - a);
}

class TimedStream : public ::testing::Test
{
protected:
  void SetUp() override
  {
    char tmpl[] = "/tmp/yse-spot-XXXXXX";
    ASSERT_NE(mkdtemp(tmpl), nullptr);
    m_dir = tmpl;
    m_page = m_dir + "/page";
    m_start = m_dir + "/start";
    TakeTimedStart();
    TakeSelfTimedStart();
  }
  void TearDown() override
  {
    CPageWriter::GetInstance().Close();
    SetEngineStreamOpen(false);
    TakeTimedStart();
    TakeSelfTimedStart();
    SetClockPlacer(nullptr);
    unlink(m_page.c_str());
    unlink(m_start.c_str());
    unlink((m_start + ".tmp").c_str());
    rmdir(m_dir.c_str());
  }

  // as the core writes it: whole, through a rename
  void Answer(uint32_t seq, int64_t atNs, uint32_t cfgMs = 500)
  {
    StartAnswer a{START_MAGIC, START_PROTO, seq, 0, atNs, 0, cfgMs};
    const std::string tmp = m_start + ".tmp";
    std::ofstream(tmp, std::ios::binary).write(reinterpret_cast<const char*>(&a), sizeof(a));
    ASSERT_EQ(rename(tmp.c_str(), m_start.c_str()), 0);
  }

  std::string m_dir;
  std::string m_page;
  std::string m_start;
};
} // namespace

// The request is a SPOT with the grid and the first sample's offset, its number written last; the
// answer gives how long from now the clock reads its start value, and arms ActiveAE's start once
TEST_F(TimedStream, AStartAsksASpotAndTakesTheInstantAnswered)
{
  ASSERT_TRUE(CPageWriter::GetInstance().Open(m_page));
  Answer(0, 0);
  SetEngineStreamOpen(true);
  std::atomic<bool> stop{false};
  std::atomic<int64_t> answered{0};
  std::thread core(
      [this, &stop, &answered]
      {
        uint32_t seen = 0;
        while (!stop)
        {
          const auto p = CPageWriter::GetInstance().Read();
          if (p && p->start_seq != seen)
          {
            seen = p->start_seq;
            EXPECT_EQ(p->start_kind, START_SPOT);
            EXPECT_EQ(p->start_frame, 0u);
            EXPECT_EQ(p->start_grid_ns, 1'000'000'000);
            EXPECT_EQ(p->start_period_ns, 41'708'333);
            EXPECT_EQ(p->start_offset_ns, 12'500'000);
            const int64_t now = RawNow();
            answered = now;
            Answer(seen, now + 80'000'000);
          }
          std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
      });
  const auto in = TimedStart(1'000'000'000, 41'708'333, 12'500'000, m_start);
  const int64_t done = RawNow();
  stop = true;
  core.join();
  ASSERT_TRUE(in);
  const int64_t at = answered + 80'000'000;
  EXPECT_GE(*in, (at - done) / 1e3);
  EXPECT_LE(*in, (at - answered) / 1e3);
  EXPECT_TRUE(TakeTimedStart());
  EXPECT_FALSE(TakeTimedStart()); // once
}

// A negative offset (the first sample before the start value: never asked so) goes as none
TEST_F(TimedStream, TheOffsetIsNeverNegative)
{
  ASSERT_TRUE(CPageWriter::GetInstance().Open(m_page));
  Answer(0, 0, 20);
  SetEngineStreamOpen(true);
  EXPECT_FALSE(TimedStart(0, 0, -5'000'000, m_start));
  EXPECT_EQ(CPageWriter::GetInstance().Read()->start_offset_ns, 0);
}

// No stream on the engine's device: no request, nothing armed
TEST_F(TimedStream, NoEngineStreamNoTimedStart)
{
  ASSERT_TRUE(CPageWriter::GetInstance().Open(m_page));
  Answer(0, 0);
  SetEngineStreamOpen(false);
  EXPECT_FALSE(TimedStart(0, 0, 0, m_start));
  EXPECT_EQ(CPageWriter::GetInstance().Read()->start_seq, 0u);
  EXPECT_FALSE(TakeTimedStart());
}

// No answer within the configured wait: no timed start armed (the clock's placement is, 29_28)
TEST_F(TimedStream, NoAnswerNothingArmed)
{
  ASSERT_TRUE(CPageWriter::GetInstance().Open(m_page));
  Answer(0, 0, 20);
  SetEngineStreamOpen(true);
  EXPECT_FALSE(TimedStart(0, 0, 0, m_start));
  EXPECT_EQ(CPageWriter::GetInstance().Read()->start_seq, 1u); // it did ask
  EXPECT_FALSE(TakeTimedStart());
}

// No answer: the clock is put on the first sample instead, once; a start with no request (no
// engine stream) arms nothing, and the next request clears what an earlier one armed
TEST_F(TimedStream, NoAnswerPutsTheClockOnTheFirstSample)
{
  ASSERT_TRUE(CPageWriter::GetInstance().Open(m_page));
  Answer(0, 0, 20);
  SetEngineStreamOpen(true);
  EXPECT_FALSE(TimedStart(0, 0, 0, m_start));
  EXPECT_FALSE(TakeTimedStart());
  EXPECT_TRUE(TakeSelfTimedStart());
  EXPECT_FALSE(TakeSelfTimedStart()); // once
  EXPECT_FALSE(TimedStart(0, 0, 0, m_start));
  SetEngineStreamOpen(false);
  EXPECT_FALSE(TimedStart(0, 0, 0, m_start));
  EXPECT_FALSE(TakeSelfTimedStart());
}

// An answered start arms the timed start only, never the clock's placement
TEST_F(TimedStream, AnAnswerArmsNoPlacement)
{
  ASSERT_TRUE(CPageWriter::GetInstance().Open(m_page));
  Answer(0, 0, 500);
  SetEngineStreamOpen(true);
  std::atomic<bool> stop{false};
  std::thread core(
      [this, &stop]
      {
        uint32_t seen = 0;
        while (!stop)
        {
          const auto p = CPageWriter::GetInstance().Read();
          if (p && p->start_seq != seen)
          {
            seen = p->start_seq;
            Answer(seen, RawNow() + 50'000'000);
          }
          std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
      });
  ASSERT_TRUE(TimedStart(0, 0, 0, m_start));
  stop = true;
  core.join();
  EXPECT_TRUE(TakeTimedStart());
  EXPECT_FALSE(TakeSelfTimedStart());
}

// A flush between the request and the stream's start: neither arming outlives it
TEST_F(TimedStream, AFlushDisarmsBoth)
{
  ASSERT_TRUE(CPageWriter::GetInstance().Open(m_page));
  Answer(0, 0, 20);
  SetEngineStreamOpen(true);
  EXPECT_FALSE(TimedStart(0, 0, 0, m_start));
  StartsFlushed();
  EXPECT_FALSE(TakeSelfTimedStart());
  EXPECT_FALSE(TakeTimedStart());
}

// The placement goes to the AML codec's placer, which may refuse (a stopped clock); none set:
// refused, and the start corrects the sound as before
TEST_F(TimedStream, ThePlacementGoesToThePlacer)
{
  EXPECT_FALSE(PlaceClock(12.5));
  double moved = 0;
  bool running = true;
  SetClockPlacer(
      [&](double errorMs)
      {
        if (!running)
          return false;
        moved = errorMs;
        return true;
      });
  EXPECT_TRUE(PlaceClock(-37.25));
  EXPECT_EQ(moved, -37.25);
  running = false;
  EXPECT_FALSE(PlaceClock(5.0));
  SetClockPlacer(nullptr);
  EXPECT_FALSE(PlaceClock(5.0));
}

// 29_30: a restart the player asked the engine for (an un-pause, a stream's start) is not asked
// again by the clock's own restart; one it did not ask for is; the clock stopping forgets an
// asking, a new setting of a clock already stopped does not
TEST_F(TimedStream, TheClocksRestartAsksOnlyWhenThePlayerDidNot)
{
  ASSERT_TRUE(CPageWriter::GetInstance().Open(m_page));
  Answer(0, 0, 20);
  SetEngineStreamOpen(true);
  ClockState(false);
  TakeRestartAsked();
  ClockState(true); // a stop
  EXPECT_FALSE(TakeRestartAsked());
  EXPECT_FALSE(TimedUnpause(0, 0, m_start)); // asked, no answer
  ClockState(true); // set again while stopped: no new stop
  EXPECT_TRUE(TakeRestartAsked());
  EXPECT_FALSE(TakeRestartAsked()); // once
  EXPECT_FALSE(TimedStart(0, 0, 0, m_start));
  ClockState(false); // runs: still asked for the next restart
  ClockState(true);  // stops again: forgotten
  EXPECT_FALSE(TakeRestartAsked());
  // nothing asked where no stream is open on the engine's device
  SetEngineStreamOpen(false);
  EXPECT_FALSE(TimedUnpause(0, 0, m_start));
  EXPECT_FALSE(TakeRestartAsked());
  ClockState(false);
}

// 29_30: the clock as the clock itself tells it, on the page at once, with no new generation
TEST_F(TimedStream, TheClocksOwnChangeIsOnThePage)
{
  ASSERT_TRUE(CPageWriter::GetInstance().Open(m_page));
  const auto before = CPageWriter::GetInstance().Read();
  ASSERT_TRUE(before);
  CPageWriter::GetInstance().ClockMoved(12'345'678, 987'654'321, 0.0);
  auto p = CPageWriter::GetInstance().Read();
  EXPECT_EQ(p->clock_us, 12'345'678);
  EXPECT_EQ(p->clock_raw_ns, 987'654'321);
  EXPECT_EQ(p->clock_speed, 0.0);
  EXPECT_EQ(p->gen, before->gen);
  CPageWriter::GetInstance().ClockMoved(12'345'678, 997'654'321, 1.0);
  p = CPageWriter::GetInstance().Read();
  EXPECT_EQ(p->clock_raw_ns, 997'654'321);
  EXPECT_EQ(p->clock_speed, 1.0);
  EXPECT_EQ(p->gen, before->gen);
}

// The saved spot's lead-in: the engine's configured one, on its device only
TEST_F(TimedStream, ALeadInOnTheEnginesDeviceOnly)
{
  Answer(0, 0, 500);
  EXPECT_EQ(ResumeLeadInMs("hdmi:CARD=YSE,DEV=0", m_start), 500);
  EXPECT_FALSE(ResumeLeadInMs("hdmi:CARD=AMLAUGESOUND,DEV=0", m_start));
  Answer(0, 0, 0);
  EXPECT_FALSE(ResumeLeadInMs("hdmi:CARD=YSE,DEV=0", m_start));
  unlink(m_start.c_str());
  EXPECT_FALSE(ResumeLeadInMs("hdmi:CARD=YSE,DEV=0", m_start));
}

// The player asks at the streams' sync, after the translation hold is decided and before the
// clock's discontinuity and the stream players' resync, from the first sample's time and the
// first picture's; it puts the clock on the answer once the caching ends (the clock runs)
TEST(TimedStreamSeam, ThePlayerStartsTheClockOnTheAnswer)
{
  const std::string src = Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  const std::string sync =
      Between(src, "bool translationHold = false;", "m_syncTimer.Set(3000ms);");
  ASSERT_FALSE(sync.empty());
  const size_t asked =
      sync.find("timedIn = m_processInfo->GetTimedStart(start, m_CurrentAudio.firsttime, video);");
  const size_t clock = sync.find("clock = start;");
  const size_t disc = sync.find("m_clock.Discontinuity(clock);");
  const size_t resync = sync.find("CDVDMsg::GENERAL_RESYNC, clock)");
  const size_t done = sync.find("SetCaching(CACHESTATE_DONE);");
  const size_t anchor = sync.find("m_clock.Discontinuity(clock, timedAt);");
  for (size_t at : {asked, clock, disc, resync, done, anchor})
    ASSERT_NE(at, std::string::npos);
  EXPECT_LT(asked, clock);
  EXPECT_LT(clock, disc);
  EXPECT_LT(disc, resync);
  EXPECT_LT(resync, done);
  EXPECT_LT(done, anchor);
  // only at normal speed, on a stream that is not live, the translation hold not taken
  EXPECT_NE(sync.find("if (!translationHold && m_CurrentAudio.syncState == IDVDStreamPlayer::SYNC_WAITSYNC &&"),
            std::string::npos);
  EXPECT_NE(sync.find("m_CurrentAudio.firsttime != DVD_NOPTS_VALUE && !m_pInputStream->IsRealtime()"),
            std::string::npos);
  // the clock starts at the first sample, or at the first picture when it comes first
  EXPECT_NE(sync.find("std::min(m_CurrentAudio.firsttime, video)"), std::string::npos);
  // paused, the un-pause is the start
  EXPECT_NE(sync.find("m_timedStartOnUnpause = true;"), std::string::npos);
}

// After a seek while paused, the un-pause is the stream's timed start
TEST(TimedStreamSeam, TheUnpauseAfterAPausedSeekIsTheStart)
{
  const std::string src = Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  const std::string speed = Between(src, "pMsg->IsType(CDVDMsg::PLAYER_SETSPEED)",
                                    "m_VideoPlayerAudio->SetSpeed(speed);");
  ASSERT_FALSE(speed.empty());
  const size_t pending = speed.find("const bool startPending = std::exchange(m_timedStartOnUnpause, false);");
  const size_t start =
      speed.find("resumeIn = m_processInfo->GetTimedStart(start, m_CurrentAudio.firsttime, video);");
  const size_t resume = speed.find("resumeIn = m_processInfo->GetTimedResume();");
  const size_t anchor =
      speed.find("m_clock.Discontinuity(resumeAt, m_clock.GetAbsoluteClock() + *resumeIn);");
  for (size_t at : {pending, start, resume, anchor})
    ASSERT_NE(at, std::string::npos);
  EXPECT_LT(pending, start);
  EXPECT_LT(start, resume);
  EXPECT_LT(resume, anchor);
}

// The audio player says the first sample it gave the output since its start began; the player
// keeps it with the stream
TEST(TimedStreamSeam, TheFirstSampleIsSaid)
{
  const std::string audio = Read("xbmc/cores/VideoPlayer/VideoPlayerAudio.cpp");
  const size_t from = audio.find("const double givenFrom =");
  const size_t add = audio.find("int framesOutput = m_audioSink.AddPackets(audioframe);", from);
  const size_t kept = audio.find("m_startPts = givenFrom;", add);
  const size_t said = audio.find("msg.firstpts = m_startPts;", kept);
  for (size_t at : {from, add, kept, said})
    ASSERT_NE(at, std::string::npos);
  // every start forgets the last one's
  size_t starts = 0;
  size_t resets = 0;
  for (size_t p = audio.find("m_syncState = IDVDStreamPlayer::SYNC_STARTING;"); p != std::string::npos;
       p = audio.find("m_syncState = IDVDStreamPlayer::SYNC_STARTING;", p + 1))
  {
    ++starts;
    const size_t next = audio.find('\n', audio.find('\n', p) + 1);
    if (audio.substr(p, next - p).find("m_startPts = DVD_NOPTS_VALUE;") != std::string::npos)
      ++resets;
  }
  EXPECT_GT(starts, 0u);
  EXPECT_EQ(resets, starts);
  const std::string player = Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  EXPECT_NE(player.find("m_CurrentAudio.firsttime = msg.firstpts;"), std::string::npos);
}

// ActiveAE's start on the engine's device takes the timed start before its first-sample error:
// no silence ahead of the first sample, none skipped
TEST(TimedStreamSeam, ActiveAETakesNoCorrectionOnATimedStart)
{
  const std::string src = Read("xbmc/cores/AudioEngine/Engines/ActiveAE/ActiveAE.cpp");
  const size_t timed = src.find("if (exactDelay && AMLSyncEngine::TakeTimedStart())");
  const size_t first = src.find("else if (exactDelay && StartError(stream, first))", timed);
  ASSERT_NE(timed, std::string::npos);
  ASSERT_NE(first, std::string::npos);
  const std::string branch = src.substr(timed, first - timed);
  EXPECT_NE(branch.find("stream->m_syncError.Correction(0);"), std::string::npos);
  EXPECT_NE(branch.find("stream->m_syncState = CAESyncInfo::AESyncState::SYNC_ADJUST;"),
            std::string::npos);
}

// The AML codec offers the timed start and the lead-in while it lives
TEST(TimedStreamSeam, TheAmlCodecWiresItUp)
{
  const std::string codec = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/AMLCodec.cpp");
  EXPECT_NE(codec.find("return AMLSyncEngine::TimedStart(grid, period, offset);"), std::string::npos);
  EXPECT_NE(codec.find("m_processInfo.SetTimedStart(nullptr);"), std::string::npos);
  EXPECT_NE(codec.find("m_processInfo.SetResumeLeadIn(nullptr);"), std::string::npos);
}

// A saved spot: the demuxer starts the lead-in earlier, the picture from the spot
TEST(TimedStreamSeam, ASavedSpotStartsItsSoundALeadInAhead)
{
  const std::string src = Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  const std::string prep = Between(src, "const std::chrono::milliseconds leadIn{", "SetCaching(CACHESTATE_FLUSH);");
  ASSERT_FALSE(prep.empty());
  const size_t asked = prep.find("m_processInfo->GetResumeLeadIn().value_or(0)");
  const size_t earlier = prep.find("starttime = std::max(spot - leadIn, 0ms);");
  const size_t seek = prep.find("m_pDemuxer->SeekTime(starttime.count(), true, &startpts)");
  const size_t audio = prep.find("m_CurrentAudio.startpts = startpts;");
  const size_t video = prep.find("m_CurrentVideo.startpts = startpts + DVD_MSEC_TO_TIME((spot - starttime).count());");
  for (size_t at : {asked, earlier, seek, audio, video})
    ASSERT_NE(at, std::string::npos);
  EXPECT_LT(asked, earlier);
  EXPECT_LT(earlier, seek);
  EXPECT_LT(seek, audio);
  EXPECT_LT(audio, video);
}

// 29_25: a buffering hold's end on the engine's device asks the engine (the timed un-pause, on
// the grid) and restarts the clock on its instant; with no answer, on the player's own grid
// instant as before
TEST(TimedStreamSeam, TheBufferingHoldsEndIsTimedByTheEngine)
{
  const std::string codec = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/AMLCodec.cpp");
  const std::string grid = Between(codec, "m_processInfo.SetGridResume(", "});");
  ASSERT_FALSE(grid.empty());
  const size_t asked = grid.find("if (const auto in = AMLSyncEngine::TimedUnpause(grid, period))");
  const size_t at = grid.find("at = AMLSyncEngine::RawNowNs() + std::llround(*in * 1000.0);");
  const size_t own = grid.find("at = AMLSyncEngine::NextGridNs(grid, period, now);");
  const size_t wait = grid.find("const int64_t restart = AMLSyncEngine::WaitForRawNs(at);");
  const size_t said = grid.find("ClockChanged(std::llround(stoppedAt), restart,");
  for (size_t p : {asked, at, own, wait, said})
    ASSERT_NE(p, std::string::npos);
  EXPECT_LT(asked, at);
  EXPECT_LT(at, own);
  EXPECT_LT(own, wait);
  EXPECT_LT(wait, said);
}

// 29_28: with no answer, ActiveAE's start on the engine's device moves the clock by the first
// sample's error (TrueHD's unscaled) and takes no correction; refused, it corrects as before
TEST(TimedStreamSeam, NoAnswerMovesTheClockNotTheSound)
{
  const std::string src = Read("xbmc/cores/AudioEngine/Engines/ActiveAE/ActiveAE.cpp");
  const size_t timed = src.find("if (exactDelay && AMLSyncEngine::TakeTimedStart())");
  const size_t self = src.find("else if (exactDelay && AMLSyncEngine::TakeSelfTimedStart() && "
                               "StartError(stream, first) &&",
                               timed);
  const size_t first = src.find("else if (exactDelay && StartError(stream, first))", timed);
  ASSERT_NE(timed, std::string::npos);
  ASSERT_NE(self, std::string::npos);
  ASSERT_NE(first, std::string::npos);
  EXPECT_LT(timed, self);
  EXPECT_LT(self, first);
  const std::string branch = src.substr(self, first - self);
  EXPECT_NE(branch.find("AMLSyncEngine::PlaceClock(first / stream->m_errorScale)"),
            std::string::npos);
  EXPECT_NE(branch.find("stream->m_syncError.Correction(0);"), std::string::npos);
  EXPECT_NE(branch.find("stream->m_syncState = CAESyncInfo::AESyncState::SYNC_ADJUST;"),
            std::string::npos);
}

// The AML codec moves its clock, read and moved at one instant, only while it runs; the
// player's flush disarms the starts
TEST(TimedStreamSeam, TheAmlCodecPlacesTheClock)
{
  const std::string codec = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/AMLCodec.cpp");
  const std::string placer = Between(codec, "AMLSyncEngine::SetClockPlacer(", "});");
  ASSERT_FALSE(placer.empty());
  // one call of the clock's: checked, read and moved under its lock (ClockHooks runs it)
  EXPECT_NE(placer.find("return clock && clock->MoveRunning(errorMs * DVD_TIME_BASE / 1000.0);"),
            std::string::npos);
  EXPECT_EQ(placer.find("IsPaused"), std::string::npos);
  EXPECT_EQ(placer.find("Discontinuity"), std::string::npos);
  EXPECT_NE(codec.find("AMLSyncEngine::SetClockPlacer(nullptr);"), std::string::npos);
  const std::string ws = Read("xbmc/windowing/amlogic/WinSystemAmlogic.cpp");
  const std::string listener = Between(ws, "CProcessInfo::SetAudioFlushListener(", "});");
  EXPECT_NE(listener.find("AMLSyncEngine::StartsFlushed();"), std::string::npos);
}

// 29_30: the clock asks the platform before a restart of its stopped self, outside its lock,
// and tells every stop, restart and setting after it, outside its lock too; the AML codec
// times the restart as an un-pause unless the player asked already, publishes the clock's own
// state, and clears both with its other hooks
TEST(TimedStreamSeam, EveryRestartOfTheClockIsTimedAndPublished)
{
  const std::string clock = Read("xbmc/cores/VideoPlayer/DVDClock.cpp");
  const std::string setSpeed = Between(clock, "void CDVDClock::SetSpeed(int iSpeed)", "\n}\n");
  ASSERT_FALSE(setSpeed.empty());
  const size_t asked = setSpeed.find("restartIn = AskRestart();");
  const size_t set = setSpeed.find("SetSpeedAt(iSpeed, restartIn);");
  const size_t told = setSpeed.find("Changed();");
  for (size_t at : {asked, set, told})
    ASSERT_NE(at, std::string::npos);
  EXPECT_LT(asked, set);
  EXPECT_LT(set, told);
  EXPECT_EQ(setSpeed.find("m_hookSection"), std::string::npos) << "no hook lock held across it";
  // the hooks are copied out under their lock and called with nothing held
  const std::string ask = Between(clock, "std::optional<double> CDVDClock::AskRestart()", "\n}\n");
  ASSERT_FALSE(ask.empty());
  EXPECT_LT(ask.find("const auto hooks = Hooks();"), ask.find("return hooks->restartTimer();"));
  EXPECT_EQ(ask.find("unique_lock"), std::string::npos);
  const std::string changed = Between(clock, "void CDVDClock::Changed()", "\n}\n");
  ASSERT_FALSE(changed.empty());
  EXPECT_LT(changed.find("const auto hooks = Hooks();"),
            changed.find("std::unique_lock told(m_changeSection);"));
  EXPECT_EQ(changed.find("m_hookSection"), std::string::npos);
  EXPECT_NE(clock.find("m_startClock += current + in - m_pauseClock;"), std::string::npos);
  const std::string disc = Between(clock, "void CDVDClock::Discontinuity(double clock, double absolute)", "\n}\n");
  EXPECT_LT(disc.find("lock.unlock();"), disc.find("Changed();"));
  // a pause stops the clock and marks it paused in one step; an un-pause asks the timer
  // outside the clock's lock, then marks it running and sets its speed in one step
  const std::string pause = Between(clock, "void CDVDClock::Pause(bool pause)", "\nbool CDVDClock::IsPaused");
  ASSERT_FALSE(pause.empty());
  const std::string stop = Between(pause, "SetSpeedAt(DVD_PLAYSPEED_PAUSE, std::nullopt);", "}");
  EXPECT_NE(stop.find("m_paused = true;"), std::string::npos);
  const size_t timer = pause.find("stopped ? AskRestart() : std::nullopt;");
  const size_t relock = pause.find("std::unique_lock lock(m_critSection);", timer);
  const size_t running = pause.find("m_paused = false;", relock);
  const size_t restart = pause.find("SetSpeedAt(m_speedAfterPause, restartIn);", running);
  for (size_t at : {timer, relock, running, restart})
    ASSERT_NE(at, std::string::npos);
  EXPECT_EQ(pause.find("SetSpeed("), std::string::npos);

  const std::string codec = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/AMLCodec.cpp");
  const std::string reg = Between(codec, "m_clock->SetPlatformHooks(\n", "});\n  // and a start");
  ASSERT_FALSE(reg.empty());
  const size_t skip = reg.find("if (AMLSyncEngine::TakeRestartAsked())");
  const size_t timed = reg.find("const auto in = processInfo.GetTimedResume();");
  ASSERT_NE(skip, std::string::npos);
  ASSERT_NE(timed, std::string::npos);
  EXPECT_LT(skip, timed);
  // neither hook holds the codec: a call begun before it goes may end after it
  EXPECT_NE(reg.find("[&processInfo = m_processInfo]() -> std::optional<double>"), std::string::npos);
  EXPECT_EQ(reg.find("[this]"), std::string::npos);
  EXPECT_NE(reg.find("AMLSyncEngine::ClockState(stopped);"), std::string::npos);
  EXPECT_NE(reg.find("ClockMoved("), std::string::npos);
  EXPECT_NE(reg.find("stopped ? 0.0 : clock->GetClockSpeed()"), std::string::npos);
  EXPECT_NE(codec.find("m_clock->SetPlatformHooks(nullptr, nullptr);"), std::string::npos);
  EXPECT_NE(codec.find("speed == DVD_PLAYSPEED_PAUSE || clock->IsPaused() ? 0.0 : clock->GetClockSpeed());"),
            std::string::npos);
}

// 29_31: a paused film's stream goes back on its time only for a reopen the caps watcher asked
// for (EngineCapsReopen), never at a sink open of any other cause (an idle sink reopened, a GUI
// sound), and with no seek announcement
TEST(TimedStreamSeam, OnlyACapsReopenPutsAPausedFilmBackOnItsTime)
{
  const std::string ws = Read("xbmc/windowing/amlogic/WinSystemAmlogic.cpp");
  EXPECT_EQ(ws.find("SetSinkOpenListener"), std::string::npos);
  EXPECT_EQ(ws.find("TMSG_MEDIA_SEEK_TIME"), std::string::npos);
  SetEngineStreamOpen(true);
  EXPECT_TRUE(EngineStreamOpen());
  SetEngineStreamOpen(false);
  EXPECT_FALSE(EngineStreamOpen());
  // the un-pause after a seek while paused is the stream's timed start
  const std::string player = Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  EXPECT_NE(player.find("m_timedStartOnUnpause = true;"), std::string::npos);
}

/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// A buffering hold mid-film ends on the display's grid (29_23): CVideoPlayer::SetCaching, extracted
// unchanged from the patched tree (videoplayer_caching_sections.py), driven through the source
// underrun hold's states (FULL, INIT, PLAY) against a stand-in clock and platform; the grid instant
// and the wait for it are AMLSyncEngine's own.
//
// The picture can only move by whole refreshes. A clock that starts again off the display's grid
// moves every frame after it against the clock by the hold's length modulo the refresh: on the
// box (2160p23.976, the renderer route), seven holds of 554 to 1663 ms moved the picture's
// residual by +17.1, -9.9, +13.4, -6.2, -12.5, +5.1 and +11.1 ms, each within 0.75 ms of the
// hold's length taken to the nearest whole refresh, while the sound restarted with the clock.

#include "cores/VideoPlayer/Interface/TimingConstants.h"
#include "utils/AMLSyncEngine.h"
#include "utils/log.h"

#include <chrono>
#include <ctime>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

using namespace std::chrono_literals;

namespace
{
// The refresh period at 23.976 Hz in ns, as the AML codec rounds it (llround(1e9 / rate)), and in
// DVD time (us).
constexpr int64_t PERIOD_NS = 41'708'333;
constexpr double PERIOD = PERIOD_NS / 1000.0;

// The test's time, in DVD time on the absolute clock.
double g_now = 0.0;

// CDVDClock as SetCaching drives it: a frozen value at a speed of 0, else the value it
// reads at the absolute instant `start`.
class Clock
{
public:
  double GetClock() const { return m_speed ? m_value + (g_now - m_start) : m_value; }
  double GetAbsoluteClock() const { return g_now; }
  void SetSpeed(int speed)
  {
    m_value = GetClock();
    m_start = g_now;
    m_speed = speed;
  }
  void SetSpeedAdjust(double) {}
  void Discontinuity(double clock, double absolute)
  {
    m_value = clock;
    m_start = absolute;
  }
  // When the clock reads `value`: what every frame's due time is taken from.
  double When(double value) const { return m_start + (value - m_value); }
  int m_speed = DVD_PLAYSPEED_NORMAL;

private:
  double m_value = 0.0;
  double m_start = 0.0;
};

// The platform (the AML codec, 29_23): asked right before the restart, it holds the player until
// the first grid instant at or after now, AMLSyncEngine::NextGridNs on the grid the stop left (the
// picture at phase 0 for the clock reading where it stopped). It has no answer when the genlock has
// no phase. The engine's timed start (29_15's lead-in) is counted: a buffering hold never asks it.
struct Platform
{
  bool answers = true;
  int asked = 0;
  int leadIn = 0;
  double stopAt = 0.0;
  double waited = 0.0;
  void WaitForGridResume()
  {
    ++asked;
    if (!answers)
      return;
    const int64_t now = std::llround(g_now * 1000.0);
    const int64_t at = AMLSyncEngine::NextGridNs(std::llround(stopAt * 1000.0), PERIOD_NS, now);
    waited = (at - now) / 1000.0;
    g_now = at / 1000.0;
  }
  std::optional<double> GetTimedResume()
  {
    ++leadIn;
    return std::nullopt;
  }
};

struct StreamPlayer
{
  int speed = DVD_PLAYSPEED_NORMAL;
  void SetSpeed(int s) { speed = s; }
};

struct Timer
{
  void Set(std::chrono::milliseconds) {}
};

struct CacheInfo
{
  bool valid = true;
};

constexpr auto SRC_UNDERRUN_COOLDOWN = 5000ms;

struct CurrentStream
{
  double starttime = DVD_NOPTS_VALUE;
};

// The player, as far as SetCaching uses it.
class Player
{
public:
#include "Caching_enum.inc"

  void SetCaching(ECacheState state);

  bool HoldForDisplayChange() { return false; }
  bool HoldForSubtitleTranslation() { return false; }
  CacheInfo GetCachingTimes() { return {}; }

  ECacheState m_caching = CACHESTATE_DONE;
  int m_playSpeed = DVD_PLAYSPEED_NORMAL;
  int m_streamPlayerSpeed = DVD_PLAYSPEED_NORMAL;
  bool m_srcUnderrunHold = false;
  bool m_srcUnderrunResuming = false;
  bool m_cachingStoppedClock = false;
  Timer m_srcUnderrunCooldown;
  Timer m_cachingTimer;
  Clock m_clock;
  CurrentStream m_CurrentVideo;
  StreamPlayer audio;
  StreamPlayer video;
  StreamPlayer* m_VideoPlayerAudio = &audio;
  StreamPlayer* m_VideoPlayerVideo = &video;
  Platform platform;
  Platform* m_processInfo = &platform;
};

#include "Caching_set_caching.inc"

// The picture's residual against the clock moves by the frames' due times' shift, taken to the
// nearest whole refresh (the presentation keeps whole refreshes only): what is left over.
double PictureMoves(double dueShift)
{
  return -std::remainder(dueShift, PERIOD);
}

struct Hold
{
  double dueShift; // how far every frame's due time moved
  int asked;
  double waited; // the restart held back, us
};

// A source underrun hold of `length` mid-film, as HandlePlaySpeed takes it: in on FULL, out
// through INIT to PLAY once the cache is back.
Hold RunHold(Player& p, double length)
{
  const double frame = p.m_clock.GetClock() + DVD_SEC_TO_TIME(1);
  const double dueBefore = p.m_clock.When(frame);
  const int asked = p.platform.asked;

  p.m_srcUnderrunHold = true;
  p.platform.stopAt = g_now;
  p.SetCaching(Player::CACHESTATE_FULL);
  EXPECT_EQ(p.m_clock.m_speed, DVD_PLAYSPEED_PAUSE);
  g_now += length;
  p.SetCaching(Player::CACHESTATE_INIT);
  const double resumed = g_now;
  const double stoppedAt = p.m_clock.GetClock();
  p.SetCaching(Player::CACHESTATE_PLAY);
  // the clock reads where it stopped at the instant the restart was held to
  EXPECT_NEAR(p.m_clock.When(stoppedAt), g_now, 1e-6);
  EXPECT_GE(g_now, resumed);
  p.SetCaching(Player::CACHESTATE_DONE);
  EXPECT_EQ(p.m_clock.m_speed, DVD_PLAYSPEED_NORMAL);
  EXPECT_EQ(p.audio.speed, DVD_PLAYSPEED_NORMAL);
  EXPECT_EQ(p.video.speed, DVD_PLAYSPEED_NORMAL);
  return {p.m_clock.When(frame) - dueBefore, p.platform.asked - asked, p.platform.waited};
}

} // namespace

// The seven holds measured on the box, one after the other in one film: the picture keeps its
// residual across each (to the nanoseconds of the period's rounding), the restart held back by
// less than one refresh, nothing played again.
TEST(CachingResume, aHoldMidFilmKeepsThePicturesPhase)
{
  Player p;
  g_now = DVD_SEC_TO_TIME(1000) + 12345.6;
  const std::vector<double> holdsMs{1108.920, 1552.855, 695.640, 756.225, 554.468, 1662.915, 907.154};
  for (double ms : holdsMs)
  {
    const Hold h = RunHold(p, DVD_MSEC_TO_TIME(ms));
    EXPECT_EQ(h.asked, 1) << ms << " ms";
    EXPECT_GE(h.waited, 0.0) << ms << " ms";
    EXPECT_LT(h.waited, PERIOD) << ms << " ms";
    EXPECT_NEAR(PictureMoves(h.dueShift), 0.0, 1e-3)
        << ms << " ms: the picture moved " << PictureMoves(h.dueShift) / 1000.0 << " ms";
    g_now += DVD_SEC_TO_TIME(10);
  }
  EXPECT_EQ(p.platform.leadIn, 0);
}

// What a restart off the grid does, the model the test above holds the player to: the first
// hold on the box restarted 1108.920 ms after the stop and the picture moved +17.2 ms (+17.1
// measured).
TEST(CachingResume, aRestartOffTheGridMovesThePictureByTheRemainder)
{
  EXPECT_NEAR(PictureMoves(DVD_MSEC_TO_TIME(1108.920)) / 1000.0, 17.205, 0.001);
  EXPECT_NEAR(PictureMoves(DVD_MSEC_TO_TIME(1552.855)) / 1000.0, -9.647, 0.001);
}

// Without an answer (no genlock phase: no frame presented yet, no display rate) the clock starts
// at once, as before.
TEST(CachingResume, noAnswerStartsTheClockAtOnce)
{
  Player p;
  p.platform.answers = false;
  g_now = DVD_SEC_TO_TIME(50);
  const double stoppedAt = p.m_clock.GetClock();
  p.platform.stopAt = g_now;
  p.SetCaching(Player::CACHESTATE_FULL);
  g_now += DVD_MSEC_TO_TIME(700);
  p.SetCaching(Player::CACHESTATE_INIT);
  p.SetCaching(Player::CACHESTATE_PLAY);
  EXPECT_EQ(p.platform.asked, 1);
  EXPECT_EQ(p.platform.leadIn, 0);
  EXPECT_EQ(p.m_clock.m_speed, DVD_PLAYSPEED_NORMAL);
  EXPECT_DOUBLE_EQ(p.m_clock.When(stoppedAt), g_now);
}

// The grid instant: the first at or after now, whichever side of now the grid's origin lies, and
// now itself when it is one.
TEST(CachingResume, theNextGridInstant)
{
  using AMLSyncEngine::NextGridNs;
  EXPECT_EQ(NextGridNs(1'000, 100, 1'000), 1'000);
  EXPECT_EQ(NextGridNs(1'000, 100, 1'001), 1'100);
  EXPECT_EQ(NextGridNs(1'000, 100, 1'250), 1'300);
  EXPECT_EQ(NextGridNs(1'000, 100, 950), 1'000);
  EXPECT_EQ(NextGridNs(1'000, 100, 750), 800);
  EXPECT_EQ(NextGridNs(1'000, 100, 800), 800);
  for (int64_t now : {int64_t{0}, int64_t{123'456'789}, int64_t{-987'654'321}})
  {
    const int64_t at = NextGridNs(17, PERIOD_NS, now);
    EXPECT_GE(at, now);
    EXPECT_LT(at - now, PERIOD_NS);
    EXPECT_EQ((at - 17) % PERIOD_NS, 0);
  }
}

// The wait sleeps to a millisecond before the instant, reads the raw clock the rest of the way,
// and says when it got there; one shorter than the last stretch is read only.
TEST(CachingResume, theWaitEndsOnTheInstant)
{
  for (int64_t ahead : {int64_t{-1'000'000}, int64_t{0}, int64_t{500'000}, int64_t{2'000'000}})
  {
    const int64_t at = AMLSyncEngine::RawNowNs() + ahead;
    const int64_t done = AMLSyncEngine::WaitForRawNs(at);
    EXPECT_GE(done, at) << ahead;
    EXPECT_GE(AMLSyncEngine::RawNowNs(), done) << ahead;
  }
}

// A whole refresh's wait is slept, not spun: the thread's CPU time over it is the last
// millisecond's read and the wake, a small part of the refresh.
TEST(CachingResume, aRefreshLongWaitIsSlept)
{
  const auto cpu = []
  {
    struct timespec ts{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1'000'000'000 + ts.tv_nsec;
  };
  const int64_t at = AMLSyncEngine::RawNowNs() + PERIOD_NS;
  const int64_t before = cpu();
  const int64_t done = AMLSyncEngine::WaitForRawNs(at);
  const int64_t used = cpu() - before;
  EXPECT_GE(done, at);
  EXPECT_LT(used, PERIOD_NS / 2) << used / 1e6 << " ms of CPU over a " << PERIOD_NS / 1e6
                                 << " ms wait";
}

// A seek during the hold flushes: the seek's sync sets the clock, nothing is asked.
TEST(CachingResume, aFlushDuringTheHoldIsNoResume)
{
  Player p;
  g_now = DVD_SEC_TO_TIME(50);
  p.m_srcUnderrunHold = true;
  p.SetCaching(Player::CACHESTATE_FULL);
  g_now += DVD_MSEC_TO_TIME(300);
  p.SetCaching(Player::CACHESTATE_FLUSH);
  EXPECT_EQ(p.m_caching, Player::CACHESTATE_INIT);
  p.SetCaching(Player::CACHESTATE_PLAY);
  EXPECT_EQ(p.platform.asked, 0);
  EXPECT_EQ(p.platform.leadIn, 0);
}

// A start (or a seek's start) waits in INIT with the clock set by its sync: no resume.
TEST(CachingResume, aStartIsNoResume)
{
  Player p;
  g_now = DVD_SEC_TO_TIME(50);
  p.SetCaching(Player::CACHESTATE_INIT);
  g_now += DVD_MSEC_TO_TIME(300);
  p.SetCaching(Player::CACHESTATE_PLAY);
  p.SetCaching(Player::CACHESTATE_DONE);
  EXPECT_EQ(p.platform.asked, 0);
}

// The film ending or a stream closing during the hold go straight to DONE: no resume, and the
// next start is none either.
TEST(CachingResume, theEndDuringTheHoldIsNoResume)
{
  Player p;
  g_now = DVD_SEC_TO_TIME(50);
  p.SetCaching(Player::CACHESTATE_FULL);
  g_now += DVD_MSEC_TO_TIME(300);
  p.SetCaching(Player::CACHESTATE_DONE);
  p.SetCaching(Player::CACHESTATE_INIT);
  p.SetCaching(Player::CACHESTATE_PLAY);
  EXPECT_EQ(p.platform.asked, 0);
}

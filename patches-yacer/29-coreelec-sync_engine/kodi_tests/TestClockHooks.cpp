/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The player's clock with a platform's change listener installed (29_30), and the one-step move
// of a running clock the AML codec places a start with (29_28). DVDClock.cpp itself, copied by
// CMakeLists.txt beside a stand-in reference clock (VideoReferenceClockStandIn.h) and included
// here; the host counter is the test's.
//
// The listener reads the clock (IsPaused, GetClock, GetClockSpeed: the clock's lock) and is told
// one call at a time (the clock's m_changeSection). Told with the clock's lock held - ErrorAdjust
// holds it around its Discontinuity - the two locks are taken in opposite orders by two threads:
// the audio player's ErrorAdjust against any other change of the clock deadlocks the player.

#include "VideoReferenceClock.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <mutex>
#include <thread>

#include <gtest/gtest.h>

namespace
{
std::atomic<int64_t> hostNow{1'000'000'000};
}

int64_t CurrentHostCounter()
{
  return hostNow.load();
}

int64_t CurrentHostFrequency()
{
  return 1'000'000; // one tick a microsecond: the clock's own unit
}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "DVDClock.cpp"
#pragma GCC diagnostic pop

namespace
{
using namespace std::chrono_literals;

// Whether the calling thread holds the clock's lock, seen from outside: another thread reads the
// clock, and cannot while this one holds it.
bool LockHeldHere(CDVDClock& clock)
{
  auto reader = std::async(std::launch::async, [&clock] { return clock.IsPaused(); });
  const bool held = reader.wait_for(1s) != std::future_status::ready;
  // the reader finishes once the caller lets the lock go; the future's destructor waits for it
  std::thread([r = std::move(reader)]() mutable { r.wait(); }).detach();
  return held;
}

// The AML codec's listener (29_30), as far as the clock goes: its state read through its own
// calls, which take its lock.
void ReadLikeThePage(CDVDClock& clock)
{
  const bool stopped = clock.IsPaused();
  (void)clock.GetClock();
  (void)(stopped ? 0.0 : clock.GetClockSpeed());
}

class ClockHooks : public ::testing::Test
{
protected:
  void TearDown() override { CVideoReferenceClock::OnRead() = nullptr; }
};
} // namespace

// ErrorAdjust moves the clock with its lock held: the listener is told after it is let go, on
// the same thread, once.
TEST_F(ClockHooks, AnErrorAdjustTellsTheListenerWithTheLockLetGo)
{
  CDVDClock clock;
  clock.Discontinuity(0);
  int told = 0;
  bool heldWhenTold = false;
  clock.SetPlatformHooks(nullptr,
                         [&]
                         {
                           ++told;
                           heldWhenTold |= LockHeldHere(clock);
                         });
  EXPECT_NE(clock.ErrorAdjust(DVD_MSEC_TO_TIME(200), "test"), 0.0);
  EXPECT_EQ(told, 1);
  EXPECT_FALSE(heldWhenTold);
}

// Every change the clock tells, made by any of its calls: none is told with the lock held.
TEST_F(ClockHooks, NoChangeIsToldWithTheLockHeld)
{
  CDVDClock clock;
  clock.Discontinuity(0);
  int told = 0;
  int heldWhenTold = 0;
  clock.SetPlatformHooks(nullptr,
                         [&]
                         {
                           ++told;
                           heldWhenTold += LockHeldHere(clock);
                         });
  clock.SetSpeed(DVD_PLAYSPEED_NORMAL);
  clock.Discontinuity(DVD_MSEC_TO_TIME(1000));
  clock.ErrorAdjust(DVD_MSEC_TO_TIME(300), "test");
  EXPECT_TRUE(clock.MoveRunning(DVD_MSEC_TO_TIME(5)));
  clock.Pause(true);
  clock.Pause(false);
  clock.SetSpeed(DVD_PLAYSPEED_PAUSE);
  clock.SetSpeed(DVD_PLAYSPEED_NORMAL);
  EXPECT_EQ(told, 8);
  EXPECT_EQ(heldWhenTold, 0);
}

// Two threads, as on the box: the audio player's ErrorAdjust against the player's own restarts
// and settings of the clock, the listener reading the clock each time. Both finish.
TEST_F(ClockHooks, ErrorAdjustAgainstOtherChangesNeverDeadlocks)
{
  CDVDClock clock;
  clock.Discontinuity(0);
  std::atomic<int> told{0};
  clock.SetPlatformHooks(nullptr,
                         [&]
                         {
                           ++told;
                           std::this_thread::yield();
                           ReadLikeThePage(clock);
                         });

  constexpr auto kRun = 3s;
  std::mutex doneLock;
  std::condition_variable doneWake;
  int done = 0;
  const auto finish = [&]
  {
    std::unique_lock lock(doneLock);
    ++done;
    doneWake.notify_all();
  };
  const auto until = std::chrono::steady_clock::now() + kRun;
  std::thread audio(
      [&]
      {
        while (std::chrono::steady_clock::now() < until)
          clock.ErrorAdjust(DVD_MSEC_TO_TIME(150), "test");
        finish();
      });
  std::thread player(
      [&]
      {
        for (int i = 0; std::chrono::steady_clock::now() < until; ++i)
        {
          if (i % 2)
            clock.SetSpeed(DVD_PLAYSPEED_NORMAL);
          else
            clock.Discontinuity(DVD_MSEC_TO_TIME(i));
        }
        finish();
      });

  std::unique_lock lock(doneLock);
  if (!doneWake.wait_for(lock, kRun + 10s, [&] { return done == 2; }))
  {
    // The threads are stuck on the clock's two locks: nothing can join them. Say so and end the
    // binary here, failed, rather than wait for the suite's timeout.
    std::fprintf(stderr, "ClockHooks: ErrorAdjust and another change of the clock deadlocked "
                         "(%d changes told before)\n",
                 told.load());
    std::fflush(stderr);
    std::_Exit(1);
  }
  lock.unlock();
  audio.join();
  player.join();
  EXPECT_GT(told.load(), 0);
}

// The move of a running clock: read and moved at one instant, by exactly what was asked.
TEST_F(ClockHooks, MoveRunningMovesTheRunningClockByWhatIsAsked)
{
  CDVDClock clock;
  clock.Discontinuity(DVD_MSEC_TO_TIME(5000));
  clock.SetSpeed(DVD_PLAYSPEED_NORMAL);
  const double before = clock.GetClock();
  EXPECT_TRUE(clock.MoveRunning(DVD_MSEC_TO_TIME(37)));
  EXPECT_DOUBLE_EQ(clock.GetClock(), before + DVD_MSEC_TO_TIME(37));
  hostNow += 1000;
  EXPECT_DOUBLE_EQ(clock.GetClock(), before + DVD_MSEC_TO_TIME(38));
}

// A stopped clock is not moved: it reads what it read.
TEST_F(ClockHooks, MoveRunningLeavesAStoppedClock)
{
  CDVDClock clock;
  clock.Discontinuity(DVD_MSEC_TO_TIME(5000));
  clock.SetSpeed(DVD_PLAYSPEED_PAUSE);
  const double stopped = clock.GetClock();
  EXPECT_FALSE(clock.MoveRunning(DVD_MSEC_TO_TIME(37)));
  EXPECT_DOUBLE_EQ(clock.GetClock(), stopped);
}

// A stop from another thread while the move reads the clock waits for the move: it lands before
// the check or after the move, never between them (the move would then set a stopped clock).
TEST_F(ClockHooks, AStopFromAnotherThreadWaitsForTheMove)
{
  CDVDClock clock;
  clock.Discontinuity(DVD_MSEC_TO_TIME(5000));
  clock.SetSpeed(DVD_PLAYSPEED_NORMAL);
  const double before = clock.GetClock();

  std::future<void> stopped;
  thread_local bool moving = false;
  CVideoReferenceClock::OnRead() = [&]
  {
    if (!moving || stopped.valid())
      return;
    // inside the move's read of the clock: another thread stops it, and is given time to
    stopped = std::async(std::launch::async, [&] { clock.SetSpeed(DVD_PLAYSPEED_PAUSE); });
    EXPECT_EQ(stopped.wait_for(300ms), std::future_status::timeout)
        << "the clock was stopped between the move's check and its move";
  };
  moving = true;
  EXPECT_TRUE(clock.MoveRunning(DVD_MSEC_TO_TIME(20)));
  moving = false;
  ASSERT_TRUE(stopped.valid());
  stopped.wait();
  EXPECT_TRUE(clock.IsPaused());
  EXPECT_DOUBLE_EQ(clock.GetClock(), before + DVD_MSEC_TO_TIME(20));
}

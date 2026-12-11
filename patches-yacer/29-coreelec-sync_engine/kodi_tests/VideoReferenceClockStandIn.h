/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Stands in for xbmc/cores/VideoPlayer/VideoReferenceClock.h beside the copy of DVDClock.cpp
// TestClockHooks compiles (CMakeLists.txt copies it there under that name): the real reference
// clock is a thread on the window system's vblanks. This one reads the host counter the test
// defines, and lets a test run code from inside a read of it - that is, from inside the clock's
// own calls, with whatever lock they hold.

#pragma once

#include <cstdint>
#include <functional>

int64_t CurrentHostCounter();

class CVideoReferenceClock
{
public:
  explicit CVideoReferenceClock(bool = false) {}

  int64_t GetTime(bool = true)
  {
    if (OnRead())
      OnRead()();
    return CurrentHostCounter();
  }
  void SetSpeed(double) {}
  double GetSpeed() { return 1.0; }
  double GetRefreshRate(double* interval = nullptr)
  {
    if (interval)
      *interval = 0;
    return -1;
  }
  bool GetClockInfo(int&, double&, double&) const { return false; }

  //! run at each read of the time, on the reading thread (empty: nothing)
  static std::function<void()>& OnRead()
  {
    static std::function<void()> onRead;
    return onRead;
  }
};

/*
 *  Copyright (C) 2026 Team CoreELEC
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// AMLLatency's picture timing from the driver's own stamp
// (cores/VideoPlayer/DVDCodecs/Video/AMLPicProbe.h).

#include "cores/VideoPlayer/DVDCodecs/Video/AMLPicProbe.h"

#include <gtest/gtest.h>

using namespace AMLPicProbe;

TEST(AMLPicProbe, ParsesTheDriversLineWithAndWithoutHow)
{
  auto l = Parse("21110 622786526621 2203470 21110 0 1 r\n");
  ASSERT_TRUE(l);
  EXPECT_EQ(l->real, 21110u);
  EXPECT_EQ(l->ns, 622786526621ull);
  EXPECT_EQ(l->pts, 2203470u);
  EXPECT_EQ(l->n, 1u);
  EXPECT_EQ(l->how, 'r');
  // build 12's six fields
  l = Parse("3736 68748140057 2469960 700 1 4\n");
  ASSERT_TRUE(l);
  EXPECT_EQ(l->k, 1u);
  EXPECT_EQ(l->n, 4u);
  EXPECT_EQ(l->how, '?');
  EXPECT_FALSE(Parse("off\n"));
  EXPECT_FALSE(Parse(""));
}

TEST(AMLPicProbe, A2DFrameStartsOnItsFirstLine)
{
  FirstShow f;
  EXPECT_TRUE(f.Feed({1, 0, 9000, 1, 0, 1, 'r'}));
  EXPECT_FALSE(f.Feed({2, 0, 9000, 2, 0, 1, 'r'})); // held
  EXPECT_TRUE(f.Feed({3, 0, 12754, 3, 0, 1, 'r'}));
  EXPECT_FALSE(f.Feed({4, 0, 0, 4, 0, 1, 'r'})); // nothing on screen
  EXPECT_TRUE(f.Feed({5, 0, 12754, 5, 0, 1, 'r'})); // back: a new start
}

TEST(AMLPicProbe, EmulatingAFrameStartsOnlyOnAGroupsFirstVsync)
{
  FirstShow f;
  // a change reported mid-group is not a start: the frame shows from k = 0
  EXPECT_FALSE(f.Feed({1, 0, 9000, 7, 2, 4, 'r'}));
  EXPECT_FALSE(f.Feed({2, 0, 9000, 7, 3, 4, 'r'}));
  EXPECT_TRUE(f.Feed({3, 0, 9000, 8, 0, 4, 'r'}));
  EXPECT_FALSE(f.Feed({4, 0, 9000, 8, 1, 4, 'r'}));
  EXPECT_TRUE(f.Feed({7, 0, 12754, 9, 0, 4, 'r'}));
}

TEST(AMLPicProbe, PtsUnwrapsToThePeriodNearestTheClock)
{
  EXPECT_NEAR(PtsUs(90000, 1000000.0), 1000000.0, 0.01);
  constexpr double wrapUs = 4294967296.0 * 1000000.0 / 90000.0;
  // 13 hours in: the counter has wrapped once
  EXPECT_NEAR(PtsUs(90000, wrapUs + 1000000.0), wrapUs + 1000000.0, 0.01);
}

TEST(AMLPicProbe, TheClockAtThePictureRunsBackBySpeed)
{
  // clock 100 s now, the picture 10 ms ago on the raw clock
  auto at = ClockAt(100000000.0, 1.0, 5000000.0, 4990000.0, 0.0, 83400.0, 41700.0);
  ASSERT_TRUE(at);
  EXPECT_NEAR(*at, 99990000.0, 0.01);
  // a clock running 1 ppm fast
  at = ClockAt(100000000.0, 1.000001, 5000000.0, 4990000.0, 0.0, 83400.0, 41700.0);
  ASSERT_TRUE(at);
  EXPECT_NEAR(*at, 99990000.0 - 0.01, 0.001);
}

TEST(AMLPicProbe, NoSampleAcrossADiscontinuityOrAStoppedClock)
{
  // the picture came before the last seek, pause or step
  EXPECT_FALSE(ClockAt(100000000.0, 1.0, 5000000.0, 4990000.0, 4995000.0, 83400.0, 41700.0));
  // paused
  EXPECT_FALSE(ClockAt(100000000.0, 0.0, 5000000.0, 4990000.0, 0.0, 83400.0, 41700.0));
  // stale: older than two periods
  EXPECT_FALSE(ClockAt(100000000.0, 1.0, 5000000.0, 4900000.0, 0.0, 83400.0, 41700.0));
  // further ahead than a refresh: no picture of this vsync
  EXPECT_FALSE(ClockAt(100000000.0, 1.0, 5000000.0, 5041800.0, 0.0, 83400.0, 41700.0));
}

TEST(AMLPicProbe, AFirstLineStillToComeIsTakenTheClockCarriedForward)
{
  // read 1.5 ms after the vsync of a 1080p24 picture whose first active line
  // leaves the encoder after the vertical blanking: 250 us still to come
  const auto at = ClockAt(100000000.0, 1.0, 5000000.0, 5000250.0, 0.0, 83400.0, 41700.0);
  ASSERT_TRUE(at);
  EXPECT_NEAR(*at, 100000250.0, 0.01);
  // a clock running 1 ppm fast
  const auto fast = ClockAt(100000000.0, 1.000001, 5000000.0, 5000250.0, 0.0, 83400.0, 41700.0);
  ASSERT_TRUE(fast);
  EXPECT_NEAR(*fast, 100000250.0 + 0.00025, 0.0001);
}

TEST(AMLPicProbe, TheAlignmentIsLateWhenPositive)
{
  // due at 1.000 s (90000 ticks), first on screen when the clock read 1.0016 s
  EXPECT_NEAR(Alignment(1001600.0, 90000), 1600.0, 0.01);
  // 40 ms early
  EXPECT_NEAR(Alignment(960000.0, 90000), -40000.0, 0.01);
}

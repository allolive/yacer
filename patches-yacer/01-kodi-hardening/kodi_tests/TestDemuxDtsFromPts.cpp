/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// A video DTS that is only the PTS copied by a PES without a DTS, replaced by
// the stream's own run (DVDDemuxers/DemuxDtsFromPts.h).

#include "cores/VideoPlayer/DVDDemuxers/DemuxDtsFromPts.h"

#include <cmath>
#include <vector>

#include <gtest/gtest.h>

namespace
{
struct Ts
{
  double dts;
  double pts;
};

double Us(double seconds)
{
  return seconds * DVD_TIME_BASE;
}

const double frame = Us(0.04);

// A broadcast recording's video, as FFmpeg demuxes it, in seconds: DTS about
// 1.7 s behind PTS, and DTS = PTS where the PES carried a PTS only.
const std::vector<Ts> broadcast = {
    {1724.991111, 1727.040000},
    {1725.031111, 1726.880000},
    {1725.071111, 1726.800000},
    {1726.760000, 1726.760000},
    {1725.151111, 1726.840000},
    {1725.191111, 1726.960000},
    {1725.231111, 1726.920000},
    {1725.271111, 1727.000000},
    {1725.311111, 1727.360000},
    {1725.351111, 1727.200000},
    {1725.391111, 1727.120000},
    {1727.080000, 1727.080000},
    {1725.471111, 1727.160000},
    {1725.511111, 1727.280000},
    {1725.551111, 1727.240000},
    {1725.591111, 1727.320000},
    {1725.631111, 1727.680000},
    {1725.671111, 1727.520000},
    {1725.711111, 1727.440000},
    {1727.400000, 1727.400000},
    {1725.791111, 1727.480000},
    {1725.831111, 1727.600000},
    {1725.871111, 1727.560000},
    {1725.911111, 1727.640000},
    {1725.951111, 1728.000000},
    {1725.991111, 1727.840000},
    {1726.031111, 1727.760000},
    {1727.720000, 1727.720000},
    {1726.111111, 1727.800000},
    {1726.151111, 1727.920000},
    {1726.191111, 1727.880000},
    {1726.231111, 1727.960000},
    {1726.271111, 1728.320000},
    {1726.311111, 1728.160000},
    {1726.351111, 1728.080000},
    {1728.040000, 1728.040000},
    {1726.431111, 1728.120000},
    {1726.471111, 1728.240000},
    {1726.511111, 1728.200000},
    {1726.551111, 1728.280000},
    {1726.591111, 1728.640000},
    {1726.631111, 1728.480000},
    {1726.671111, 1728.400000},
    {1728.360000, 1728.360000},
    {1726.751111, 1728.440000},
    {1726.791111, 1728.560000},
    {1726.831111, 1728.520000},
    {1726.871111, 1728.600000}};
} // namespace

TEST(DemuxDtsFromPts, APtsCopiedIntoTheDtsIsReplacedByTheStreamsOwnRun)
{
  CDemuxDtsFromPts guard;
  double last = DVD_NOPTS_VALUE;
  int replaced = 0;
  for (const Ts& ts : broadcast)
  {
    const double dts = guard.Filter(Us(ts.dts), Us(ts.pts), frame);
    if (ts.dts == ts.pts && last != DVD_NOPTS_VALUE)
    {
      // the DTS the PES left out: one frame on from the last
      EXPECT_NEAR(dts, last + frame, 1.0) << ts.pts;
      ++replaced;
    }
    else
    {
      EXPECT_EQ(dts, Us(ts.dts)) << ts.pts;
    }
    // the stream's DTS run on, one frame at a time, never back
    if (last != DVD_NOPTS_VALUE)
    {
      EXPECT_NEAR(dts - last, frame, 1.0) << ts.pts;
    }
    last = dts;
  }
  EXPECT_GT(replaced, 5);
}

TEST(DemuxDtsFromPts, WithoutADurationTheLastStepIsUsed)
{
  CDemuxDtsFromPts guard;
  EXPECT_EQ(guard.Filter(Us(100.00), Us(101.70), 0.0), Us(100.00));
  EXPECT_EQ(guard.Filter(Us(100.04), Us(101.80), 0.0), Us(100.04));
  EXPECT_NEAR(guard.Filter(Us(101.74), Us(101.74), 0.0), Us(100.08), 1.0);
  EXPECT_EQ(guard.Filter(Us(100.12), Us(101.86), 0.0), Us(100.12));
}

TEST(DemuxDtsFromPts, AStreamWithASmallDecodeDelayKeepsEveryDts)
{
  // B-frames carry DTS = PTS where the decode delay is a frame or two
  CDemuxDtsFromPts guard;
  const std::vector<Ts> normal = {{10.00, 10.08}, {10.04, 10.04}, {10.08, 10.16}, {10.12, 10.12}};
  for (const Ts& ts : normal)
    EXPECT_EQ(guard.Filter(Us(ts.dts), Us(ts.pts), frame), Us(ts.dts));
}

TEST(DemuxDtsFromPts, ARealDiscontinuityStillComesThrough)
{
  CDemuxDtsFromPts guard;
  EXPECT_EQ(guard.Filter(Us(100.00), Us(101.70), frame), Us(100.00));
  EXPECT_EQ(guard.Filter(Us(100.04), Us(101.74), frame), Us(100.04));
  // a jump of an hour, its first packet with a PTS only
  EXPECT_EQ(guard.Filter(Us(3700.0), Us(3700.0), frame), Us(3700.0));
}

TEST(DemuxDtsFromPts, AStreamWhoseDelayGoesAwayComesBackWithinASecond)
{
  CDemuxDtsFromPts guard;
  double dts = 200.0;
  for (int i = 0; i < 10; ++i, dts += 0.04)
    guard.Filter(Us(dts), Us(dts + 1.7), frame);
  // from here every packet has DTS = PTS, the stream's delay gone
  double pts = dts + 1.7;
  int kept = 0;
  for (int i = 0; i < 50; ++i, pts += 0.04)
  {
    if (guard.Filter(Us(pts), Us(pts), frame) == Us(pts))
      ++kept;
  }
  // replaced while the DTS it gives keeps up; kept once the jump outgrows
  // the delay by a second, and from then on
  EXPECT_GE(kept, 1);
  EXPECT_EQ(guard.Filter(Us(pts), Us(pts), frame), Us(pts));
}

TEST(DemuxDtsFromPts, NoDtsOrNoPtsPassesThrough)
{
  CDemuxDtsFromPts guard;
  EXPECT_EQ(guard.Filter(DVD_NOPTS_VALUE, Us(5.0), frame), DVD_NOPTS_VALUE);
  EXPECT_EQ(guard.Filter(Us(5.0), DVD_NOPTS_VALUE, frame), Us(5.0));
}

TEST(DemuxDtsFromPts, AResetForgetsTheDelay)
{
  CDemuxDtsFromPts guard;
  guard.Filter(Us(100.00), Us(101.70), frame);
  guard.Reset();
  // after a seek the first packet is taken as it is
  EXPECT_EQ(guard.Filter(Us(101.69), Us(101.69), frame), Us(101.69));
}

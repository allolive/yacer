/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// The broadcast's own video timestamps through the demuxer's DTS guard
// (DVDDemuxers/DemuxDtsFromPts.h) and on through VideoPlayer's
// UpdateTimestamps and CheckContinuity, extracted unchanged from the patched
// tree (videoplayer_continuity_sections.py): what the player does with what
// the demuxer gives, not only what the demuxer gives.

#include "cores/VideoPlayer/DVDDemuxers/DemuxDtsFromPts.h"
#include "cores/VideoPlayer/Interface/DemuxPacket.h"
#include "cores/VideoPlayer/Interface/TimingConstants.h"
#include "utils/log.h"

#include <cmath>
#include <vector>

#include <gtest/gtest.h>

#include "Continuity_enum.inc"

namespace
{
// The parts of CCurrentStream the extracted code reads; dts_end is its own.
class CCurrentStream
{
public:
  int id = -1;
  double dts = DVD_NOPTS_VALUE;
  double dur = DVD_NOPTS_VALUE;
  int dispTime = 0;
  const StreamType type;
  double lastdts = DVD_NOPTS_VALUE;
  enum
  {
    AV_SYNC_NONE,
    AV_SYNC_CHECK,
    AV_SYNC_CONT,
    AV_SYNC_FORCE
  } avsync = AV_SYNC_FORCE;

  explicit CCurrentStream(StreamType t) : type(t) {}

#include "Continuity_dts_end.inc"
};

// What UpdateTimestamps reaches through m_pInputStream: no display time here.
struct CDVDInputStream
{
  struct IDisplayTime
  {
    int GetTotalTime() const { return 0; }
  };
  IDisplayTime* GetIDisplayTime() { return nullptr; }
};
struct DisplayTimeAnchors
{
  void Add(double, int, int) {}
};

// The player, as far as the extracted methods use it.
class Player
{
public:
  int m_playSpeed = DVD_PLAYSPEED_NORMAL;
  double m_offset_pts = 0.0;
  CCurrentStream m_CurrentAudio{StreamType::AUDIO};
  CCurrentStream m_CurrentVideo{StreamType::VIDEO};
  CDVDInputStream* m_pInputStream = nullptr;
  DisplayTimeAnchors m_displayTime;

  void UpdateCorrection(DemuxPacket* pkt, double correction);
  void UpdateTimestamps(CCurrentStream& current, DemuxPacket* pPacket);
  bool CheckContinuity(CCurrentStream& current, DemuxPacket* pPacket);

  //! a video packet as the player reads it (the offset applied, as at its
  //! read) and processes it (ProcessVideoData's two calls); counts the offset
  //! changes, each a resync the player made
  void Video(double dts, double pts, double duration)
  {
    DemuxPacket pkt;
    pkt.dts = dts;
    pkt.pts = pts;
    pkt.duration = duration;
    UpdateCorrection(&pkt, m_offset_pts);
    const double before = m_offset_pts;
    CheckContinuity(m_CurrentVideo, &pkt);
    UpdateTimestamps(m_CurrentVideo, &pkt);
    if (m_offset_pts != before)
      ++resyncs;
  }
  int resyncs = 0;
};

#include "Continuity_methods.inc"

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

// The broadcast recording's video as FFmpeg demuxes it, in seconds: DTS about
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

//! The sequence played as after a seek, no audio yet: every resync the
//! player makes is applied at once.
int Resyncs(bool guard, bool dropInsteadOfReplace = false)
{
  Player player;
  player.m_CurrentVideo.id = 1;
  CDemuxDtsFromPts demux;
  for (const Ts& ts : broadcast)
  {
    double dts = Us(ts.dts);
    if (guard)
      dts = demux.Filter(dts, Us(ts.pts), frame);
    if (dropInsteadOfReplace && ts.dts == ts.pts && dts != Us(ts.dts))
      dts = DVD_NOPTS_VALUE;
    player.Video(dts, Us(ts.pts), frame);
  }
  return player.resyncs;
}
} // namespace

TEST(DemuxDtsContinuity, TheFilesOwnTimestampsMadeThePlayerResync)
{
  EXPECT_GT(Resyncs(false), 5);
}

TEST(DemuxDtsContinuity, ADroppedDtsDidNotHelpThePlayerTakesThePts)
{
  // the first version: no DTS, and UpdateTimestamps takes the PTS for one
  EXPECT_GT(Resyncs(true, true), 5);
}

TEST(DemuxDtsContinuity, TheGuardsDtsMakeNoResync)
{
  EXPECT_EQ(Resyncs(true), 0);
}

TEST(DemuxDtsContinuity, ARealDiscontinuityStillResyncs)
{
  Player player;
  player.m_CurrentVideo.id = 1;
  CDemuxDtsFromPts demux;
  for (const Ts& ts : broadcast)
    player.Video(demux.Filter(Us(ts.dts), Us(ts.pts), frame), Us(ts.pts), frame);
  ASSERT_EQ(player.resyncs, 0);
  // the timestamps jump a minute on, the delay kept, PTS-only packets included
  for (const Ts& ts : broadcast)
    player.Video(demux.Filter(Us(ts.dts + 60.0), Us(ts.pts + 60.0), frame), Us(ts.pts + 60.0),
                 frame);
  EXPECT_EQ(player.resyncs, 1);
}

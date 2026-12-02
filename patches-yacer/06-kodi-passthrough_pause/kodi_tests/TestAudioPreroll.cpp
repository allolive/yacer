/*
 *  Copyright (C) 2026 Team CoreELEC
 *  This file is part of CoreELEC - https://coreelec.org
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Audio from before the time playback starts at is dropped before the sink (06_14): the rule,
// and where the audio player applies it.

#include "cores/VideoPlayer/AudioPreroll.h"

#include <fstream>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

namespace
{
constexpr double FRAME = 32000; // an E-AC-3 frame, in DVD time (us)

std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_SOURCE_DIR) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

std::string Function(const std::string& src, const std::string& signature)
{
  const size_t at = src.find(signature);
  if (at == std::string::npos)
    return {};
  return src.substr(at, src.find("\n}\n", at) - at);
}

std::string Branch(const std::string& src, const std::string& head)
{
  const size_t at = src.find(head);
  if (at == std::string::npos)
    return {};
  return src.substr(at, src.find("\n    else if (", at + head.size()) - at);
}

const char* const PLAYER = "xbmc/cores/VideoPlayer/VideoPlayerAudio.cpp";
} // namespace

TEST(AudioPreroll, UnarmedDropsNothing)
{
  CAudioPreroll preroll;
  EXPECT_FALSE(preroll.Armed());
  EXPECT_FALSE(preroll.Drop(0, FRAME));
}

// Seconds of audio before the start (the measured case: about 11 s): every frame that ends at
// or before it goes; the one across it is kept whole and ends the drop; what follows passes.
TEST(AudioPreroll, DropsWhatEndsBeforeTheStartAndKeepsTheFrameAcrossIt)
{
  const double start = 11.5e6;
  CAudioPreroll preroll;
  preroll.Arm(start);
  double pts = 0;
  int dropped = 0;
  while (preroll.Drop(pts, FRAME))
  {
    ++dropped;
    pts += FRAME;
  }
  EXPECT_EQ(dropped, 359); // 359 frames end by 11.488 s
  EXPECT_LT(pts, start);
  EXPECT_GT(pts + FRAME, start); // kept: it holds the start
  EXPECT_FALSE(preroll.Armed());
  EXPECT_FALSE(preroll.Drop(pts + FRAME, FRAME));
}

TEST(AudioPreroll, AFrameEndingAtTheStartGoesAndOneStartingAtItStays)
{
  CAudioPreroll preroll;
  preroll.Arm(2 * FRAME);
  EXPECT_TRUE(preroll.Drop(FRAME, FRAME));
  EXPECT_FALSE(preroll.Drop(2 * FRAME, FRAME));
  EXPECT_FALSE(preroll.Armed());
}

// Audio already at or past the start: nothing is dropped
TEST(AudioPreroll, AudioFromTheStartOnIsKept)
{
  CAudioPreroll preroll;
  preroll.Arm(1e6);
  EXPECT_FALSE(preroll.Drop(1.2e6, FRAME));
}

TEST(AudioPreroll, DisarmEndsTheDrop)
{
  CAudioPreroll preroll;
  preroll.Arm(1e6);
  preroll.Disarm();
  EXPECT_FALSE(preroll.Drop(0, FRAME));
}

// The resync that flushes for a start ahead of the audio arms the drop at that start
TEST(AudioPrerollSeam, TheResyncThatFlushesArmsTheDrop)
{
  const std::string resync = Branch(Read(PLAYER), "pMsg->IsType(CDVDMsg::GENERAL_RESYNC)");
  ASSERT_FALSE(resync.empty());
  const size_t flush = resync.find("m_audioSink.Flush();");
  ASSERT_NE(flush, std::string::npos);
  EXPECT_NE(resync.find("m_preroll.Arm(pts);", flush), std::string::npos);
  EXPECT_LT(resync.find("m_preroll.Arm(pts);"), resync.find("m_audioClock = pts + delay;"));
}

// Any flush, reset or new stream ends it
TEST(AudioPrerollSeam, AnyOtherFlushOrANewStreamEndsTheDrop)
{
  const std::string src = Read(PLAYER);
  for (const char* head : {"pMsg->IsType(CDVDMsg::GENERAL_RESET)",
                           "pMsg->IsType(CDVDMsg::GENERAL_FLUSH)"})
    EXPECT_NE(Branch(src, head).find("m_preroll.Disarm();"), std::string::npos) << head;
  const size_t drop = src.find("if (bPacketDrop)");
  ASSERT_NE(drop, std::string::npos);
  EXPECT_LT(src.find("m_preroll.Disarm();", drop), src.find("continue;", drop));
  EXPECT_NE(Function(src, "void CVideoPlayerAudio::OpenStream(").find("m_preroll.Disarm();"),
            std::string::npos);
}

// While armed the player reads on, paused or not (a caching pause still holds it), and a packet
// read in pause is decoded rather than skipped as trick play
TEST(AudioPrerollSeam, ThePlayerReadsOnWhileArmed)
{
  const std::string src = Read(PLAYER);
  const size_t armed = src.find("if (m_preroll.Armed())\n      priority = 0;");
  ASSERT_NE(armed, std::string::npos);
  EXPECT_GT(armed, src.find("if (m_syncState == IDVDStreamPlayer::SYNC_WAITSYNC)\n      priority = 1;"));
  EXPECT_LT(armed, src.find("if (m_paused)\n      priority = 1;"));
  EXPECT_NE(src.find("m_syncState == IDVDStreamPlayer::SYNC_INSYNC && !m_preroll.Armed())"),
            std::string::npos);
}

// The drop is decided on what is left of the frame, before the sink is given it
TEST(AudioPrerollSeam, TheDropComesBeforeTheSink)
{
  const std::string out =
      Function(Read(PLAYER), "bool CVideoPlayerAudio::ProcessDecoderOutput(DVDAudioFrame &audioframe)");
  ASSERT_FALSE(out.empty());
  const size_t drop =
      out.find("if (m_preroll.Drop(audioframe.pts + audioframe.duration - left, left))");
  ASSERT_NE(drop, std::string::npos);
  EXPECT_LT(drop, out.find("int framesOutput = m_audioSink.AddPackets(audioframe);"));
  EXPECT_NE(out.find("audioframe.framesOut = audioframe.nb_frames;", drop), std::string::npos);
}

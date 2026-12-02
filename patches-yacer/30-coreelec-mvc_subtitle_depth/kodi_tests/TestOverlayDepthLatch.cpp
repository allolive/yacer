/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  A subtitle's 3D depth from the disc, taken at its first draw and held
 *  until it goes, per subtitle source (OVERLAY::CDepthLatches).
 */

#include "cores/VideoPlayer/VideoRenderers/OverlayStereoDepth.h"

#include <memory>
#include <optional>

#include <gtest/gtest.h>

namespace
{
struct Source
{
};
using Latches = OVERLAY::CDepthLatches<Source>;
} // namespace

TEST(OverlayDepthLatch, ADiscChangeMidSubtitleIsIgnored)
{
  Latches latches;
  auto cue = std::make_shared<Source>();
  EXPECT_EQ(12, latches.Take(cue, 12));
  EXPECT_EQ(12, latches.Take(cue, 20));
  EXPECT_EQ(12, latches.Take(cue, std::nullopt));
}

TEST(OverlayDepthLatch, TheNextSubtitleTakesTheDepthOfItsOwnFirstFrame)
{
  Latches latches;
  auto first = std::make_shared<Source>();
  EXPECT_EQ(12, latches.Take(first, 12));
  first.reset();
  auto second = std::make_shared<Source>();
  EXPECT_EQ(20, latches.Take(second, 20));
}

TEST(OverlayDepthLatch, ASubtitleFirstDrawnWithoutADiscDepthKeepsNone)
{
  // the setting stands in for it while it shows
  Latches latches;
  auto cue = std::make_shared<Source>();
  EXPECT_EQ(std::nullopt, latches.Take(cue, std::nullopt));
  EXPECT_EQ(std::nullopt, latches.Take(cue, 8));
}

TEST(OverlayDepthLatch, SubtitlesShownTogetherKeepTheirOwnDepths)
{
  Latches latches;
  auto top = std::make_shared<Source>();
  auto bottom = std::make_shared<Source>();
  EXPECT_EQ(3, latches.Take(top, 3));
  EXPECT_EQ(5, latches.Take(bottom, 5));
  EXPECT_EQ(3, latches.Take(top, 9));
  EXPECT_EQ(5, latches.Take(bottom, 9));
}

TEST(OverlayDepthLatch, TextTakesAnewOnlyOnceNothingOfItIsDrawn)
{
  Latches latches;
  auto text = std::make_shared<Source>(); // one stream for every line
  EXPECT_EQ(12, latches.Take(text, 12));
  EXPECT_EQ(12, latches.Take(text, 16)); // a second line joins: one picture, one depth
  latches.Release(text);                 // the screen clears
  EXPECT_EQ(16, latches.Take(text, 16));
}

TEST(OverlayDepthLatch, ASourceThatIsGoneGivesItsPlaceUp)
{
  Latches latches;
  for (int i = 0; i < 100; i++)
    latches.Take(std::make_shared<Source>(), i);
  auto kept = std::make_shared<Source>();
  latches.Take(kept, 1);
  EXPECT_EQ(1u, latches.Size());
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// A whitelisted 2D mode's stereo variant counts as whitelisted with it
// (windowing/Resolution.h, IsStereoVariantOf).

#include "windowing/Resolution.h"

#include <gtest/gtest.h>

namespace
{
// GraphicContext.h's flags
constexpr uint32_t INTERLACED = 1, PROGRESSIVE = 4, SBS = 8, TB = 16, FP = 32;
constexpr uint32_t STEREO = SBS | TB | FP;

bool Variant(uint32_t flags, int w, int h, float hz, uint32_t mflags, int mw, int mh, float mhz)
{
  return IsStereoVariantOf(flags, w, h, hz, mflags, mw, mh, mhz, STEREO, INTERLACED);
}
} // namespace

TEST(StereoWhitelist, TheFramePackedTwinOfA2DModeIsItsVariant)
{
  EXPECT_TRUE(Variant(PROGRESSIVE | FP, 1920, 1080, 23.976f, PROGRESSIVE, 1920, 1080, 23.976f));
  EXPECT_TRUE(Variant(PROGRESSIVE | SBS, 1920, 1080, 24.0f, PROGRESSIVE, 1920, 1080, 24.0f));
  EXPECT_TRUE(Variant(PROGRESSIVE | TB, 1280, 720, 60.0f, PROGRESSIVE, 1280, 720, 60.0f));
}

TEST(StereoWhitelist, AnotherSizeScanOrRateIsNot)
{
  EXPECT_FALSE(Variant(PROGRESSIVE | FP, 1280, 720, 23.976f, PROGRESSIVE, 1920, 1080, 23.976f));
  EXPECT_FALSE(Variant(INTERLACED | FP, 1920, 1080, 60.0f, PROGRESSIVE, 1920, 1080, 60.0f));
  EXPECT_FALSE(Variant(PROGRESSIVE | FP, 1920, 1080, 24.0f, PROGRESSIVE, 1920, 1080, 23.976f));
}

TEST(StereoWhitelist, A2DModeOrAStereoWhitelistedModeHasNone)
{
  // a 2D mode is no stereo variant of anything
  EXPECT_FALSE(Variant(PROGRESSIVE, 1920, 1080, 24.0f, PROGRESSIVE, 1920, 1080, 24.0f));
  // a whitelisted stereo mode is already a stereo mode: nothing is added for it
  EXPECT_FALSE(Variant(PROGRESSIVE | FP, 1920, 1080, 24.0f, PROGRESSIVE | FP, 1920, 1080, 24.0f));
}

/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// A stream change leaves a stereo mode already as the playback mode asks
// (guilib/StereoscopicsManager.h, StereoModeAsAsked).

#include "guilib/StereoscopicsManager.h"

#include <gtest/gtest.h>

using M = RenderStereoMode;

TEST(StereoModeAsAsked, MonoIsAsAskedInMono)
{
  // the loop: Mono set, a stream change, Mono set and the player told again
  EXPECT_TRUE(StereoModeAsAsked(STEREOSCOPIC_PLAYBACK_MODE_MONO, M::MONO, M::HARDWAREBASED,
                                M::HARDWAREBASED));
  // another stereo mode running: Mono is still to be set
  EXPECT_FALSE(StereoModeAsAsked(STEREOSCOPIC_PLAYBACK_MODE_MONO, M::HARDWAREBASED,
                                 M::HARDWAREBASED, M::HARDWAREBASED));
}

TEST(StereoModeAsAsked, ThePreferredModeAsBefore)
{
  EXPECT_TRUE(StereoModeAsAsked(STEREOSCOPIC_PLAYBACK_MODE_PREFERRED, M::HARDWAREBASED,
                                M::HARDWAREBASED, M::SPLIT_VERTICAL));
  EXPECT_TRUE(StereoModeAsAsked(STEREOSCOPIC_PLAYBACK_MODE_ASK, M::SPLIT_VERTICAL, M::AUTO,
                                M::SPLIT_VERTICAL));
  EXPECT_FALSE(StereoModeAsAsked(STEREOSCOPIC_PLAYBACK_MODE_PREFERRED, M::MONO,
                                 M::HARDWAREBASED, M::HARDWAREBASED));
  EXPECT_FALSE(StereoModeAsAsked(STEREOSCOPIC_PLAYBACK_MODE_ASK, M::SPLIT_HORIZONTAL, M::AUTO,
                                 M::SPLIT_VERTICAL));
}

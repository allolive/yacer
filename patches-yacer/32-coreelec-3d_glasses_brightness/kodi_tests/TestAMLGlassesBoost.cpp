/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "cores/VideoPlayer/DVDCodecs/Video/AMLGlassesBoostMath.h"

#include <vector>

#include <gtest/gtest.h>

using namespace AMLGlassesBoost;

TEST(AMLGlassesBoost, TheRefreshIsReadOnlyWhileEmulating)
{
  EXPECT_DOUBLE_EQ(EmulatedRefresh("on 24.000 96.000 1920x1080p165hzV 165 4 5601").value(), 96.0);
  EXPECT_DOUBLE_EQ(EmulatedRefresh("on 23.976 95.904 x 165 4 5601").value(), 95.904);
  for (const char* s : {"off", "hold", "refused", "", "on ", "on 24.000", "on 0 0", "on 96 24"})
    EXPECT_FALSE(EmulatedRefresh(s).has_value()) << s;
}

TEST(AMLGlassesBoost, TheGainIsOneOverTheTimeAnEyeIsOpen)
{
  // 24p: 10416.7 us a refresh, the lens opens 5300 us in, an eye every other
  EXPECT_NEAR(Gain(96.0, 5300).value(), 4.07, 0.01);
  // open the whole refresh: half the time
  EXPECT_NEAR(Gain(96.0, 0).value(), 2.0, 1e-9);
  EXPECT_NEAR(Gain(120.0, 5300).value(), 5.49, 0.01);
}

TEST(AMLGlassesBoost, NoGainForATimingThatIsNoGlasses)
{
  EXPECT_FALSE(Gain(96.0, 10400).has_value());
  EXPECT_FALSE(Gain(96.0, 20000).has_value());
  EXPECT_FALSE(Gain(0.0, 0).has_value());
  EXPECT_FALSE(Gain(96.0, -1).has_value());
}

TEST(AMLGlassesBoost, TheLensFileIsOneNumber)
{
  EXPECT_EQ(LensOpensAfter("5300\n").value(), 5300);
  EXPECT_EQ(LensOpensAfter("0").value(), 0);
  for (const char* s : {"", "x", "-1", "5300 us", "9999999"})
    EXPECT_FALSE(LensOpensAfter(s).has_value()) << s;
}

TEST(AMLGlassesBoost, ThePeakIsTheSinksOwn)
{
  EXPECT_DOUBLE_EQ(SinkPeakNits("VSVDB Version: V2\nVSVDB: eb0146d0004802b67e688685\n").value(),
                   2485.0);
  // version 1: 100 + 50 per step
  EXPECT_DOUBLE_EQ(SinkPeakNits("VSVDB: ee0146d00028240000000000000000").value(), 1000.0);
  EXPECT_FALSE(SinkPeakNits("").has_value());
  EXPECT_FALSE(SinkPeakNits("VSVDB: eb0146d000").has_value());
  EXPECT_FALSE(SinkPeakNits("VSVDB: eb011122334802b67e688685").has_value());
  EXPECT_FALSE(SinkPeakNits("VSVDB: eb0146d0000802b67e688685").has_value());
}

TEST(AMLGlassesBoost, TheChromaWidensWithTheGain)
{
  EXPECT_DOUBLE_EQ(Chroma(1.0), 1.0);
  EXPECT_NEAR(Chroma(4.07), 1.10, 0.002);
}

TEST(AMLGlassesBoost, TheTintFileIsThreeGains)
{
  const auto tint = LensTint("1.000 0.910 1.050\n");
  ASSERT_TRUE(tint.has_value());
  EXPECT_DOUBLE_EQ((*tint)[1], 0.91);
  EXPECT_DOUBLE_EQ((*tint)[2], 1.05);
  for (const char* text : {"", "1 1", "1 1 1 1", "1 1 x", "0.4 1 1", "1 1.6 1", "1,1,1", "nan 1 1"})
    EXPECT_FALSE(LensTint(text).has_value()) << text;
}

TEST(AMLGlassesBoost, TheRpuIsFoundWhereverItSits)
{
  const auto unit = [](std::vector<uint8_t>& au, uint8_t first, size_t length, uint8_t fill) {
    au.insert(au.end(), {0, 0, 0, 1, first, 1});
    au.insert(au.end(), length, fill);
  };
  // the first view, the RPU, then a second view far larger than any tail
  std::vector<uint8_t> au;
  unit(au, 0x02, 1000, 0xaa);
  unit(au, 0x7c, 40, 0x55);
  const size_t rpuEnd = au.size();
  unit(au, 0x02, 300000, 0x01);
  size_t nal = 0;
  size_t end = 0;
  ASSERT_TRUE(FindRpu(au.data(), au.size(), nal, end));
  EXPECT_EQ(au[nal], 0x7c);
  EXPECT_EQ(end, rpuEnd);
  EXPECT_EQ(end - nal, 42U);
  // last in the unit, with zeros after it
  au.resize(rpuEnd);
  au.insert(au.end(), {0, 0});
  ASSERT_TRUE(FindRpu(au.data(), au.size(), nal, end));
  EXPECT_EQ(end, rpuEnd);
  // none, another layer's, and units too short to be one
  au.clear();
  unit(au, 0x02, 100, 0xaa);
  EXPECT_FALSE(FindRpu(au.data(), au.size(), nal, end));
  unit(au, 0x7d, 10, 0x55);
  EXPECT_FALSE(FindRpu(au.data(), au.size(), nal, end));
  for (size_t n = 0; n < 6; ++n)
    EXPECT_FALSE(FindRpu(au.data(), n, nal, end));
}

TEST(AMLGlassesBoost, TheTransmissionIsOneShare)
{
  EXPECT_DOUBLE_EQ(LensTransmission("0.400\n").value(), 0.4);
  EXPECT_DOUBLE_EQ(LensTransmission("1").value(), 1.0);
  for (const char* text : {"", "0.19", "1.01", "40", "0.4 x", "nan", "-0.4"})
    EXPECT_FALSE(LensTransmission(text).has_value()) << text;
}

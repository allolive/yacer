/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

#include "cores/VideoPlayer/DVDCodecs/Video/AMLGlassesBoostMath.h"
#include "cores/VideoPlayer/DVDCodecs/Video/AMLGlassesFiles.h"

#include <cstdio>
#include <cstdlib>
#include <string>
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

TEST(AMLGlassesBoost, SdrWhiteIsItsHundredNitsTimesTheGain)
{
  const auto sdr = SdrHdr(10.18, 2485.0, {1.0, 1.0, 1.0});
  ASSERT_TRUE(sdr.has_value());
  EXPECT_EQ(sdr->white, 1018U);
  EXPECT_EQ(sdr->shares[0], 1000U);
  EXPECT_EQ(sdr->shares[2], 1000U);
  // the graphics: the driver's own gain times the same multiplier, under the same cap
  EXPECT_EQ(sdr->gfxGain, 10180U);
  EXPECT_EQ(sdr->capNits, 1739U);
  EXPECT_EQ(SdrHdrLine(sdr), "1018 1000 1000 1000 10180 1739");
  EXPECT_EQ(SdrHdrLine(std::nullopt), "0");
}

TEST(AMLGlassesBoost, SdrStaysWithinSeventyPercentOfThePeak)
{
  const auto sdr = SdrHdr(30.0, 2485.0, {1.0, 1.0, 1.0});
  ASSERT_TRUE(sdr.has_value());
  EXPECT_EQ(sdr->white, 1739U);
  EXPECT_NEAR(sdr->multiplier, 17.395, 0.001);
}

TEST(AMLGlassesBoost, SdrTintKeepsLuminanceAndItsStrongestChannelUnderTheCap)
{
  const std::array<double, 3> tint{1.0, 0.91, 1.05};
  for (const double gain : {10.18, 30.0})
  {
    const auto sdr = SdrHdr(gain, 2485.0, tint);
    ASSERT_TRUE(sdr.has_value());
    EXPECT_LE(sdr->white, 1739U);
    EXPECT_EQ(sdr->shares[2], 1000U);
    EXPECT_NEAR(sdr->shares[1], 867.0, 1.0);
    const double luminance =
        (0.2627 * sdr->shares[0] + 0.6780 * sdr->shares[1] + 0.0593 * sdr->shares[2]) / 1000.0 *
        sdr->white;
    EXPECT_NEAR(luminance, 100.0 * sdr->multiplier, 3.0);
  }
}

TEST(AMLGlassesBoost, SdrIsLeftAloneWithoutTheSwitchAGainOrAPeak)
{
  EXPECT_FALSE(SwitchedOn(""));
  EXPECT_FALSE(SwitchedOn("0\n"));
  EXPECT_TRUE(SwitchedOn("1\n"));
  EXPECT_FALSE(SdrHdr(1.0, 2485.0, {1.0, 1.0, 1.0}).has_value());
  EXPECT_FALSE(SdrHdr(10.0, 0.0, {1.0, 1.0, 1.0}).has_value());
  EXPECT_FALSE(SdrHdr(10.0, 120.0, {1.0, 1.0, 1.0}).has_value());
}

TEST(AMLGlassesBoost, TheGraphicsAreBrightenedByTheSameFactorUnderTheSameCap)
{
  // the factor itself, in thousandths of the driver's own gain, with the film's cap
  const auto low = SdrHdr(1.5, 2485.0, {1.0, 1.0, 1.0});
  ASSERT_TRUE(low.has_value());
  EXPECT_EQ(low->gfxGain, 1500U);
  EXPECT_EQ(SdrHdrLine(low), "150 1000 1000 1000 1500 1739");
  // a large gain: the factor the film's white is held to by the cap
  const auto high = SdrHdr(30.0, 2485.0, {1.0, 1.0, 1.0});
  ASSERT_TRUE(high.has_value());
  EXPECT_EQ(high->gfxGain, 17395U);
  EXPECT_EQ(high->capNits, 1739U);
  // a factor that rounds to the driver's own gain asks nothing
  const auto flat = SdrHdr(1.0004, 2485.0, {1.0, 1.0, 1.0});
  ASSERT_TRUE(flat.has_value());
  EXPECT_EQ(flat->gfxGain, 1000U);
  EXPECT_EQ(SdrHdrLine(flat), "100 1000 1000 1000");
}

TEST(AMLGlassesBoost, TheHdrStaticMetadataStatesAPeak)
{
  const auto cap = [](const char* pq, const char* max) {
    return std::string("HDR Static Metadata:\n    Supported EOTF:\n        SMPTE ST 2084: ") + pq +
           "\n    Luminance Data\n        Max: " + max + "\n        Avg: 0\n        Min: 0\n";
  };
  // code 138: 50 * 2^(138 / 32)
  EXPECT_NEAR(SinkHdrPeakNits(cap("1", "138")).value(), 993.49, 0.1);
  for (const char* max : {"0", "", "-3", "256", "x"})
    EXPECT_FALSE(SinkHdrPeakNits(cap("1", max)).has_value()) << max;
  EXPECT_FALSE(SinkHdrPeakNits(cap("0", "138")).has_value());
  EXPECT_FALSE(SinkHdrPeakNits("").has_value());
}

TEST(AMLGlassesBoost, TheBoostIsSwitchedOffOnlyByAZero)
{
  EXPECT_TRUE(BoostOff("0\n"));
  EXPECT_TRUE(BoostOff("0"));
  for (const char* text : {"", "1\n", "on"})
    EXPECT_FALSE(BoostOff(text)) << text;
}

TEST(AMLGlassesBoost, TheBoostIsTheCalculatedOneOrNone)
{
  const auto on = Boosted(96.0, 5300, 0.4);
  ASSERT_TRUE(on.has_value());
  EXPECT_NEAR(on->open, 0.2456, 0.0001);
  EXPECT_NEAR(on->openUs, 5116.7, 0.1);
  EXPECT_NEAR(on->calculated, 10.18, 0.01);
  EXPECT_DOUBLE_EQ(on->multiplier, on->calculated);
  // a lens said to hold more back: brighter
  EXPECT_NEAR(Boosted(96.0, 5300, 0.2)->multiplier, 20.36, 0.01);
  const auto off = Boosted(96.0, 5300, 0.4, false);
  EXPECT_DOUBLE_EQ(off->multiplier, 1.0);
  EXPECT_NEAR(off->calculated, 10.18, 0.01);
  EXPECT_FALSE(Boosted(96.0, 20000, 0.4).has_value());
}

TEST(AMLGlassesBoost, SdrSwitchedOffStaysSdr)
{
  EXPECT_FALSE(SdrHdr(Boosted(96.0, 5300, 0.4, false)->multiplier, 2485.0, {1.0, 0.91, 1.05}));
}

TEST(AMLGlassesBoost, TheStatusSaysTheNumbers)
{
  const auto boost = Boosted(96.0, 5300, 0.4).value();
  EXPECT_EQ(BoostStatus("dv", boost, 2485.0), "film dv\nopen 24.6\nopen_us 5117\ntransmission 40\n"
                                              "calculated 10.18\nboost 1\n"
                                              "multiplier 10.18\npeak 2485\n");
  const auto sdr = SdrHdr(boost.multiplier, 2485.0, {1.0, 1.0, 1.0});
  const std::string status = BoostStatus("sdr", boost, 2485.0, sdr);
  EXPECT_NE(status.find("cap 1740\nused 10.18\nwhite 1018\nstrongest 1017\n"), std::string::npos)
      << status;
  const std::string off = BoostStatus("sdr", Boosted(96.0, 5300, 0.4, false).value(), 2485.0);
  EXPECT_NE(off.find("boost 0\nmultiplier 1.00\n"), std::string::npos) << off;
  EXPECT_NE(off.find("cap 1740\nused 1.00\n"), std::string::npos) << off;
  EXPECT_EQ(off.find("white"), std::string::npos) << off;
}

TEST(AMLGlassesBoost, AFileForTheAddOnIsWrittenWhole)
{
  char dir[] = "/tmp/glassesXXXXXX";
  ASSERT_NE(mkdtemp(dir), nullptr);
  const std::string made = std::string{dir} + "/run";
  const std::string path = made + "/status";
  ASSERT_TRUE(WriteWhole(path, "one\n"));
  ASSERT_TRUE(WriteWhole(path, "two\n"));
  FILE* f = std::fopen(path.c_str(), "r");
  ASSERT_NE(f, nullptr);
  char text[16] = {};
  EXPECT_EQ(std::fread(text, 1, sizeof(text), f), 4U);
  std::fclose(f);
  EXPECT_STREQ(text, "two\n");
  EXPECT_FALSE(WriteWhole(path + "/under/a/file", "x"));
  std::remove(path.c_str());
  std::remove(made.c_str());
  std::remove(dir);
}

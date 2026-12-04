/*
 *  Copyright (C) 2026 Team Kodi
 *  This file is part of Kodi - https://kodi.tv
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// The kernel's frame-sequential 3D arithmetic (fs3d_logic.h, added by group
// 18's common_drivers patches), compiled on the host exactly as it ships.

#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

#include <gtest/gtest.h>

extern "C"
{
#include "fs3d_core1.h"
#include "fs3d_logic.h"
}

namespace
{

constexpr uint64_t kNsPerSec = 1000000000ULL;

// A real vsync's period at num/den Hz, as fs3d_period_ns() gives it.
u64 Period(u32 num, u32 den)
{
  return (static_cast<u64>(den) * kNsPerSec + num / 2) / num;
}

// The same table as fs3d_multiple() from another rule, kept as a check: the
// smallest even N whose N x f reaches 96 Hz, 48 per eye.
u32 MultipleCheck(u32 nominalHz)
{
  for (u32 n = 2; n * nominalHz <= FS3D_MAX_HZ; n += 2)
    if (n * nominalHz >= 96)
      return n;
  return 0;
}

// The virtual position from the real line: line of a real frame of vtotalR
// lines, the k'th of a group of n, in the virtual frame of vtotalV lines.
u32 LineToVirtual(u32 k, u32 n, u32 line, u32 vtotalR, u32 vtotalV)
{
  return static_cast<u32>((static_cast<u64>(k) * vtotalR + line) * vtotalV /
                          (static_cast<u64>(n) * vtotalR));
}

// --- the emulable set and N ---------------------------------------------------

TEST(Fs3dCapability, MultiplesAreTodaysTable)
{
  // 24-30 fps: 4 (96-120 Hz), 50-60 fps: 2 (100-120 Hz)
  EXPECT_EQ(fs3d_multiple(24), 4u);
  EXPECT_EQ(fs3d_multiple(25), 4u);
  EXPECT_EQ(fs3d_multiple(30), 4u);
  EXPECT_EQ(fs3d_multiple(50), 2u);
  EXPECT_EQ(fs3d_multiple(60), 2u);
  EXPECT_EQ(fs3d_multiple(0), 0u);
  EXPECT_EQ(fs3d_multiple(61), 0u);
}

TEST(Fs3dCapability, DerivedRuleAgreesForEveryEmulatedRate)
{
  for (u32 hz : {24u, 25u, 30u, 50u, 60u})
    EXPECT_EQ(fs3d_multiple(hz), MultipleCheck(hz)) << hz;
}

TEST(Fs3dCapability, BaseFollowsTodaysRule)
{
  fs3d_sink tv3d{true, 48, 120, 0, true, false};
  EXPECT_EQ(fs3d_pick_base(&tv3d), FS3D_BASE_NONE);

  fs3d_sink noVrr{false, 0, 0, 165, true, false};
  EXPECT_EQ(fs3d_pick_base(&noVrr), FS3D_BASE_NONE);

  fs3d_sink fast{false, 40, 165, 165, true, false};
  EXPECT_EQ(fs3d_pick_base(&fast), FS3D_BASE_FAST);

  // the fast 1080p beyond the VRR range: 1080p120
  fs3d_sink fastOutOfRange{false, 40, 144, 165, true, false};
  EXPECT_EQ(fs3d_pick_base(&fastOutOfRange), FS3D_BASE_120);

  fs3d_sink only120{false, 48, 120, 0, true, false};
  EXPECT_EQ(fs3d_pick_base(&only120), FS3D_BASE_120);

  fs3d_sink nothing{false, 48, 120, 0, false, false};
  EXPECT_EQ(fs3d_pick_base(&nothing), FS3D_BASE_NONE);
}

TEST(Fs3dCapability, RatesOn1080p120TakeTheTwinForFractionalFilms)
{
  fs3d_rates r{};
  ASSERT_TRUE(fs3d_film_rates(FS3D_BASE_120, 24, true, &r));
  EXPECT_EQ(r.n, 4u);
  EXPECT_EQ(r.vrr_rate, 9600u); // in the 119.88 Hz twin's units: 95.904 Hz
  EXPECT_TRUE(r.base_frac);
  EXPECT_FALSE(r.vrr_frac);
  EXPECT_NEAR(static_cast<double>(r.film_num) * r.n / r.film_den, 95.904, 0.0005);
  EXPECT_EQ(fs3d_milli_hz(static_cast<u64>(r.film_num) * r.n, r.film_den), 95904u);
  EXPECT_EQ(fs3d_period_ns(&r), Period(96000, 1001));
  EXPECT_NEAR(static_cast<double>(r.film_num) / r.film_den, 23.976, 0.0005);

  ASSERT_TRUE(fs3d_film_rates(FS3D_BASE_120, 60, false, &r));
  EXPECT_EQ(r.n, 2u);
  EXPECT_EQ(r.vrr_rate, 12000u);
  EXPECT_FALSE(r.base_frac);
}

TEST(Fs3dCapability, RatesOnAFastBaseCarryTheFractionInVrr)
{
  fs3d_rates r{};
  ASSERT_TRUE(fs3d_film_rates(FS3D_BASE_FAST, 24, true, &r));
  EXPECT_EQ(r.vrr_rate, 9600u);
  EXPECT_TRUE(r.vrr_frac);
  EXPECT_FALSE(r.base_frac);
  ASSERT_TRUE(fs3d_film_rates(FS3D_BASE_FAST, 25, false, &r));
  EXPECT_EQ(r.vrr_rate, 10000u);
  EXPECT_FALSE(fs3d_film_rates(FS3D_BASE_NONE, 24, false, &r));
}

TEST(Fs3dCapability, LensWindowIsPositiveOnTheListedBases)
{
  // 1080p120: 297 MHz, 2200 per line; 1080p165 (an LG's DisplayID): 401 MHz, 2080
  for (u32 hz : {24u, 25u, 30u, 50u, 60u})
  {
    fs3d_rates r{};
    ASSERT_TRUE(fs3d_film_rates(FS3D_BASE_120, hz, false, &r));
    const u64 period = fs3d_period_ns(&r);
    EXPECT_GT(fs3d_lens_window_ns(period, 1080, 2200, 297000), 0) << hz;
    EXPECT_GT(fs3d_lens_window_ns(period, 1080, 2080, 401000), 0) << hz;
  }
  // 1080p120 scans an eye out in 8 ms of 95.904 Hz's 10.43 ms
  EXPECT_EQ(fs3d_scan_ns(1080, 2200, 297000), 8000000u);
  EXPECT_NEAR(fs3d_lens_window_ns(Period(96000, 1001), 1080, 2200, 297000) / 1e6,
              10.427 - 8.0, 0.01);
  // a base drawing slower than the real period leaves the glasses nothing
  EXPECT_LE(fs3d_lens_window_ns(Period(120000, 1000), 1080, 2200, 148500), 0);
}

TEST(Fs3dCapability, TheRealRateMustBeInTheSinksVrrRange)
{
  fs3d_rates r{};
  ASSERT_TRUE(fs3d_film_rates(FS3D_BASE_120, 24, true, &r)); // 95.904 Hz
  fs3d_sink wide{false, 48, 120, 0, true, false};
  EXPECT_TRUE(fs3d_in_vrr_range(&wide, &r));
  // a range starting at 100 Hz: 95.904 is below it
  fs3d_sink high{false, 100, 144, 144, true, false};
  EXPECT_FALSE(fs3d_in_vrr_range(&high, &r));
  // a range ending below 120 Hz, the 1080p120 base listed: 60 fps at 120 Hz is out
  fs3d_sink low{false, 40, 100, 0, true, false};
  ASSERT_TRUE(fs3d_film_rates(FS3D_BASE_120, 60, false, &r));
  EXPECT_FALSE(fs3d_in_vrr_range(&low, &r));
  ASSERT_TRUE(fs3d_film_rates(FS3D_BASE_120, 25, false, &r)); // 100 Hz
  EXPECT_TRUE(fs3d_in_vrr_range(&low, &r));
}

TEST(Fs3dCapability, A144HzVrrSinkIsNeverRefused)
{
  // a 48-144 Hz VRR TV: today's N for every rate, on its 144 Hz base or on
  // 1080p120
  const fs3d_sink tv144{false, 48, 144, 144, true, false};
  const fs3d_sink tv144on120{false, 48, 144, 0, true, false};
  for (u32 hz : {24u, 25u, 30u, 50u, 60u})
  {
    for (bool frac : {false, true})
    {
      if (frac && hz % 25 == 0)
        continue;
      fs3d_rates r{};
      ASSERT_TRUE(fs3d_fit_rates(FS3D_BASE_FAST, hz, frac, &tv144, 144, &r)) << hz;
      EXPECT_EQ(r.n, fs3d_multiple(hz)) << hz;
      ASSERT_TRUE(fs3d_fit_rates(FS3D_BASE_120, hz, frac, &tv144on120, 120, &r)) << hz;
      EXPECT_EQ(r.n, fs3d_multiple(hz)) << hz;
    }
  }
}

TEST(Fs3dCapability, ARangeAboveTodaysRateTakesALargerEvenN)
{
  // a range starting at 100 Hz: 23.976 x 4 is below it, x 6 (143.86) is in it
  const fs3d_sink high{false, 100, 165, 165, true, false};
  fs3d_rates r{};
  ASSERT_TRUE(fs3d_fit_rates(FS3D_BASE_FAST, 24, true, &high, 165, &r));
  EXPECT_EQ(r.n, 6u);
  EXPECT_TRUE(fs3d_in_vrr_range(&high, &r));
  // 25 x 4 = 100 is in it: today's N
  ASSERT_TRUE(fs3d_fit_rates(FS3D_BASE_FAST, 25, false, &high, 165, &r));
  EXPECT_EQ(r.n, 4u);
}

TEST(Fs3dCapability, ARangeBelowTodaysRateTakesASmallerEvenN)
{
  // a 48-100 Hz range on 1080p120: 30 x 4 is above it, 30 x 2 fits
  const fs3d_sink low{false, 48, 100, 0, true, false};
  fs3d_rates r{};
  ASSERT_TRUE(fs3d_fit_rates(FS3D_BASE_120, 30, false, &low, 120, &r));
  EXPECT_EQ(r.n, 2u);
  ASSERT_TRUE(fs3d_fit_rates(FS3D_BASE_120, 50, false, &low, 120, &r));
  EXPECT_EQ(r.n, 2u);
  // a 64-100 Hz range: 30 x 4 above it, 30 x 2 below it, no even N fits
  const fs3d_sink narrow{false, 64, 100, 0, true, false};
  EXPECT_FALSE(fs3d_fit_rates(FS3D_BASE_120, 30, false, &narrow, 120, &r));
}

TEST(Fs3dCapability, VrrFitsAsTheDriverCountsLines)
{
  fs3d_rates r{};
  // 95.904 Hz on 1080p120's twin: 1407 lines a frame
  ASSERT_TRUE(fs3d_film_rates(FS3D_BASE_120, 24, true, &r));
  EXPECT_TRUE(fs3d_vrr_fits(&r, 297000, 2200, 120));
  // on 1080p165, VRR's own 1000/1001: about 2010 lines
  ASSERT_TRUE(fs3d_film_rates(FS3D_BASE_FAST, 24, true, &r));
  EXPECT_TRUE(fs3d_vrr_fits(&r, 401000, 2080, 165));
  // faster than the base
  ASSERT_TRUE(fs3d_film_rates(FS3D_BASE_FAST, 30, false, &r));
  EXPECT_FALSE(fs3d_vrr_fits(&r, 148500, 2200, 60));
  // more lines than the encoder counts: a 600 MHz base at 96 Hz
  ASSERT_TRUE(fs3d_film_rates(FS3D_BASE_FAST, 24, false, &r));
  EXPECT_FALSE(fs3d_vrr_fits(&r, 600000, 700, 240));
}

TEST(Fs3dCapability, FramePackedGeometryIsStocksSyntheticMode)
{
  // aml_set_drmDevice_active: vdisplay += vtotal, vtotal *= 2
  EXPECT_TRUE(fs3d_is_fp_geometry(1080 + 1125, 2 * 1125, 1080, 1125));
  EXPECT_EQ(1080u + 1125u, static_cast<u32>(FS3D_FP_HEIGHT));
  // the plain mode, the lines doubled alone, and 2160p's own doubling
  EXPECT_FALSE(fs3d_is_fp_geometry(1080, 1125, 1080, 1125));
  EXPECT_FALSE(fs3d_is_fp_geometry(2205, 1125, 1080, 1125));
  EXPECT_FALSE(fs3d_is_fp_geometry(2205, 2250, 2160, 2250));
}

// --- the eye phase from time --------------------------------------------------

struct Ticker
{
  fs3d_phase p{};
  explicit Ticker(u64 period, u32 n) { fs3d_phase_init(&p, period, n); }
};

TEST(Fs3dPhase, CountsEachVsyncOnceInGroupsOfN)
{
  const u64 T = Period(96000, 1001);
  Ticker t(T, 4);
  const u64 t0 = 5 * kNsPerSec;
  for (u32 i = 0; i < 40; i++)
  {
    ASSERT_EQ(fs3d_phase_tick(&t.p, t0 + i * T), 1);
    EXPECT_EQ(t.p.k, i % 4);
    EXPECT_EQ(t.p.g, i / 4);
    EXPECT_EQ(fs3d_is_group_start(&t.p), i % 4 == 0);
    EXPECT_EQ(fs3d_is_pick_vsync(&t.p), i % 4 == 3);
    EXPECT_EQ(fs3d_eye(t.p.k), i % 2);
  }
}

TEST(Fs3dPhase, BothHandlersOnOneVsyncCountItOnceInEitherOrder)
{
  const u64 T = Period(96000, 1000);
  Ticker t(T, 4);
  std::mt19937 rng(7);
  std::uniform_int_distribution<int> jitter(-20000, 20000); // +-20 us
  const u64 t0 = kNsPerSec;
  for (u32 i = 0; i < 400; i++)
  {
    const u64 a = t0 + i * T + jitter(rng) + 20000;
    const u64 b = t0 + i * T + jitter(rng) + 20000;
    fs3d_phase_tick(&t.p, (i % 2) ? a : b);
    EXPECT_EQ(fs3d_phase_tick(&t.p, (i % 2) ? b : a), 0);
    EXPECT_EQ(t.p.real, i);
    EXPECT_EQ(t.p.k, i % 4);
  }
}

TEST(Fs3dPhase, ALostInterruptStillAdvancesByTheVsyncsThatWentBy)
{
  const u64 T = Period(96000, 1000);
  Ticker t(T, 4);
  fs3d_phase_tick(&t.p, 1000);
  fs3d_phase_tick(&t.p, 1000 + T);         // k 1
  fs3d_phase_tick(&t.p, 1000 + 3 * T + 30); // the vsync at 2T lost: k 3
  EXPECT_EQ(t.p.k, 3u);
  EXPECT_EQ(t.p.real, 3u);
  fs3d_phase_tick(&t.p, 1000 + 8 * T);      // four lost at once: next group
  EXPECT_EQ(t.p.k, 0u);
  EXPECT_EQ(t.p.g, 2u);
}

// The frame logic runs at each pick vsync and takes the picks counted since
// it last ran: one each group, more when a group's last vsync went by unseen.
static u32 TakePicks(fs3d_phase* p)
{
  const u32 picks = p->picks;
  p->picks = 0;
  return picks;
}

TEST(Fs3dPhase, EachGroupsLastVsyncIsOnePick)
{
  const u64 T = Period(96000, 1000);
  Ticker t(T, 4);
  for (u32 i = 0; i < 40; i++)
  {
    fs3d_phase_tick(&t.p, 1000 + i * T);
    if (fs3d_is_pick_vsync(&t.p))
    {
      EXPECT_EQ(TakePicks(&t.p), 1u) << i;
    }
    else
    {
      EXPECT_EQ(t.p.picks, 0u) << i;
    }
  }
}

TEST(Fs3dPhase, AnInterruptMergedAcrossAPickCountsItForTheNext)
{
  const u64 T = Period(96000, 1000);
  Ticker t(T, 4);
  fs3d_phase_tick(&t.p, 1000);          // k 0
  fs3d_phase_tick(&t.p, 1000 + 2 * T);  // k 2
  fs3d_phase_tick(&t.p, 1000 + 4 * T);  // k 3 lost: k 0 of the next group
  EXPECT_EQ(t.p.k, 0u);
  EXPECT_EQ(t.p.picks, 1u);
  fs3d_phase_tick(&t.p, 1000 + 7 * T);  // the next pick
  ASSERT_TRUE(fs3d_is_pick_vsync(&t.p));
  EXPECT_EQ(TakePicks(&t.p), 2u);       // one group missed: the clock catches it up
  fs3d_phase_tick(&t.p, 1000 + 20 * T); // three groups go by unseen
  EXPECT_EQ(t.p.k, 0u);
  EXPECT_EQ(t.p.picks, 3u);
}

TEST(Fs3dPhase, APickWhosePassWasDroppedIsTakenAtTheNext)
{
  const u64 T = Period(96000, 1000);
  Ticker t(T, 4);
  for (u32 i = 0; i < 8; i++)
    fs3d_phase_tick(&t.p, 1000 + i * T); // picks at i 3 and 7, neither taken
  ASSERT_TRUE(fs3d_is_pick_vsync(&t.p));
  EXPECT_EQ(TakePicks(&t.p), 2u);
}

TEST(Fs3dPhase, ALateInterruptIsTheVsyncItServices)
{
  const u64 T = Period(96000, 1000);
  Ticker t(T, 4);
  fs3d_phase_tick(&t.p, 0 + 1);
  // the handler ran 40% of a frame late; its frame start (stamp less lines)
  // is what the drivers give, so the tick sees the real start
  fs3d_phase_tick(&t.p, T + T * 4 / 10);
  EXPECT_EQ(t.p.k, 1u);
  fs3d_phase_tick(&t.p, 2 * T);
  EXPECT_EQ(t.p.k, 2u);
}

TEST(Fs3dPhase, ClocksAHundredPpmApartNeverDriftOverThreeHours)
{
  const u64 T = Period(96000, 1001);
  Ticker t(T, 4);
  // the encoder runs 100 ppm slow against the period the driver programs
  const long double real = static_cast<long double>(T) * 1.0001L;
  const u64 frames = static_cast<u64>(3 * 3600 * 95.904);
  for (u64 i = 0; i < frames; i++)
    fs3d_phase_tick(&t.p, static_cast<u64>(1000 + i * real));
  EXPECT_EQ(t.p.real, frames - 1);
  EXPECT_EQ(t.p.k, (frames - 1) % 4);
}

TEST(Fs3dPhase, VrrLineRemainderJitterKeepsTheCount)
{
  // 95.904 Hz on 1080p165: 2009 or 2010 lines a frame, the remainder carried
  const u64 line = 5187;
  Ticker t(Period(96000, 1001), 4);
  u64 now = 1000;
  for (u32 i = 0; i < 10000; i++)
  {
    fs3d_phase_tick(&t.p, now);
    ASSERT_EQ(t.p.real, i);
    now += (i % 4 == 3 ? 2011 : 2010) * line;
  }
}

// --- the virtual scanout position ---------------------------------------------

// What DRM's vblank helper makes of a scanout position: the time the frame
// started, in the mode's line time (drm_crtc_vblank_helper_get_vblank_timestamp).
static u64 HelperFrameStart(u64 now, int vpos, int hpos, u32 htotal, u32 clockKhz)
{
  const u64 delta = (static_cast<u64>(vpos) * htotal + hpos) * 1000000ULL / clockKhz;
  return now - delta;
}

TEST(Fs3dScanout, TheHelperLandsOnTheGroupsFirstVsync)
{
  // 1080p24 frame packed: 148.5 MHz, 2750 x 2250; real 96 Hz
  const u32 htotal = 2750, vtotal = 2250, clock = 148500;
  const u64 T = Period(96000, 1000);
  Ticker t(T, 4);
  const u64 t0 = 10 * kNsPerSec;
  for (u32 i = 0; i < 12; i++)
    fs3d_phase_tick(&t.p, t0 + i * T);
  const u64 g0 = fs3d_group_start(&t.p);
  EXPECT_EQ(g0, t0 + 8 * T);
  for (u64 into : {static_cast<u64>(0), T / 3, T, 2 * T + 777, 4 * T - 1000})
  {
    int vpos = 0, hpos = 0;
    fs3d_virtual_pos(&t.p, g0 + into, vtotal, htotal, clock, &vpos, &hpos);
    const u64 start = HelperFrameStart(g0 + into, vpos, hpos, htotal, clock);
    EXPECT_NEAR(static_cast<double>(start), static_cast<double>(g0), 20.0) << into;
    EXPECT_LT(vpos, static_cast<int>(vtotal));
  }
}

TEST(Fs3dScanout, AGroupNotYetCountedFoldsIntoTheOneBefore)
{
  const u64 T = Period(96000, 1000);
  Ticker t(T, 4);
  fs3d_phase_tick(&t.p, 1000);
  int vpos = 0, hpos = 0;
  fs3d_virtual_pos(&t.p, 1000 + 4 * T + 50000, 2250, 2750, 148500, &vpos, &hpos);
  EXPECT_LT(vpos, 10); // 50 us into the next group
}

TEST(Fs3dScanout, LineMappingAgreesWithTimeWhenTheLinesFillThePeriod)
{
  // the real frame: vtotal_r lines of line_ns, exactly the period
  const u32 vtotalR = 2000, n = 4, vtotalV = 2250, htotalV = 2750;
  const u64 lineNs = 5000;
  const u64 T = vtotalR * lineNs;
  // a virtual mode whose frame is the group: its clock from its totals
  const u32 clockV = static_cast<u32>(
      std::llround(static_cast<double>(htotalV) * vtotalV * 1e6 / (n * T)));
  Ticker t(T, n);
  fs3d_phase_tick(&t.p, 0 + 1);
  for (u32 k = 0; k < n; k++)
  {
    for (u32 line : {0u, 1u, 500u, 1999u})
    {
      const u32 expect = LineToVirtual(k, n, line, vtotalR, vtotalV);
      int vpos = 0, hpos = 0;
      fs3d_virtual_pos(&t.p, 1 + k * T + line * lineNs, vtotalV, htotalV, clockV, &vpos,
                       &hpos);
      EXPECT_NEAR(vpos, static_cast<int>(expect), 1) << k << " " << line;
    }
    if (k + 1 < n)
      fs3d_phase_tick(&t.p, 1 + (k + 1) * T);
  }
}

TEST(Fs3dScanout, VblankCountFromTimestampsCountsGroups)
{
  // drm_update_vblank_count with no hardware counter: the elapsed timestamps
  // over the mode's frame duration, rounded. One per group.
  const u32 htotal = 2750, vtotal = 2250, clock = 148500;
  const double framedur = static_cast<double>(htotal) * vtotal * 1e6 / clock;
  const u64 T = Period(96000, 1000);
  Ticker t(T, 4);
  u64 last = 0;
  for (u32 i = 0; i < 400; i++)
  {
    fs3d_phase_tick(&t.p, 1000 + i * T);
    if (!fs3d_is_group_start(&t.p))
      continue;
    int vpos = 0, hpos = 0;
    const u64 now = 1000 + i * T + 30000;
    fs3d_virtual_pos(&t.p, now, vtotal, htotal, clock, &vpos, &hpos);
    const u64 ts = HelperFrameStart(now, vpos, hpos, htotal, clock);
    if (last)
    {
      EXPECT_EQ(std::lround((ts - last) / framedur), 1);
    }
    last = ts;
  }
}

// --- the video window and the GUI on one eye ----------------------------------

TEST(Fs3dWindow, AFramePackedAxisIsTheLeftEyesRegion)
{
  int in[4] = {0, 0, 1919, 2204}, out[4] = {};
  fs3d_axis_to_eye(in, FS3D_EYE_H, FS3D_FP_BLANK, 0, out);
  EXPECT_EQ(out[0], 0);
  EXPECT_EQ(out[1], 0);
  EXPECT_EQ(out[2], 1919);
  EXPECT_EQ(out[3], 1079);
}

TEST(Fs3dWindow, DepthNarrowsTheWindowEitherWay)
{
  int in[4] = {0, 0, 1919, 2204}, out[4] = {};
  fs3d_axis_to_eye(in, FS3D_EYE_H, FS3D_FP_BLANK, 4, out);
  EXPECT_EQ(out[2], 1915);
  fs3d_axis_to_eye(in, FS3D_EYE_H, FS3D_FP_BLANK, -6, out);
  EXPECT_EQ(out[2], 1913);
}

TEST(Fs3dWindow, AnAxisInTheRightEyesRegionMovesUp)
{
  int in[4] = {0, 1125, 1919, 2204}, out[4] = {};
  fs3d_axis_to_eye(in, FS3D_EYE_H, FS3D_FP_BLANK, 0, out);
  EXPECT_EQ(out[1], 0);
  EXPECT_EQ(out[3], 1079);
}

TEST(Fs3dWindow, APlainAxisStaysAsItIs)
{
  int in[4] = {100, 140, 1819, 939}, out[4] = {};
  fs3d_axis_to_eye(in, FS3D_EYE_H, FS3D_FP_BLANK, 0, out);
  for (int i = 0; i < 4; i++)
    EXPECT_EQ(out[i], in[i]);
}

TEST(Fs3dPlane, AFramePackedSurfaceScansOutOneEye)
{
  fs3d_plane o{};
  fs3d_plane_to_eye(0, 2205, 0, 2205, FS3D_EYE_H, FS3D_FP_BLANK, &o);
  EXPECT_TRUE(o.fa);
  EXPECT_EQ(o.src_h, 1080u);
  EXPECT_EQ(o.shift, 1125u);
  EXPECT_EQ(o.dst_y, 0u);
  EXPECT_EQ(o.dst_h, 1080u);
}

TEST(Fs3dPlane, ATwiceAsLargeSurfaceKeepsTheLayout)
{
  fs3d_plane o{};
  fs3d_plane_to_eye(0, 4410, 0, 2205, FS3D_EYE_H, FS3D_FP_BLANK, &o);
  EXPECT_TRUE(o.fa);
  EXPECT_EQ(o.src_h, 2160u);
  EXPECT_EQ(o.shift, 2250u);
}

TEST(Fs3dPlane, AnyOtherPlaneIsScaledIntoTheEyeOnBoth)
{
  fs3d_plane o{};
  fs3d_plane_to_eye(0, 1080, 0, 2205, FS3D_EYE_H, FS3D_FP_BLANK, &o);
  EXPECT_FALSE(o.fa);
  EXPECT_EQ(o.dst_h, 1080u);
  EXPECT_EQ(o.src_h, 1080u);
  fs3d_plane_to_eye(0, 200, 441, 441, FS3D_EYE_H, FS3D_FP_BLANK, &o);
  EXPECT_FALSE(o.fa);
  EXPECT_EQ(o.dst_y, 216u);
  EXPECT_EQ(o.dst_h, 216u);
}

// --- staging to the group start -----------------------------------------------

// A model of the drivers, one real vsync per step. The video frame logic runs
// where fs3d_is_pick_vsync() says, and what it writes goes out (RDMA) at the
// next vsync. A GUI commit writes its table (writing), stages it (pending);
// the handler arms it at a group's last vsync when fs3d_osd_may_arm() allows,
// and it goes out at the next vsync. DRM counts a vblank at each group start.
// A commit that ends at a group's last vsync (fs3d_is_pick_vsync) waits for the next
// vsync, then samples the count; its tail waits for the count to move and
// then frees the old surface. Commits on one crtc follow each other, as the
// commit worker runs them; some span a vsync, the handler running mid-write.
TEST(Fs3dStaging, FramesAndGuiTablesLandOnlyAtGroupStarts)
{
  const u32 n = 4;
  Ticker t(1000, n);
  std::mt19937 rng(11);
  std::uniform_int_distribution<int> coin(0, 5);

  int picked = -1, shownFrame = -1, nextFrame = 0;
  u32 frameSince = 0;
  bool pending = false, writing = false, armedNow = false;
  int stagedTable = 0, armedTable = 0, shownTable = 0, tableId = 0;
  u32 vblank = 0;
  enum
  {
    IDLE,
    WRITING_ACROSS, // began last interval, ends after this vsync's handlers
    WAIT_SAMPLE,    // ended at a group's last vsync: samples after the next
    WAITING,        // sampled; waits for the count to move
  } commit = IDLE;
  u32 sampled = 0;
  int waitTable = 0, landed = 0;

  auto endCommit = [&]() {
    writing = false;
    pending = true;
    stagedTable = waitTable = ++tableId;
    if (fs3d_is_pick_vsync(&t.p))
      commit = WAIT_SAMPLE;
    else
    {
      sampled = vblank;
      commit = WAITING;
    }
  };

  for (u32 i = 0; i < 20000; i++)
  {
    fs3d_phase_tick(&t.p, 1000 + i * 1000);
    // what the last handlers wrote goes out at this vsync
    if (picked >= 0)
    {
      ASSERT_EQ(t.p.k, 0u) << "a frame started off a group start";
      if (shownFrame >= 0)
      {
        ASSERT_EQ(frameSince, n) << "a frame not shown to a whole group";
      }
      shownFrame = picked;
      frameSince = 0;
      picked = -1;
    }
    if (shownFrame >= 0)
      frameSince++;
    if (armedNow)
    {
      ASSERT_EQ(t.p.k, 0u) << "a GUI table went out off a group start";
      shownTable = armedTable;
      armedNow = false;
    }
    if (fs3d_is_group_start(&t.p))
      vblank++;
    if (commit == WAIT_SAMPLE)
    {
      sampled = vblank;
      commit = WAITING;
    }
    else if (commit == WAITING && vblank != sampled)
    {
      ASSERT_EQ(shownTable, waitTable) << "a commit's surface freed before its table went out";
      landed++;
      commit = IDLE;
    }
    // this vsync's handlers
    if (fs3d_is_pick_vsync(&t.p))
      picked = nextFrame++;
    if (fs3d_osd_may_arm(&t.p, pending, writing))
    {
      armedTable = stagedTable;
      pending = false;
      armedNow = true;
    }
    // process context until the next vsync
    if (commit == WRITING_ACROSS)
      endCommit();
    else if (commit == IDLE && coin(rng) == 0)
    {
      writing = true;
      if (coin(rng) < 2)
        commit = WRITING_ACROSS;
      else
        endCommit();
    }
  }
  EXPECT_GT(landed, 500);
  EXPECT_GT(nextFrame, 4900);
}

TEST(Fs3dStaging, ATableIsNeverArmedWhileACommitWritesIt)
{
  Ticker t(1000, 4);
  for (u32 i = 0; i < 8; i++)
  {
    fs3d_phase_tick(&t.p, i * 1000);
    EXPECT_FALSE(fs3d_osd_may_arm(&t.p, true, true));
    EXPECT_EQ(fs3d_osd_may_arm(&t.p, true, false), t.p.k == 3);
    EXPECT_FALSE(fs3d_osd_may_arm(&t.p, false, false));
  }
}

} // namespace

TEST(Fs3dCommit, TheSameRatesAgainChangeNothingWhileVrrRuns)
{
  fs3d_rates r{};
  ASSERT_TRUE(fs3d_film_rates(FS3D_BASE_FAST, 24, true, &r));
  fs3d_rates again = r;
  EXPECT_TRUE(fs3d_rates_equal(&r, &again));
  // game VRR still at the emulation's rate: a client's commit of the same mode
  const bool armed = fs3d_vrr_armed(true, true, static_cast<int>(r.vrr_rate), r.vrr_frac,
                                    r.vrr_rate, r.vrr_frac);
  EXPECT_TRUE(armed);
  EXPECT_TRUE(fs3d_commit_unchanged(true, true, armed));
}

TEST(Fs3dCommit, AReplugThatTookVrrDownEntersAgain)
{
  fs3d_rates r{};
  ASSERT_TRUE(fs3d_film_rates(FS3D_BASE_FAST, 24, true, &r));
  // the output disable stopped VRR and left vrr_mode at game: not armed
  const bool armed = fs3d_vrr_armed(false, true, static_cast<int>(r.vrr_rate), r.vrr_frac,
                                    r.vrr_rate, r.vrr_frac);
  EXPECT_FALSE(armed);
  EXPECT_FALSE(fs3d_commit_unchanged(true, true, armed));
}

TEST(Fs3dCommit, VrrAtAnotherRateOrModeIsNotTheEmulations)
{
  fs3d_rates r{};
  ASSERT_TRUE(fs3d_film_rates(FS3D_BASE_120, 24, false, &r));
  EXPECT_FALSE(fs3d_vrr_armed(true, true, static_cast<int>(r.vrr_rate) + 100, false,
                              r.vrr_rate, false));
  EXPECT_FALSE(fs3d_vrr_armed(true, false, static_cast<int>(r.vrr_rate), false, r.vrr_rate,
                              false));
  EXPECT_FALSE(fs3d_vrr_armed(true, true, static_cast<int>(r.vrr_rate), true, r.vrr_rate,
                              false));
  // no VRR asked for: armed exactly while VRR is off
  EXPECT_TRUE(fs3d_vrr_armed(false, false, 0, false, 0, false));
  EXPECT_FALSE(fs3d_vrr_armed(true, true, 9600, false, 0, false));
}

TEST(Fs3dCommit, ANewFilmRateOrAStoppedVideoEntersAgain)
{
  fs3d_rates a{}, b{};
  ASSERT_TRUE(fs3d_film_rates(FS3D_BASE_FAST, 24, true, &a));
  ASSERT_TRUE(fs3d_film_rates(FS3D_BASE_FAST, 24, false, &b));
  EXPECT_FALSE(fs3d_rates_equal(&a, &b));
  EXPECT_FALSE(fs3d_commit_unchanged(true, false, true));
  EXPECT_FALSE(fs3d_commit_unchanged(false, true, true));
}

// pic_probe's shown-pts rule: fed once per real vsync with the 90 kHz pts of
// what the video layer holds after that vsync's frame logic (or after it was
// skipped).
TEST(PicProbe, WithRdmaTheVsyncShowsWhatTheOneBeforeChose)
{
  fs3d_pic_track t{};
  // nothing chosen before: nothing on screen yet
  EXPECT_EQ(fs3d_pic_shown(&t, true, 9000), 0u);
  // 2D, a new frame every vsync: each shows one vsync after it was chosen
  for (u32 i = 1; i <= 5; ++i)
    EXPECT_EQ(fs3d_pic_shown(&t, true, 9000 + i * 3754), 9000 + (i - 1) * 3754) << i;
  // stopped: the last frame shows one more vsync, then none
  EXPECT_EQ(fs3d_pic_shown(&t, true, 0), 9000u + 5 * 3754);
  EXPECT_EQ(fs3d_pic_shown(&t, true, 0), 0u);
}

TEST(PicProbe, WithoutRdmaTheVsyncShowsWhatItChose)
{
  fs3d_pic_track t{};
  EXPECT_EQ(fs3d_pic_shown(&t, false, 9000), 9000u);
  EXPECT_EQ(fs3d_pic_shown(&t, false, 12754), 12754u);
}

TEST(PicProbe, EachPassCountsByHowItsOwnWritesWentOut)
{
  // the pass's own commit mode decides when its choice shows: RDMA at the next
  // vsync, direct at its own; a vsync whose pass did not run counts as RDMA
  // (nothing written: what was chosen before stays on)
  fs3d_pic_track t{};
  EXPECT_EQ(fs3d_pic_shown(&t, false, 9000), 9000u);   // direct: live now
  EXPECT_EQ(fs3d_pic_shown(&t, true, 12754), 9000u);   // RDMA: next vsync
  EXPECT_EQ(fs3d_pic_shown(&t, true, 12754), 12754u);  // a pass that did not run
  EXPECT_EQ(fs3d_pic_shown(&t, false, 16508), 16508u); // direct again
  EXPECT_EQ(fs3d_pic_shown(&t, true, 16508), 16508u);  // dropped after a direct pass
  EXPECT_EQ(fs3d_pic_shown(&t, true, 20262), 16508u);
  EXPECT_EQ(fs3d_pic_shown(&t, true, 20262), 20262u);
}

TEST(PicProbe, EmulatingThePictureChangesOnlyAtAGroupsFirstVsync)
{
  // N = 4: the frame logic runs at k = 3 only, so the layer's frame changes
  // there; every other vsync (dropped passes alike) feeds the same frame again
  constexpr u32 kN = 4;
  fs3d_pic_track t{};
  u32 held = 0, lastShown = 0;
  for (u32 v = 0; v < 6 * kN; ++v)
  {
    const u32 k = v % kN;
    if (k == kN - 1)
      held = 9000 + (v / kN + 1) * 3754;
    const u32 shown = fs3d_pic_shown(&t, true, held);
    if (v > 0 && shown != lastShown)
    {
      EXPECT_EQ(k, 0u) << "picture changed at k " << k << ", vsync " << v;
    }
    lastShown = shown;
  }
  // and it did change, once per group: the sixth group's frame, chosen at the
  // last vsync, shows from the next one
  EXPECT_EQ(lastShown, 9000u + 5 * 3754);
}

TEST(Fs3dCommit, ANewColourOnTheSameBaseSetsTheBaseAgain)
{
  // hdmi_colorspace 1 YUV422, 2 YUV444; hdmi_color_depth 5 10-bit, 6 12-bit
  constexpr u32 k422 = 1, k444 = 2, k10 = 5, k12 = 6;
  // Dolby Vision's 12-bit 4:2:2 on the link, the next film HDR10 at 10-bit 4:4:4
  EXPECT_FALSE(fs3d_still_seamless(true, false, k422, k12, k444, k10));
  EXPECT_FALSE(fs3d_still_seamless(true, false, k444, k10, k422, k12));
  // the colour it runs: kept
  EXPECT_TRUE(fs3d_still_seamless(true, false, k444, k10, k444, k10));
  // held between two films: the link stays as it is
  EXPECT_TRUE(fs3d_still_seamless(true, true, k422, k12, k444, k10));
  // not seamless to begin with: a mode set either way
  EXPECT_FALSE(fs3d_still_seamless(false, false, k444, k10, k444, k10));
}

// Dolby Vision under the emulation (owner, 2026-11-24): the pipeline plays the
// film as on any mode. When Dolby Vision itself goes out, the base is chosen so
// that the sink carries it; refused only when no base runs the film and carries
// it. amdv's output modes: 0 IPT, 1 IPT tunnel, 2 HDR10, 3 SDR10, 4 SDR8,
// 5 bypass.
namespace
{
constexpr u32 kIpt = 0, kTunnel = 1, kHdr10 = 2, kSdr10 = 3, kSdr8 = 4, kBypass = 5;
const fs3d_dv_sink kLlUpTo60{true, true, false, false};
const fs3d_dv_sink kLlOver60{true, true, false, true};
const fs3d_dv_sink kBothOver60{true, true, true, true};
const fs3d_dv_sink kNoDv{false, false, false, false};

// the box's TV: game VRR 40-165 Hz, the fast 1080p165, 1080p120 and 1080p60
const fs3d_sink kTv{false, 40, 165, 165, true, true};

fs3d_dv_need Need(bool enabled, u32 target, bool ll, const fs3d_dv_sink& sink)
{
  return fs3d_dv_need{fs3d_dv_goes_out(enabled, target), ll, sink};
}

// The plan's choice as fs3d_plan_sink makes it from the pure parts (the
// timing checks after it, VRR line count and lens window, have their own
// tests): the bases, which of them run the film, the one that carries it.
struct Choice
{
  int index;
  fs3d_base base;
  fs3d_rates rates;
  bool dvRefused;
};

Choice Plan(const fs3d_sink& sink, const fs3d_dv_need* need, u32 nominalHz, bool frac)
{
  fs3d_base bases[FS3D_MAX_BASES]{};
  fs3d_rates rates[FS3D_MAX_BASES]{};
  bool runs[FS3D_MAX_BASES]{};
  const int n = fs3d_bases(&sink, need && need->out, bases);
  for (int i = 0; i < n; i++)
    runs[i] = fs3d_fit_rates(bases[i].kind, nominalHz, frac, &sink, bases[i].hz, &rates[i]);
  Choice c{};
  c.index = fs3d_choose_base(bases, runs, n, need, &c.dvRefused);
  if (c.index >= 0)
  {
    c.base = bases[c.index];
    c.rates = rates[c.index];
  }
  return c;
}
} // namespace

TEST(Fs3dDolbyVision, WithoutDolbyVisionOnlyTodaysBaseIsTried)
{
  fs3d_base b[FS3D_MAX_BASES]{};
  ASSERT_EQ(fs3d_bases(&kTv, false, b), 1);
  EXPECT_EQ(b[0].kind, FS3D_BASE_FAST);
  // 1080p60 is a base for Dolby Vision only: a sink with nothing faster has
  // no emulation without it
  const fs3d_sink only60{false, 40, 60, 0, false, true};
  EXPECT_EQ(fs3d_bases(&only60, false, b), 0);
  ASSERT_EQ(fs3d_bases(&only60, true, b), 1);
  EXPECT_EQ(b[0].kind, FS3D_BASE_60);
  // a 3D TV or no game VRR: none, Dolby Vision or not
  const fs3d_sink tv3d{true, 40, 165, 165, true, true};
  EXPECT_EQ(fs3d_bases(&tv3d, true, b), 0);
  const fs3d_sink noVrr{false, 0, 0, 165, true, true};
  EXPECT_EQ(fs3d_bases(&noVrr, true, b), 0);
}

TEST(Fs3dDolbyVision, WithDolbyVisionTodaysBaseComesFirstThenTheCtaOnesFastestFirst)
{
  fs3d_base b[FS3D_MAX_BASES]{};
  ASSERT_EQ(fs3d_bases(&kTv, true, b), 3);
  EXPECT_EQ(b[0].kind, FS3D_BASE_FAST);
  EXPECT_EQ(b[0].hz, 165u);
  EXPECT_TRUE(b[0].vesa);
  EXPECT_EQ(b[1].kind, FS3D_BASE_120);
  EXPECT_FALSE(b[1].vesa);
  EXPECT_EQ(b[2].kind, FS3D_BASE_60);
  EXPECT_EQ(b[2].hz, 60u);
  EXPECT_FALSE(b[2].vesa);
}

TEST(Fs3dDolbyVision, LowLatencyAbove60HzStaysOnTheFastBase)
{
  const fs3d_dv_need need = Need(true, kIpt, true, kLlOver60);
  const Choice c = Plan(kTv, &need, 24, true);
  ASSERT_EQ(c.index, 0);
  EXPECT_EQ(c.base.kind, FS3D_BASE_FAST);
  EXPECT_EQ(c.rates.n, 4u);
}

TEST(Fs3dDolbyVision, TheStandardTunnelMovesToACtaBase)
{
  // the standard tunnel is signalled by the CTA VIC: not on the VESA 165 Hz
  const fs3d_dv_need need = Need(true, kTunnel, false, kBothOver60);
  const Choice c = Plan(kTv, &need, 24, true);
  ASSERT_GE(c.index, 0);
  EXPECT_EQ(c.base.kind, FS3D_BASE_120);
  EXPECT_EQ(c.rates.n, 4u);
  EXPECT_EQ(c.rates.vrr_rate, 9600u); // 95.904 Hz on the 119.88 Hz twin
  EXPECT_TRUE(c.rates.base_frac);
}

TEST(Fs3dDolbyVision, DolbyVisionUpTo60HzRunsTheFilmAtTwiceOn1080p60)
{
  const fs3d_dv_need need = Need(true, kIpt, true, kLlUpTo60);
  const Choice c = Plan(kTv, &need, 24, true);
  ASSERT_GE(c.index, 0);
  EXPECT_EQ(c.base.kind, FS3D_BASE_60);
  EXPECT_EQ(c.rates.n, 2u);
  EXPECT_EQ(c.rates.vrr_rate, 4800u); // 47.952 Hz on the 59.94 Hz twin
  EXPECT_TRUE(c.rates.base_frac);
  EXPECT_FALSE(c.rates.vrr_frac);
  EXPECT_EQ(fs3d_period_ns(&c.rates), Period(48000, 1001));

  // 25 and 30 fps alike: 50 and 60 Hz
  EXPECT_EQ(Plan(kTv, &need, 25, false).rates.vrr_rate, 5000u);
  EXPECT_EQ(Plan(kTv, &need, 30, false).rates.vrr_rate, 6000u);
}

TEST(Fs3dDolbyVision, RefusedOnlyWhenNoBaseRunsTheFilmAndCarriesIt)
{
  // up to 60 Hz only, and the VRR range not reaching 48 Hz: 1080p60 cannot
  // run the film; the faster bases could, but cannot carry the Dolby Vision
  const fs3d_sink tv50{false, 50, 165, 165, true, true};
  const fs3d_dv_need upTo60 = Need(true, kIpt, true, kLlUpTo60);
  Choice c = Plan(tv50, &upTo60, 24, true);
  EXPECT_EQ(c.index, -1);
  EXPECT_TRUE(c.dvRefused);
  // a 50 or 60 fps film needs at least 100 Hz: never on 1080p60
  c = Plan(kTv, &upTo60, 60, false);
  EXPECT_EQ(c.index, -1);
  EXPECT_TRUE(c.dvRefused);
  // a sink without Dolby Vision, amdv sending it anyway
  const fs3d_dv_need noDv = Need(true, kIpt, true, kNoDv);
  c = Plan(kTv, &noDv, 24, true);
  EXPECT_EQ(c.index, -1);
  EXPECT_TRUE(c.dvRefused);
  // the tunnel amdv uses not taken by the sink
  const fs3d_dv_need stdOnLl = Need(true, kTunnel, false, kLlOver60);
  EXPECT_EQ(Plan(kTv, &stdOnLl, 24, true).index, -1);
}

TEST(Fs3dDolbyVision, ToneMappedOutputPlaysOnTodaysBase)
{
  // a Dolby Vision film with the global tone mapping on: amdv outputs SDR or
  // HDR10, which any base carries
  for (u32 target : {kHdr10, kSdr10, kSdr8})
  {
    const fs3d_dv_need need = Need(true, target, true, kLlUpTo60);
    EXPECT_FALSE(need.out) << target;
    const Choice c = Plan(kTv, &need, 24, true);
    EXPECT_EQ(c.base.kind, FS3D_BASE_FAST) << target;
    EXPECT_FALSE(c.dvRefused) << target;
  }
}

TEST(Fs3dDolbyVision, BypassAndNoDolbyVisionAreNotDolbyVision)
{
  // amdv enabled but bypassing (an SDR or MVC film): not Dolby Vision going out
  EXPECT_FALSE(fs3d_dv_goes_out(true, kBypass));
  // amdv disabled: whatever its last target
  EXPECT_FALSE(fs3d_dv_goes_out(false, kIpt));
  EXPECT_TRUE(fs3d_dv_goes_out(true, kIpt));
  EXPECT_TRUE(fs3d_dv_goes_out(true, kTunnel));
  const fs3d_dv_need bypass = Need(true, kBypass, true, kNoDv);
  EXPECT_EQ(Plan(kTv, &bypass, 24, true).base.kind, FS3D_BASE_FAST);
  EXPECT_EQ(Plan(kTv, nullptr, 24, true).base.kind, FS3D_BASE_FAST);
}

TEST(Fs3dDolbyVision, TheBaseTakesItOnlyWithTheSinksTunnelAndRate)
{
  EXPECT_TRUE(fs3d_dv_takes_base(&kLlOver60, true, 165, true));
  EXPECT_FALSE(fs3d_dv_takes_base(&kLlUpTo60, true, 165, true));
  EXPECT_TRUE(fs3d_dv_takes_base(&kLlUpTo60, true, 60, false));
  EXPECT_FALSE(fs3d_dv_takes_base(&kBothOver60, false, 165, true));
  EXPECT_TRUE(fs3d_dv_takes_base(&kBothOver60, false, 120, false));
  EXPECT_FALSE(fs3d_dv_takes_base(&kNoDv, true, 60, false));
}

TEST(Fs3dCapability, RatesFitUnderTheBasesOwnRate)
{
  // 4 x 24 is above 1080p60: the next even N down
  fs3d_rates r{};
  ASSERT_TRUE(fs3d_fit_rates(FS3D_BASE_60, 24, false, &kTv, 60, &r));
  EXPECT_EQ(r.n, 2u);
  EXPECT_FALSE(fs3d_fit_rates(FS3D_BASE_60, 50, false, &kTv, 60, &r));
}

namespace
{

// clocks per output line of a 1080p165 base on a 666.67 MHz VPU
constexpr u32 kLineClocks = 3456;

struct Reduce
{
  u32 h = 0, v = 0, rounds = 0;
};

Reduce FitCore1(u32 srcW, u32 srcH, u32 outW, u32 outH)
{
  Reduce r;
  while (fs3d_core1_reduce(srcW, srcH, outW, outH, kLineClocks, &r.h, &r.v) && r.rounds < 4)
    r.rounds++;
  return r;
}

} // namespace

TEST(Fs3dCore1, A4kPictureIsHalvedOnBothAxesAtOnce)
{
  for (u32 outH : {1080u, 804u})
  {
    const Reduce r = FitCore1(3840, outH * 2, 1920, outH);
    EXPECT_EQ(r.h, 1u);
    EXPECT_EQ(r.v, 1u);
    EXPECT_EQ(r.rounds, 1u);
  }
  const Reduce wide = FitCore1(4096, 2160, 1920, 1012);
  EXPECT_EQ(wide.h, 1u);
  EXPECT_EQ(wide.v, 1u);
}

TEST(Fs3dCore1, APictureThatFitsIsLeftWhole)
{
  const Reduce r = FitCore1(1920, 1080, 1920, 1080);
  EXPECT_EQ(r.h + r.v, 0u);
}

TEST(Fs3dCore1, OnlyTheAxisThatIsTwiceItsOutputIsHalved)
{
  const Reduce sbs = FitCore1(1920, 2160, 1920, 1080);
  EXPECT_EQ(sbs.h, 0u);
  EXPECT_EQ(sbs.v, 1u);
  const Reduce tab = FitCore1(3840, 1080, 1920, 1080);
  EXPECT_EQ(tab.h, 1u);
  EXPECT_EQ(tab.v, 0u);
}

TEST(Fs3dCore1, AZoomedPictureLosesTheVerticalAxisFirst)
{
  const Reduce r = FitCore1(3200, 1800, 1920, 1080);
  EXPECT_EQ(r.h, 0u);
  EXPECT_EQ(r.v, 1u);
}

TEST(Fs3dCore1, NothingIsAskedWithoutAnOutputOrAClock)
{
  u32 h = 0, v = 0;
  EXPECT_FALSE(fs3d_core1_reduce(3840, 2160, 0, 1080, kLineClocks, &h, &v));
  EXPECT_FALSE(fs3d_core1_reduce(3840, 2160, 1920, 1080, 0, &h, &v));
}

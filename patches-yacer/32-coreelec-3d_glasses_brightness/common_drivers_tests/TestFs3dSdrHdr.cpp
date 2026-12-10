// SDR sent as HDR10 in frame-sequential 3D: what the driver accepts, and the
// gain and matrix it programs.

#include "fs3d_sdr_hdr.h"

#include <cmath>

#include <gtest/gtest.h>

namespace
{
const int TO2020[9] = {1285, 674, 89, 142, 1883, 23, 34, 180, 1834};

// the white, in nits, the conversion gives SDR white on one BT.2020 channel
double Nits(const fs3d_sdr_hdr& v, int row)
{
  int m[9];
  fs3d_sdr_hdr_matrix(&v, TO2020, m);
  const double share = (m[3 * row] + m[3 * row + 1] + m[3 * row + 2]) / 2048.0;
  return share * fs3d_sdr_hdr_ootf(v.white) * 10000.0 / FS3D_SDR_HDR_OOTF_ONE;
}
} // namespace

TEST(Fs3dSdrHdr, TakesAWhiteWithItsSharesOrOff)
{
  fs3d_sdr_hdr v{};
  ASSERT_TRUE(fs3d_sdr_hdr_parse("1018 965 878 1000\n", &v));
  EXPECT_EQ(v.white, 1018U);
  EXPECT_EQ(v.gain[1], 878U);
  ASSERT_TRUE(fs3d_sdr_hdr_parse("0\n", &v));
  EXPECT_EQ(v.white, 0U);
  for (const char* text : {"", "1", "99 1000 1000 1000", "10001 1000 1000 1000",
                           "1000 1001 1000 1000", "1000 1000 249 1000", "1000 1000 1000",
                           "1000 1000 1000 1000 1", "x"})
    EXPECT_FALSE(fs3d_sdr_hdr_parse(text, &v)) << text;
}

TEST(Fs3dSdrHdr, TakesAMultiplierAndACapForTheGraphicsToo)
{
  fs3d_sdr_hdr v{};
  ASSERT_TRUE(fs3d_sdr_hdr_parse("1018 965 878 1000 5567 1740\n", &v));
  EXPECT_EQ(v.white, 1018U);
  EXPECT_EQ(v.gfx, 5567U);
  EXPECT_EQ(v.cap, 1740U);
  // left out, they keep the conversion's own gain
  ASSERT_TRUE(fs3d_sdr_hdr_parse("1018 965 878 1000\n", &v));
  EXPECT_EQ(v.gfx, 0U);
  // no upper limit on the multiplier: the cap bounds what it gives
  ASSERT_TRUE(fs3d_sdr_hdr_parse("1018 965 878 1000 4000000000 1740\n", &v));
  EXPECT_EQ(fs3d_sdr_hdr_gfx_gain(16, &v), 89U);
  for (const char* text : {"1018 965 878 1000 5567", "1018 965 878 1000 999 1740",
                           "1018 965 878 1000 5567 99",
                           "1018 965 878 1000 5567 10001", "1018 965 878 1000 5567 1740 7"})
    EXPECT_FALSE(fs3d_sdr_hdr_parse(text, &v)) << text;
}

TEST(Fs3dSdrHdr, TheGraphicsGainIsTheirOwnTimesTheMultiplierUnderTheCap)
{
  fs3d_sdr_hdr v{1018, {1000, 1000, 1000}, 0, 0};
  // none asked: the conversion's own gain, whatever it is
  EXPECT_EQ(fs3d_sdr_hdr_gfx_gain(16, &v), 16U);
  EXPECT_EQ(fs3d_sdr_hdr_gfx_gain(40, &v), 40U);
  // the multiplier scales each entry of the conversion's own (its flat 16: 312.5 nits)
  v.gfx = 2500;
  v.cap = 10000;
  EXPECT_EQ(fs3d_sdr_hdr_gfx_gain(16, &v), 40U);
  EXPECT_EQ(fs3d_sdr_hdr_gfx_gain(20, &v), 50U);
  // under the cap, the whole step below it: 1740 nits is 89.1 of 512
  v.gfx = 10000;
  v.cap = 1740;
  EXPECT_EQ(fs3d_sdr_hdr_gfx_gain(16, &v), 89U);
  EXPECT_LE(89U * 10000U, 1740U * FS3D_SDR_HDR_OOTF_ONE);
  // a cap under the conversion's own never darkens the graphics
  v.cap = 200;
  EXPECT_EQ(fs3d_sdr_hdr_gfx_gain(16, &v), 16U);
}

TEST(Fs3dSdrHdr, GivesTheAskedWhiteExactly)
{
  for (const u32 white : {100U, 312U, 1018U, 1739U, 10000U})
  {
    const fs3d_sdr_hdr v{white, {1000, 1000, 1000}, 0, 0};
    for (int row = 0; row < 3; ++row)
      EXPECT_NEAR(Nits(v, row), white, white * 0.003 + 1.0) << white << " " << row;
  }
}

TEST(Fs3dSdrHdr, TheOotfStepIsNeverBelowTheWhiteAndItsMatrixNeverGrows)
{
  for (u32 white = 100; white <= 10000; ++white)
  {
    EXPECT_GE(fs3d_sdr_hdr_ootf(white) * 10000U, white * FS3D_SDR_HDR_OOTF_ONE);
    EXPECT_LE(fs3d_sdr_hdr_ootf(white), 4095U);
    const fs3d_sdr_hdr v{white, {1000, 1000, 1000}, 0, 0};
    int m[9];
    fs3d_sdr_hdr_matrix(&v, TO2020, m);
    for (int i = 0; i < 9; ++i)
      ASSERT_LE(m[i], TO2020[i]);
  }
}

TEST(Fs3dSdrHdr, SharesScaleTheBt2020Rows)
{
  const fs3d_sdr_hdr v{1018, {950, 870, 1000}, 0, 0};
  EXPECT_NEAR(Nits(v, 0), 1018 * 0.95, 4.0);
  EXPECT_NEAR(Nits(v, 1), 1018 * 0.87, 4.0);
  EXPECT_NEAR(Nits(v, 2), 1018, 4.0);
}

TEST(Fs3dSdrHdr, TheVideoIsDecodedWithBt1886)
{
  for (int i = 0; i < FS3D_SDR_HDR_EOTF_SIZE; ++i)
  {
    const double signal = i <= 16 ? i / 1024.0 : (i - 14) / 128.0;
    const int code = fs3d_sdr_hdr_eotf[i];
    const double light = code ? (1.0 + (code & 16383) / 16384.0) * std::ldexp(1.0, (code >> 14) - 32) : 0.0;
    EXPECT_NEAR(light, std::pow(signal, 2.4), std::pow(signal, 2.4) * 1e-4 + 1e-9) << i;
    if (i)
    {
      EXPECT_GT(code, fs3d_sdr_hdr_eotf[i - 1]);
    }
  }
}

TEST(Fs3dSdrHdr, OnlySdrPicturesAreConverted)
{
  // BT.709 SDR, BT.2020 SDR, a vframe without a description, no picture yet
  for (const u32 sdr : {0x21010101u, 0x21090e09u, 0x20000000u, 0xffffffffu})
    EXPECT_TRUE(fs3d_sdr_hdr_source(sdr)) << std::hex << sdr;
  // PQ, HLG, HDR10+, CUVA
  for (const u32 hdr : {0x21091009u, 0x21091209u, 0x21093009u, 0xa1091009u, 0xa1010101u})
    EXPECT_FALSE(fs3d_sdr_hdr_source(hdr)) << std::hex << hdr;
}


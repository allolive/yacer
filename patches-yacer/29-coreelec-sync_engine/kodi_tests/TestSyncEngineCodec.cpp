/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "utils/AMLSyncEngine.h"

#include <gtest/gtest.h>

using namespace AMLSyncEngine;
using T = CAEStreamInfo::DataType;

// yse_shm.h enum yse_codec, as the engine and its plugin number "Audio Codec"
TEST(SyncEngineCodec, NumberedAsTheEngineReadsThem)
{
  EXPECT_EQ(CODEC_STEREO_PCM, 0u);
  EXPECT_EQ(CODEC_DTS_RAW_MODE, 1u);
  EXPECT_EQ(CODEC_DOLBY_DIGITAL, 2u);
  EXPECT_EQ(CODEC_DTS, 3u);
  EXPECT_EQ(CODEC_DD_PLUS, 4u);
  EXPECT_EQ(CODEC_DTS_HD, 5u);
  EXPECT_EQ(CODEC_MULTI_CHANNEL_LPCM, 6u);
  EXPECT_EQ(CODEC_TRUEHD, 7u);
  EXPECT_EQ(CODEC_DTS_HD_MA, 8u);
  EXPECT_EQ(CODEC_HIGH_SR_STEREO_LPCM, 9u);
  EXPECT_EQ(CODEC_COUNT, 10u);
}

// the switch this replaced in CAESinkALSA::Initialize, case by case
TEST(SyncEngineCodec, PassthroughNamesTheBitstream)
{
  EXPECT_EQ(CodecFor(T::STREAM_TYPE_AC3, true, 2), CODEC_DOLBY_DIGITAL);
  EXPECT_EQ(CodecFor(T::STREAM_TYPE_DTS_512, true, 2), CODEC_DTS);
  EXPECT_EQ(CodecFor(T::STREAM_TYPE_DTS_1024, true, 2), CODEC_DTS);
  EXPECT_EQ(CodecFor(T::STREAM_TYPE_DTS_2048, true, 2), CODEC_DTS);
  EXPECT_EQ(CodecFor(T::STREAM_TYPE_DTSHD_CORE, true, 2), CODEC_DTS);
  EXPECT_EQ(CodecFor(T::STREAM_TYPE_DTSHD, true, 8), CODEC_DTS_HD);
  EXPECT_EQ(CodecFor(T::STREAM_TYPE_EAC3, true, 2), CODEC_DD_PLUS);
  EXPECT_EQ(CodecFor(T::STREAM_TYPE_DTSHD_MA, true, 8), CODEC_DTS_HD_MA);
  EXPECT_EQ(CodecFor(T::STREAM_TYPE_TRUEHD, true, 8), CODEC_TRUEHD);
  // a type the switch had no case for kept the PCM default
  EXPECT_EQ(CodecFor(T::STREAM_TYPE_NULL, true, 2), CODEC_STEREO_PCM);
  EXPECT_EQ(CodecFor(T::STREAM_TYPE_NULL, true, 8), CODEC_MULTI_CHANNEL_LPCM);
}

TEST(SyncEngineCodec, PcmByChannelCountWhateverTheStreamType)
{
  EXPECT_EQ(CodecFor(T::STREAM_TYPE_TRUEHD, false, 2), CODEC_STEREO_PCM);
  EXPECT_EQ(CodecFor(T::STREAM_TYPE_TRUEHD, false, 3), CODEC_MULTI_CHANNEL_LPCM);
  EXPECT_EQ(CodecFor(T::STREAM_TYPE_NULL, false, 1), CODEC_STEREO_PCM);
  EXPECT_EQ(CodecFor(T::STREAM_TYPE_NULL, false, 8), CODEC_MULTI_CHANNEL_LPCM);
}

TEST(SyncEngineCodec, OnlyTheEnginesCardIsTheEngine)
{
  EXPECT_TRUE(IsEngineDevice("hdmi:CARD=YSE,DEV=0"));
  EXPECT_TRUE(IsEngineDevice("ALSA:hdmi:CARD=YSE,DEV=0"));
  EXPECT_TRUE(IsEngineDevice("ALSA:hdmi:CARD=YSE,DEV=0|Yacer Sync Engine"));
  EXPECT_TRUE(IsEngineDevice("sysdefault:CARD=YSE"));
  // the AML card's own devices never reach the engine's step
  EXPECT_FALSE(IsEngineDevice("hdmi:CARD=AMLAUGESOUND,DEV=0"));
  EXPECT_FALSE(IsEngineDevice("surround71:CARD=AMLAUGESOUND,DEV=0"));
  EXPECT_FALSE(IsEngineDevice("hdmi:CARD=YSEX,DEV=0"));
  EXPECT_FALSE(IsEngineDevice("surround71:CARD=Loopback,DEV=0"));
  EXPECT_FALSE(IsEngineDevice(""));
}

// ALSA's default, while it is the engine's plugin (the yse package's
// pcm.!default, "Default (YSE, HDMI)" in Kodi's list), in every form Kodi
// passes it: the sink's name, the setting's id and the setting's value
TEST(SyncEngineCodec, TheDefaultIsTheEngineWhileItIsThePlugin)
{
  for (const char* d : {"default", "ALSA:default", "ALSA:default|Default (YSE, HDMI)"})
  {
    EXPECT_TRUE(IsEngineDevice(d, true)) << d;
    EXPECT_FALSE(IsEngineDevice(d, false)) << d << ": another default (a user's asound.conf)";
  }
  // only the default itself: the AML card's devices and its old default stay
  // its own, whatever the default is
  for (const char* d : {"default:CARD=AMLAUGESOUND", "ALSA:@|Default (AML-AUGESOUND Analog)",
                        "ALSA:sysdefault:CARD=AMLAUGESOUND|AML-AUGESOUND", "ALSA:defaults", "PULSE:Default",
                        "PULSE:Default|Bluetooth Audio (PULSEAUDIO)", ""})
    EXPECT_FALSE(IsEngineDevice(d, true)) << d;
  // the engine's card is the engine either way
  EXPECT_TRUE(IsEngineDevice("ALSA:hdmi:CARD=YSE,DEV=0|YSE, HDMI", false));
  EXPECT_TRUE(IsEngineDevice("ALSA:hdmi:CARD=YSE,DEV=0|YSE, HDMI", true));
}

// without ALSA (this test's build) no default is the engine's
TEST(SyncEngineCodec, WithoutAlsaTheDefaultIsNotTheEngine)
{
  EXPECT_FALSE(DefaultIsEngine());
  EXPECT_FALSE(IsEngineDevice("default"));
}

TEST(SyncEngineCodec, OnlyBitstreamsAreDecoded)
{
  for (uint32_t c = 0; c < CODEC_COUNT; ++c)
  {
    const bool pcm = c == CODEC_STEREO_PCM || c == CODEC_MULTI_CHANNEL_LPCM ||
                     c == CODEC_HIGH_SR_STEREO_LPCM || c == CODEC_DTS_RAW_MODE;
    EXPECT_EQ(IsBitstream(static_cast<Codec>(c)), !pcm) << c;
  }
}

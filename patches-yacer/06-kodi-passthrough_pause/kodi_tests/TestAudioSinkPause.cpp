/*
 *  Copyright (C) 2026 Team CoreELEC
 *  This file is part of CoreELEC - https://coreelec.org
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// A flush keeps the pause of the stream it flushes (06_14). The real CAudioSinkAE, over an engine
// stream that does what ActiveAE does: a flush starts the stream running (SFlushStream clears
// its pause).

#include "ServiceBroker.h"
#include "cores/AudioEngine/Interfaces/AE.h"
#include "cores/AudioEngine/Interfaces/AEStream.h"
#include "cores/AudioEngine/Utils/AEStreamData.h"
#include "cores/AudioEngine/Utils/AEUtil.h"
#include "cores/VideoPlayer/AudioSinkAE.h"
#include "cores/VideoPlayer/DVDClock.h"
#include "cores/VideoPlayer/DVDCodecs/Audio/DVDAudioCodec.h"

#include <memory>

#include <gtest/gtest.h>

extern "C" const char* avcodec_get_name(enum AVCodecID)
{
  return "test";
}

// The sink's clock reads are not on the paths tested; the definitions only link it.
double CDVDClock::GetAbsoluteClock(bool)
{
  return 0;
}
double CDVDClock::GetClock(bool)
{
  return 0;
}
double CDVDClock::GetVsyncAdjust()
{
  return 0;
}
double CDVDClock::GetClockSpeed() const
{
  return 1;
}

// The test's stream is stereo, given outright; nothing here guesses a layout.
CAEChannelInfo CAEUtil::GuessChLayout(const unsigned int channels)
{
  ADD_FAILURE() << "the sink guessed a layout for " << channels << " channels";
  return {};
}

namespace
{
class CEngineStream : public IAEStream
{
public:
  explicit CEngineStream(bool paused) : paused(paused) {}
  ~CEngineStream() override = default;

  bool paused;
  int flushes = 0;

  void Pause() override { paused = true; }
  void Resume() override { paused = false; }
  // as ActiveAE's SFlushStream: a flushed stream runs
  void Flush() override
  {
    ++flushes;
    paused = false;
  }

  unsigned int GetSpace() override { return 0; }
  unsigned int AddData(const uint8_t* const*, unsigned int, unsigned int, ExtData*) override
  {
    return 0;
  }
  double GetDelay() override { return 0; }
  CAESyncInfo GetSyncInfo() override { return {}; }
  bool IsBuffering() override { return false; }
  double GetCacheTime() override { return 0; }
  double GetCacheTotal() override { return 0; }
  double GetMaxDelay() override { return 0; }
  void Drain(bool) override {}
  bool IsDraining() override { return false; }
  bool IsDrained() override { return true; }
  float GetVolume() override { return 1; }
  void SetVolume(float) override {}
  float GetReplayGain() override { return 1; }
  void SetReplayGain(float) override {}
  float GetAmplification() override { return 1; }
  void SetAmplification(float) override {}
  void SetFFmpegInfo(int, enum AVMatrixEncoding, enum AVAudioServiceType) override {}
  unsigned int GetFrameSize() const override { return 4; }
  unsigned int GetChannelCount() const override { return 2; }
  unsigned int GetSampleRate() const override { return 48000; }
  enum AEDataFormat GetDataFormat() const override { return AE_FMT_S16NE; }
  double GetResampleRatio() override { return 1; }
  void SetResampleRatio(double) override {}
  void SetResampleMode(int) override {}
  void RegisterAudioCallback(IAudioCallback*) override {}
  void UnRegisterAudioCallback() override {}
  void RegisterSlave(IAEStream*) override {}
};

class CEngine : public IAE
{
public:
  CEngineStream* stream = nullptr;

  void Start() override {}
  bool Suspend() override { return true; }
  bool Resume() override { return true; }
  float GetVolume() override { return 1; }
  void SetVolume(const float) override {}
  void SetMute(const bool) override {}
  bool IsMuted() override { return false; }
  StreamPtr MakeStream(AEAudioFormat&, unsigned int options, IAEClockCallback*) override
  {
    stream = new CEngineStream((options & AESTREAM_PAUSED) != 0);
    return StreamPtr(stream, IAEStreamDeleter(*this));
  }
  SoundPtr MakeSound(const std::string&) override { return {}; }
  void EnumerateOutputDevices(AEDeviceList&, bool) override {}
  bool FreeStream(IAEStream* s, bool) override
  {
    if (s == stream)
      stream = nullptr;
    delete static_cast<CEngineStream*>(s);
    return true;
  }
  void FreeSound(IAESound*) override {}
};

CEngine engine;

class AudioSinkPause : public testing::Test
{
protected:
  AudioSinkPause() : sink(nullptr)
  {
    DVDAudioFrame frame{};
    frame.format.m_dataFormat = AE_FMT_S16NE;
    frame.format.m_sampleRate = 48000;
    frame.format.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
    frame.bits_per_sample = 16;
    EXPECT_TRUE(sink.Create(frame, AV_CODEC_ID_PCM_S16LE, false));
  }
  ~AudioSinkPause() override { sink.Destroy(true); }

  CEngineStream& Stream() { return *engine.stream; }

  CAudioSinkAE sink;
};
} // namespace

IAE* CServiceBroker::GetActiveAE()
{
  return &engine;
}

TEST_F(AudioSinkPause, AFlushWhilePausedLeavesTheStreamPaused)
{
  sink.Resume();
  sink.Pause();
  sink.Flush();
  EXPECT_EQ(Stream().flushes, 1);
  EXPECT_TRUE(Stream().paused);
}

TEST_F(AudioSinkPause, AFlushWhilePlayingLeavesTheStreamPlaying)
{
  sink.Resume();
  sink.Flush();
  EXPECT_FALSE(Stream().paused);
}

// made paused, it stays paused until the first resume
TEST_F(AudioSinkPause, AFlushBeforeTheFirstResumeLeavesTheStreamPaused)
{
  ASSERT_TRUE(Stream().paused);
  sink.Flush();
  EXPECT_TRUE(Stream().paused);
}

// The paused seek: the user pauses, the seek flushes and pauses for its own sync, the player
// resyncs the audio to a start well ahead of it (another flush) while still paused. The stream
// runs only when the user resumes.
TEST_F(AudioSinkPause, ASeekResyncedWhilePausedRunsOnlyOnTheResume)
{
  sink.Resume();
  sink.Pause();
  sink.Flush();
  sink.Pause();
  sink.Flush();
  EXPECT_EQ(Stream().flushes, 2);
  EXPECT_TRUE(Stream().paused);
  sink.Resume();
  EXPECT_FALSE(Stream().paused);
}

/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// A resampler that cannot be set up (01_18), in the middle of a stream: ActiveAEBuffer.cpp
// itself, against a stand-in resampler whose Init and Resample the test decides (the real one is
// swresample). The three ways a running conversion makes its resampler again - after a resample
// error, for a new centre mix level, at a flush - and an Init that fails each time: the pool says
// it failed, converts nothing from then on, and a new Create sets it up again.
//
// What the engine does with that (01_17, 01_18): CActiveAE is the whole audio engine and its
// sink, so its part is read from the patched tree: a failed conversion is a failed configuration
// (m_extError, the engine's retry) at once, and a CONFIGURE the sink thread has not answered is
// not sent again.

#include "cores/AudioEngine/AEResampleFactory.h"
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAE.h"
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAEBuffer.h"
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAEFilter.h"
#include "cores/AudioEngine/Interfaces/AEResample.h"
#include "cores/AudioEngine/Utils/AEStreamInfo.h"
#include "cores/AudioEngine/Utils/AEUtil.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <utility>

#include <gtest/gtest.h>

using namespace ActiveAE;

namespace
{
// What the next resampler made does: whether its Init succeeds, and whether its next Resample
// fails (swresample's negative return).
struct Behaviour
{
  bool initOk = true;
  bool resampleFails = false;
  int made = 0;
};
Behaviour behaviour;

class StandInResample : public ActiveAE::IAEResample
{
public:
  const char* GetName() override { return "stand-in"; }
  bool Init(SampleConfig dstConfig,
            SampleConfig,
            bool,
            bool,
            double,
            CAEChannelInfo*,
            AEQuality,
            bool,
            float) override
  {
    m_dst = dstConfig;
    return behaviour.initOk;
  }
  int Resample(uint8_t** dst, int dstSamples, uint8_t**, int srcSamples, double) override
  {
    if (std::exchange(behaviour.resampleFails, false))
      return -1;
    const int n = std::min(dstSamples, srcSamples);
    std::memset(dst[0], 0, static_cast<size_t>(n) * m_dst.channels * sizeof(float));
    return n;
  }
  int64_t GetDelay(int64_t) override { return 0; }
  int GetBufferedSamples() override { return 0; }
  bool WantsNewSamples(int) override { return true; }
  int CalcDstSampleCount(int src, int, int) override { return src; }
  int GetSrcBufferSize(int samples) override { return samples; }
  int GetDstBufferSize(int samples) override { return samples; }

private:
  SampleConfig m_dst{};
};
} // namespace

// The collaborators ActiveAEBuffer.cpp links against, as ordinary functions: the resampler the
// factory makes, the sample memory, the format helpers, and the tempo filter (unused here).
std::unique_ptr<ActiveAE::IAEResample> ActiveAE::CAEResampleFactory::Create(uint32_t)
{
  ++behaviour.made;
  return std::make_unique<StandInResample>();
}

uint8_t** CActiveAE::AllocSoundSample(
    SampleConfig& config, int& samples, int& bytes_per_sample, int& planes, int& linesize)
{
  bytes_per_sample = sizeof(float);
  planes = 1;
  linesize = samples * config.channels * bytes_per_sample;
  uint8_t** data = new uint8_t*[1];
  data[0] = new uint8_t[linesize]();
  return data;
}

void CActiveAE::FreeSoundSample(uint8_t** data)
{
  delete[] data[0];
  delete[] data;
}

AVSampleFormat CAEUtil::GetAVSampleFormat(AEDataFormat)
{
  return AV_SAMPLE_FMT_FLT;
}
unsigned int CAEUtil::DataFormatToUsedBits(const AEDataFormat)
{
  return 32;
}
unsigned int CAEUtil::DataFormatToDitherBits(const AEDataFormat)
{
  return 0;
}
uint64_t CAEUtil::GetAVChannelLayout(const CAEChannelInfo&)
{
  return 0;
}
CAEChannelInfo CAEUtil::GuessChLayout(const unsigned int)
{
  return {};
}
double CAEStreamInfo::GetDuration() const
{
  return 0;
}

extern "C"
{
// no pool store: the sample memory comes from AllocSoundSample above
int av_samples_get_buffer_size(int*, int, int, enum AVSampleFormat, int)
{
  return -1;
}
int av_sample_fmt_is_planar(enum AVSampleFormat)
{
  return 0;
}
int av_get_bytes_per_sample(enum AVSampleFormat)
{
  return 4;
}
int av_samples_fill_arrays(uint8_t**, int*, const uint8_t*, int, int, enum AVSampleFormat, int)
{
  return -1;
}
int av_samples_set_silence(uint8_t* const*, int, int, int, enum AVSampleFormat)
{
  return 0;
}
}

CActiveAEFilter::CActiveAEFilter() = default;
CActiveAEFilter::~CActiveAEFilter() = default;
void CActiveAEFilter::Init(AVSampleFormat, int, uint64_t)
{
}
int CActiveAEFilter::ProcessFilter(uint8_t**, int, uint8_t**, int, int)
{
  return 0;
}
bool CActiveAEFilter::SetTempo(float)
{
  return true;
}
bool CActiveAEFilter::NeedData() const
{
  return false;
}
bool CActiveAEFilter::IsEof() const
{
  return false;
}
bool CActiveAEFilter::IsActive() const
{
  return false;
}
int CActiveAEFilter::GetBufferedSamples() const
{
  return 0;
}

namespace
{
AEAudioFormat Format(std::initializer_list<AEChannel> channels)
{
  AEAudioFormat format;
  format.m_dataFormat = AE_FMT_FLOAT;
  format.m_sampleRate = 48000;
  format.m_frames = 256;
  for (AEChannel channel : channels)
    format.m_channelLayout += channel;
  format.m_frameSize = format.m_channelLayout.Count() * sizeof(float);
  return format;
}

// A stereo stream converted to 5.1, as the engine converts a stream to its sink's layout.
class ResampleFailure : public ::testing::Test
{
protected:
  void SetUp() override
  {
    behaviour = {};
    m_input = std::make_unique<CActiveAEBufferPool>(Format({AE_CH_FL, AE_CH_FR}));
    ASSERT_TRUE(m_input->Create(500));
    m_pool = std::make_unique<CActiveAEBufferPoolResample>(
        m_input->m_format,
        Format({AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_BL, AE_CH_BR}), AE_QUALITY_MID);
    ASSERT_TRUE(m_pool->Create(500, false, false, true, 0.0f));
    ASSERT_FALSE(m_pool->ResampleFailed());
  }
  void TearDown() override
  {
    // the pool returns what it holds to the input pool: gone first
    m_pool.reset();
    m_input.reset();
  }

  // one buffer of the stream, at the centre mix level it carries
  void Feed(double centerMix = M_SQRT1_2)
  {
    CSampleBuffer* in = m_input->GetFreeBuffer();
    ASSERT_NE(in, nullptr);
    in->pkt->nb_samples = 256;
    in->centerMixLevel = centerMix;
    m_pool->m_inputSamples.push_back(in);
  }

  // the conversion run as the engine runs it, until it does nothing more
  void Run()
  {
    for (int i = 0; i < 20 && m_pool->ResampleBuffers(0); ++i)
    {
    }
  }

  size_t Output() const
  {
    size_t samples = 0;
    for (const CSampleBuffer* out : m_pool->m_outputSamples)
      samples += out->pkt->nb_samples;
    return samples;
  }

  std::unique_ptr<CActiveAEBufferPool> m_input;
  std::unique_ptr<CActiveAEBufferPoolResample> m_pool;
};

void ExpectNothingConvertedFromThenOn(CActiveAEBufferPoolResample& pool, size_t before,
                                      const std::function<void()>& feed,
                                      const std::function<size_t()>& output)
{
  EXPECT_TRUE(pool.ResampleFailed());
  feed();
  EXPECT_FALSE(pool.ResampleBuffers(0));
  EXPECT_EQ(output(), before);
  // the delay of what it holds, with no resampler to ask (swr_get_delay on a null context before)
  EXPECT_GE(pool.GetDelay(), 0.0f);
}

std::string Read(const std::string& relative)
{
  std::ifstream file(std::string(KODI_SOURCE_DIR) + "/" + relative);
  std::stringstream text;
  text << file.rdbuf();
  return text.str();
}

std::string Between(const std::string& text, const std::string& from, const std::string& to)
{
  const size_t start = text.find(from);
  if (start == std::string::npos)
    return {};
  const size_t end = text.find(to, start);
  return text.substr(start, end == std::string::npos ? std::string::npos : end - start);
}
} // namespace

TEST_F(ResampleFailure, AResampleErrorWhoseNewResamplerFailsConvertsNothingMore)
{
  Feed();
  Run();
  const size_t converted = Output();
  EXPECT_GT(converted, 0u);

  behaviour.resampleFails = true;
  behaviour.initOk = false;
  Feed();
  Run();
  ExpectNothingConvertedFromThenOn(
      *m_pool, Output(), [this] { Feed(); }, [this] { return Output(); });
}

TEST_F(ResampleFailure, ANewCentreMixWhoseResamplerFailsConvertsNothingMore)
{
  behaviour.initOk = false;
  Feed(0.5);
  Run();
  ExpectNothingConvertedFromThenOn(
      *m_pool, Output(), [this] { Feed(0.5); }, [this] { return Output(); });
}

TEST_F(ResampleFailure, AFlushWhoseResamplerFailsConvertsNothingMore)
{
  behaviour.initOk = false;
  m_pool->Flush();
  ExpectNothingConvertedFromThenOn(
      *m_pool, Output(), [this] { Feed(); }, [this] { return Output(); });
}

// The engine's retry sets the conversion up again: a new pool for the stream (Configure builds
// one for a stream whose conversion failed), which converts once its resampler can be made.
TEST_F(ResampleFailure, ANewConversionConvertsAgain)
{
  behaviour.initOk = false;
  m_pool->Flush();
  ASSERT_TRUE(m_pool->ResampleFailed());
  m_pool.reset();

  behaviour.initOk = true;
  m_pool = std::make_unique<CActiveAEBufferPoolResample>(
      m_input->m_format, Format({AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_BL, AE_CH_BR}),
      AE_QUALITY_MID);
  ASSERT_TRUE(m_pool->Create(500, false, false, true, 0.0f));
  Feed();
  Run();
  EXPECT_FALSE(m_pool->ResampleFailed());
  EXPECT_GT(Output(), 0u);
}

// The two ResampleFailureEngine tests read the patched source rather than drive the engine:
// CActiveAE's reaction (RunStages, InitSink, the RECONFIGURING drain) is private state of its
// actor state machine, reached only through its protocol ports with a running sink thread, and
// ActiveAE.cpp needs the settings component (18 calls through CServiceBroker), the window system,
// the data cache, the FFmpeg encoder and ActiveAESound/Stream/DeviceChange to link. The buffers'
// side, where the failure is detected, is driven for real above.
// The engine: a conversion that failed mid-stream is a failed configuration at once, checked
// after every pass of the stages, for the sink's conversion and every stream's; and a
// reconfigure does not wait for a failed conversion to drain (it never does).
TEST(ResampleFailureEngine, AFailedConversionIsAFailedConfiguration)
{
  const std::string engine = Read("xbmc/cores/AudioEngine/Engines/ActiveAE/ActiveAE.cpp");
  const std::string stages = Between(engine, "bool CActiveAE::RunStages()", "\n}\n");
  ASSERT_FALSE(stages.empty());
  const std::string check = stages.substr(stages.rfind("// serve sink buffers"));
  EXPECT_NE(check.find("m_sinkBuffers->ResampleFailed()"), std::string::npos);
  EXPECT_NE(check.find("stream->m_processingBuffers->ResampleFailed()"), std::string::npos);
  EXPECT_NE(check.find("m_extError = true;"), std::string::npos);

  const std::string drain = Between(engine, "case AE_TOP_RECONFIGURING:", "case AE_TOP_CONFIGURED:");
  ASSERT_FALSE(drain.empty());
  EXPECT_NE(drain.find("if (!m_extError &&\n              (!m_sinkBuffers->m_inputSamples.empty()"),
            std::string::npos);
}

// A CONFIGURE the sink thread has not answered (the engine's wait for it timed out) is not sent
// again: the sink counts each one it answers, and the engine sends only when all are.
TEST(ResampleFailureEngine, AnUnansweredConfigureIsNotSentAgain)
{
  const std::string engine = Read("xbmc/cores/AudioEngine/Engines/ActiveAE/ActiveAE.cpp");
  const std::string init = Between(engine, "bool CActiveAE::InitSink()", "\n}\n");
  const size_t gate = init.find("if (m_sink.ConfiguresAnswered() != m_sinkConfiguresSent)");
  const size_t sent = init.find("++m_sinkConfiguresSent;");
  const size_t send = init.find("SendOutMessageSync(CSinkControlProtocol::CONFIGURE");
  ASSERT_NE(gate, std::string::npos);
  ASSERT_NE(sent, std::string::npos);
  ASSERT_NE(send, std::string::npos);
  EXPECT_LT(gate, sent);
  EXPECT_LT(sent, send);

  const std::string sink = Read("xbmc/cores/AudioEngine/Engines/ActiveAE/ActiveAESink.cpp");
  const std::string configure =
      Between(sink, "case CSinkControlProtocol::CONFIGURE:", "case CSinkControlProtocol::UNCONFIGURE:");
  ASSERT_FALSE(configure.empty());
  // counted before each answer, accepted or refused
  size_t at = 0;
  int answers = 0;
  while ((at = configure.find("msg->Reply(", at)) != std::string::npos)
  {
    const size_t counted = configure.rfind("++m_configuresAnswered;", at);
    EXPECT_NE(counted, std::string::npos);
    EXPECT_EQ(configure.find(';', counted) + 1 < at, true);
    EXPECT_EQ(configure.find("msg->Reply(", counted), at);
    ++answers;
    ++at;
  }
  EXPECT_EQ(answers, 2);
}

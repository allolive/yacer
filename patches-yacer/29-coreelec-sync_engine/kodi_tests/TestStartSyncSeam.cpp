/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// A stream starts on the sync engine's device from its first sample (29_13): where the lines that
// make it so sit in the patched tree. ActiveAE needs the whole audio engine and its sink thread to
// run; the states are checked in its source.

#include <fstream>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

namespace
{
std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_SOURCE_DIR) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

std::string Function(const std::string& src, const std::string& signature)
{
  const size_t at = src.find(signature);
  if (at == std::string::npos)
    return {};
  return src.substr(at, src.find("\n}\n", at) - at);
}

const char* const ACTIVEAE = "xbmc/cores/AudioEngine/Engines/ActiveAE/ActiveAE.cpp";
} // namespace

// On the engine's device a start goes straight to adjusting from the first sample's error, no
// window muted; on any other sink as before
TEST(StartSyncSeam, TheEnginesDeviceStartsFromTheFirstSample)
{
  const std::string sync = Function(Read(ACTIVEAE), "CSampleBuffer* CActiveAE::SyncStream(");
  ASSERT_FALSE(sync.empty());
  EXPECT_NE(sync.find("const bool exactDelay = AMLSyncEngine::IsEngineDevice(m_currDevice);"),
            std::string::npos);
  const size_t start = sync.find("if (stream->m_syncState == CAESyncInfo::AESyncState::SYNC_START)");
  ASSERT_NE(start, std::string::npos);
  const size_t exact = sync.find("if (exactDelay && StartError(stream, first))", start);
  const size_t adjust = sync.find("stream->m_syncState = CAESyncInfo::AESyncState::SYNC_ADJUST;", exact);
  const size_t stock = sync.find("stream->m_syncState = CAESyncInfo::AESyncState::SYNC_MUTE;", start);
  ASSERT_NE(exact, std::string::npos);
  ASSERT_NE(adjust, std::string::npos);
  ASSERT_NE(stock, std::string::npos);
  EXPECT_LT(exact, adjust);
  EXPECT_LT(adjust, stock); // the mute only in the else, for other sinks
  // the first correction is the first sample's error, aimed at zero
  EXPECT_LT(sync.find("stream->m_syncError.Correction(first);", start), adjust);
  EXPECT_LT(sync.find("stream->m_startAdjust = m_mode != MODE_TRANSCODE;", adjust),
            sync.find("else", adjust));
}

// A correction made against the exact delay is not checked again in a muted window
TEST(StartSyncSeam, NoMutedWindowAfterACorrectionOnTheEnginesDevice)
{
  const std::string sync = Function(Read(ACTIVEAE), "CSampleBuffer* CActiveAE::SyncStream(");
  EXPECT_NE(sync.find("if (stream->m_lastSyncError > threshold * 2 && !exactDelay)"),
            std::string::npos);
}

// The first error is what each pass measures: pts less the told delay, against the clock, scaled
// for TrueHD as the window's samples are
TEST(StartSyncSeam, TheFirstErrorIsMeasuredAsEveryPassMeasuresIt)
{
  const std::string first = Function(Read(ACTIVEAE), "bool CActiveAE::StartError(");
  ASSERT_FALSE(first.empty());
  // a film's start, pts 0, is measured too: 0 is no missing timestamp here
  EXPECT_EQ(first.find("if (!buf->timestamp)"), std::string::npos);
  EXPECT_NE(first.find("pts - status.GetDelay() * 1000 - stream->m_pClock->GetClock()"),
            std::string::npos);
  EXPECT_NE(first.find("m_sinkFormat.m_streamInfo.m_type == CAEStreamInfo::STREAM_TYPE_TRUEHD"),
            std::string::npos);
  EXPECT_NE(first.find("isTrueHDPassthrough ? TRUEHD_SYNC_ERROR_SCALE : 1.0"), std::string::npos);
}

// A first sample measured at the clamp is no error to correct by: the start takes the muted window
// (measured on the box: -5000 ms at a Virtual Sound Off with the audio 0.2 s ahead of the clock,
// the start skipping 5 s of the film)
TEST(StartSyncSeam, AFirstSampleAtTheClampIsNotCorrectedBy)
{
  const std::string first = Function(Read(ACTIVEAE), "bool CActiveAE::StartError(");
  ASSERT_FALSE(first.empty());
  const size_t saturated = first.find("stream->m_errorSaturated = std::abs(measured) >= maxError;");
  const size_t refused = first.find("if (stream->m_errorSaturated)\n    return false;", saturated);
  const size_t taken = first.find("return true;", saturated);
  ASSERT_NE(saturated, std::string::npos);
  ASSERT_NE(refused, std::string::npos);
  ASSERT_NE(taken, std::string::npos);
  EXPECT_LT(refused, taken);
}

// 29_26: a flush of ActiveAE's resample and tempo stages forgets the last sample's time, so a
// first buffer stamped 0 after a seek back to a film's start is not stamped with the time
// before the seek
TEST(StartSyncSeam, AFlushForgetsTheLastSamplesTime)
{
  const std::string src = Read("xbmc/cores/AudioEngine/Engines/ActiveAE/ActiveAEBuffer.cpp");
  for (const char* fn : {"void CActiveAEBufferPoolResample::Flush()",
                         "void CActiveAEBufferPoolAtempo::Flush()"})
  {
    const size_t at = src.find(fn);
    ASSERT_NE(at, std::string::npos) << fn;
    const size_t end = src.find("\n}\n", at);
    EXPECT_NE(src.substr(at, end - at).find("m_lastSamplePts = 0;"), std::string::npos) << fn;
  }
}

// 29_29: a start the platform could time and does not says why, in the player and in the AML
// side
TEST(StartSyncSeam, AnUntimedStartSaysWhy)
{
  const std::string player = Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  for (const char* why : {"the start waits for the subtitle translation", "no audio stream starts",
                          "a live stream", "the audio player gave no first sample's time",
                          "VideoPlayer::Sync - no timed start: the speed is {}",
                          "no timed start: the audio alone starts, on the "})
    EXPECT_NE(player.find(why), std::string::npos) << why;
  EXPECT_NE(player.find("else if (m_processInfo->HasTimedStart())"), std::string::npos);
  const std::string engine = Read("xbmc/utils/AMLSyncEngine.cpp");
  for (const char* why : {"no timed start: no stream open on the engine's device",
                          "no timed start: the engine has written no answer file",
                          "no timed start: the player page is not open"})
    EXPECT_NE(engine.find(why), std::string::npos) << why;
}

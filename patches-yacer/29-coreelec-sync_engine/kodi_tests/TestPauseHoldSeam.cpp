/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// A pause on the engine's device holds the output instead of flushing it
// (29_08, 29_09): where the lines that make it so sit in the patched tree. The
// sink thread and the audio engine need the whole application to run, and the
// device side (snd_pcm_pause on the engine's PCM) is the engine suite's.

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

// The text of one `case X:` of a switch, up to the next case label.
std::string Case(const std::string& src, const std::string& label, size_t from = 0)
{
  const size_t at = src.find("case " + label + ":", from);
  if (at == std::string::npos)
    return {};
  const size_t next = src.find("\n        case ", at + 1);
  return src.substr(at, next == std::string::npos ? std::string::npos : next - at);
}

const char* const ACTIVEAE = "xbmc/cores/AudioEngine/Engines/ActiveAE/ActiveAE.cpp";
const char* const SINK = "xbmc/cores/AudioEngine/Engines/ActiveAE/ActiveAESink.cpp";
const char* const ALSA = "xbmc/cores/AudioEngine/Sinks/AESinkALSA.cpp";
} // namespace

// The hold is asked for first; only a sink that cannot hold is flushed.
TEST(PauseHoldSeam, APauseHoldsTheSinkBeforeAnyFlush)
{
  const std::string pause = Case(Read(ACTIVEAE), "CActiveAEControlProtocol::PAUSESTREAM");
  ASSERT_FALSE(pause.empty());
  const size_t hold = pause.find("HoldSink(true)");
  const size_t flush = pause.find("FlushEngine(discard)");
  ASSERT_NE(hold, std::string::npos);
  ASSERT_NE(flush, std::string::npos);
  EXPECT_LT(hold, flush);
  EXPECT_NE(pause.find("stream->m_held = true;"), std::string::npos);
  // the held branch flushes nothing
  EXPECT_EQ(pause.substr(hold, pause.find("else if", hold) - hold).find("FlushEngine"),
            std::string::npos);
}

// Every pause of the only stream holds, the player's wait for sync after a
// seek included: one that went the old way would write silence or pause
// bursts while the clock stands, which the engine would hold and play first
// at the resume. (0ec8e4848b left that pause unheld against a prepare the
// engine did not acknowledge; yse 86432acf03 does.)
TEST(PauseHoldSeam, EveryPauseOfTheOnlyStreamHolds)
{
  const std::string pause = Case(Read(ACTIVEAE), "CActiveAEControlProtocol::PAUSESTREAM");
  ASSERT_FALSE(pause.empty());
  EXPECT_NE(pause.find("if (!stream->m_paused && m_streams.size() == 1 && HoldSink(true))"),
            std::string::npos);
  EXPECT_EQ(pause.find("SYNC_START"), std::string::npos);
}

// A resume after a hold is not resynchronised: no muted window, no skip; and
// it releases the hold whichever state the engine resumes in (an idle engine
// has a RESUMESTREAM of its own).
TEST(PauseHoldSeam, AResumeAfterAHoldKeepsTheStreamInStep)
{
  const std::string src = Read(ACTIVEAE);
  const std::string resume = Case(src, "CActiveAEControlProtocol::RESUMESTREAM");
  ASSERT_FALSE(resume.empty());
  EXPECT_NE(resume.find("if (stream->m_paused && !(std::exchange(stream->m_held, false) && "
                        "HoldSink(false)))\n            stream->m_syncState = "
                        "CAESyncInfo::AESyncState::SYNC_START;"),
            std::string::npos);
  const size_t idle = src.find("case AE_TOP_CONFIGURED_IDLE:");
  ASSERT_NE(idle, std::string::npos);
  const std::string idleResume = Case(src, "CActiveAEControlProtocol::RESUMESTREAM", idle);
  ASSERT_FALSE(idleResume.empty());
  EXPECT_NE(idleResume.find("if (!(std::exchange(stream->m_held, false) && HoldSink(false)))\n"
                            "            stream->m_syncState = "
                            "CAESyncInfo::AESyncState::SYNC_START;"),
            std::string::npos);
  // no RESUMESTREAM is left that resynchronises without asking
  size_t count = 0;
  for (size_t at = src.find("case CActiveAEControlProtocol::RESUMESTREAM:"); at != std::string::npos;
       at = src.find("case CActiveAEControlProtocol::RESUMESTREAM:", at + 1))
  {
    ++count;
    EXPECT_NE(Case(src, "CActiveAEControlProtocol::RESUMESTREAM", at).find("HoldSink(false)"),
              std::string::npos);
  }
  EXPECT_EQ(count, 2u);
}

// A held stream that goes away takes what the sink held for it: the next
// stream must not queue behind it.
TEST(PauseHoldSeam, ADiscardedHeldStreamFlushesTheSink)
{
  const std::string src = Read(ACTIVEAE);
  const size_t at = src.find("void CActiveAE::DiscardStream(CActiveAEStream *stream)");
  ASSERT_NE(at, std::string::npos);
  const size_t held = src.find("if ((*it)->m_held)\n        FlushEngine(true);", at);
  const size_t erase = src.find("m_streams.erase(it)", at);
  ASSERT_NE(held, std::string::npos);
  EXPECT_LT(held, erase);
  // and a flushed stream is not held any more
  const size_t flush = src.find("void CActiveAE::SFlushStream(CActiveAEStream *stream)");
  ASSERT_NE(flush, std::string::npos);
  EXPECT_LT(src.find("stream->m_held = false;", flush), src.find("FlushEngine(true);", flush));
}

// While held the sink thread reads nothing and writes nothing, silence included.
TEST(PauseHoldSeam, AHeldSinkNeitherReadsNorFillsWithSilence)
{
  const std::string src = Read(SINK);
  const size_t process = src.find("void CActiveAESink::Process()");
  ASSERT_NE(process, std::string::npos);
  EXPECT_NE(src.find("else if (!(m_extHeld && m_sink) && m_dataPort.ReceiveOutMessage(&msg))",
                     process),
            std::string::npos);
  const size_t wait = src.find("m_outMsgEvent.Wait(m_extTimeout)", process);
  const size_t held = src.find("else if (m_extHeld && m_sink)", process);
  const size_t timeout = src.find("msg->signal = CSinkControlProtocol::TIMEOUT;", process);
  ASSERT_NE(wait, std::string::npos);
  ASSERT_NE(held, std::string::npos);
  ASSERT_NE(timeout, std::string::npos);
  EXPECT_LT(wait, held);
  EXPECT_LT(held, timeout);
}

// A flush of a held sink discards what the device held (a seek, a stop);
// closing the device ends the hold; a release reads the delay again.
TEST(PauseHoldSeam, AFlushOrACloseEndsTheHold)
{
  const std::string src = Read(SINK);
  const std::string flush = Case(src, "CSinkControlProtocol::FLUSH");
  ASSERT_FALSE(flush.empty());
  const size_t release = flush.find("m_sink->Release(true);");
  ASSERT_NE(release, std::string::npos);
  EXPECT_LT(release, flush.find("ReturnBuffers();"));

  const size_t close = src.find("void CActiveAESink::CloseSink(const bool drain)");
  ASSERT_NE(close, std::string::npos);
  EXPECT_LT(src.find("m_extHeld = false;", close), src.find("m_sink->Deinitialize();", close));

  const std::string hold = Case(src, "CSinkControlProtocol::HOLD");
  ASSERT_FALSE(hold.empty());
  const size_t unhold = hold.find("m_sink->Release(false);");
  ASSERT_NE(unhold, std::string::npos);
  EXPECT_LT(unhold, hold.find("m_stats->UpdateSinkDelay(status, 0);"));
  // only a sink that plays holds
  EXPECT_NE(hold.find("(m_state == S_TOP_CONFIGURED_PLAY || m_state == S_TOP_CONFIGURED_SILENCE)"),
            std::string::npos);
}

// Only the engine's device holds: the card's own devices would stop the HDMI
// carrier with their DMA. A pause of a stream that does not run is no hold.
TEST(PauseHoldSeam, OnlyTheEnginesDeviceHolds)
{
  const std::string src = Read(ALSA);
  EXPECT_NE(src.find("m_canHold = engine && snd_pcm_hw_params_current(m_pcm, current) == 0 &&\n"
                     "              snd_pcm_hw_params_can_pause(current) == 1;"),
            std::string::npos);
  const size_t hold = src.find("bool CAESinkALSA::Hold()");
  ASSERT_NE(hold, std::string::npos);
  EXPECT_LT(src.find("if (state != SND_PCM_STATE_RUNNING)\n    return false;", hold),
            src.find("snd_pcm_pause(m_pcm, 1)", hold));
  const size_t release = src.find("void CAESinkALSA::Release(bool discard)");
  ASSERT_NE(release, std::string::npos);
  EXPECT_NE(src.find("discard ? snd_pcm_drop(m_pcm) : snd_pcm_pause(m_pcm, 0)", release),
            std::string::npos);
}

// A PCM prepared and not started (a seek while paused dropped and prepared
// it) holds by the sink writing nothing: refused, the pause would go the old
// way and write silence while the clock stands. Its release pauses nothing
// back, and discards by a drop as for a running one.
TEST(PauseHoldSeam, APreparedPcmHoldsByWritingNothing)
{
  const std::string src = Read(ALSA);
  const size_t hold = src.find("bool CAESinkALSA::Hold()");
  ASSERT_NE(hold, std::string::npos);
  const size_t prepared = src.find("if (state == SND_PCM_STATE_PREPARED)\n  {\n    m_heldPrepared = true;\n    return true;", hold);
  ASSERT_NE(prepared, std::string::npos);
  EXPECT_LT(prepared, src.find("snd_pcm_pause(m_pcm, 1)", hold));
  const size_t release = src.find("void CAESinkALSA::Release(bool discard)");
  ASSERT_NE(release, std::string::npos);
  const size_t early = src.find("if (std::exchange(m_heldPrepared, false))", release);
  ASSERT_NE(early, std::string::npos);
  EXPECT_LT(early, src.find("snd_pcm_pause(m_pcm, 0)", release));
  EXPECT_LT(src.find("m_heldPrepared = false;", src.find("void CAESinkALSA::Deinitialize()")),
            src.find("snd_pcm_close(m_pcm);", src.find("void CAESinkALSA::Deinitialize()")));
}

// The pause and restart reach the page from CAMLCodec::SetSpeed with the
// clock as it stands: speed 0 at a stop (a pause, caching, the wait for sync,
// all of which set the video player's speed to pause).
TEST(PauseHoldSeam, TheCodecsSpeedChangePublishesTheClock)
{
  const std::string src = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/AMLCodec.cpp");
  const size_t at = src.find("void CAMLCodec::SetSpeed(int speed)");
  ASSERT_NE(at, std::string::npos);
  const size_t end = src.find("\n}\n", at);
  const std::string body = src.substr(at, end - at);
  EXPECT_NE(body.find("ClockChanged("), std::string::npos);
  // the clock's own state (29_30): a stream player set going while the clock is stopped is no
  // restart
  EXPECT_NE(body.find("speed == DVD_PLAYSPEED_PAUSE || clock->IsPaused() ? 0.0 : clock->GetClockSpeed()"),
            std::string::npos);
  EXPECT_NE(body.find("const double clockUs = clock->GetClock();"), std::string::npos);
  // before the early return for a closed decoder: a pause before the first
  // frame is a stop all the same
  EXPECT_LT(body.find("ClockChanged("), body.find("if (!m_opened)"));
}

// SetSpeed runs before OpenDecoder (the wait for sync pauses a stream before its first packet),
// so the clock it reads is the one the codec is made with, never its hints': those are set only
// by OpenDecoder, and a stream info's clock was left uninitialised (build 21 crashed locking it)
TEST(PauseHoldSeam, TheSpeedChangeReadsTheClockTheCodecIsMadeWith)
{
  const std::string src = Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/AMLCodec.cpp");
  const size_t at = src.find("void CAMLCodec::SetSpeed(int speed)");
  ASSERT_NE(at, std::string::npos);
  const std::string body = src.substr(at, src.find("\n}\n", at) - at);
  EXPECT_NE(body.find("if (CDVDClock* clock = m_clock)"), std::string::npos);
  EXPECT_EQ(body.find("m_hints"), std::string::npos);
  EXPECT_NE(src.find("CAMLCodec::CAMLCodec(CProcessInfo &processInfo, CDVDClock* clock)"),
            std::string::npos);
  EXPECT_NE(src.find("  , m_clock(clock)"), std::string::npos);
  // the wrapper makes it with the clock of the hints it was opened with
  const std::string wrapper =
      Read("xbmc/cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodecAmlogic.cpp");
  const size_t hints = wrapper.find("m_hints.pClock = hints.pClock;");
  const size_t made = wrapper.find("new CAMLCodec(m_processInfo, m_hints.pClock)");
  ASSERT_NE(hints, std::string::npos);
  ASSERT_NE(made, std::string::npos);
  EXPECT_LT(hints, made);
  // and a stream info's clock is null until a stream player sets it
  EXPECT_NE(Read("xbmc/cores/VideoPlayer/DVDStreamInfo.h").find("CDVDClock *pClock{nullptr};"),
            std::string::npos);
}

/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Virtual Sound on or off while a film plays: the engine's device advertises
// other capabilities and Kodi lists the devices again in the add-on's pause
// (29_17). A reopen there throws away what the stream had queued, about a
// second (box, 2026-11-27: the resume went on 1.2 s ahead of the picture, then
// ActiveAE muted 1.2 s back into step, "large audio sync error" 18 times). The
// sink reopens only when what it opened needs the new capabilities (29_20):
// the decision, and where ActiveAE and the ALSA sink take it, read from the
// patched tree.

#include "cores/AudioEngine/Utils/AEUtil.h"
#include "utils/AMLSyncEngineCaps.h"

#include <fstream>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

// an ordinary function AEChannelInfo.cpp reaches, defined here
CAEChannelInfo CAEUtil::GuessChLayout(const unsigned int)
{
  return CAEChannelInfo();
}

using AMLSyncEngine::CapsReopen;
using AMLSyncEngine::CapsReopenNeeded;
using AMLSyncEngine::CapsReopenWhy;

namespace
{
const AEChannel CH_2_0[] = {AE_CH_FL, AE_CH_FR, AE_CH_NULL};
const AEChannel CH_5_1[] = {AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_BL, AE_CH_BR, AE_CH_NULL};
const AEChannel CH_5_1_ALSA[] = {AE_CH_FL, AE_CH_FR, AE_CH_BL, AE_CH_BR, AE_CH_FC, AE_CH_LFE,
                                 AE_CH_NULL};
const AEChannel CH_7_1[] = {AE_CH_FL, AE_CH_FR, AE_CH_FC, AE_CH_LFE, AE_CH_BL,
                            AE_CH_BR, AE_CH_SL, AE_CH_SR,  AE_CH_NULL};

AEAudioFormat Pcm(const AEChannel* layout, AEDataFormat fmt = AE_FMT_FLOAT, unsigned int rate = 48000)
{
  AEAudioFormat f;
  f.m_dataFormat = fmt;
  f.m_sampleRate = rate;
  f.m_channelLayout = CAEChannelInfo(layout);
  return f;
}

AEAudioFormat Raw(CAEStreamInfo::DataType type, unsigned int rate = 48000)
{
  AEAudioFormat f;
  f.m_dataFormat = AE_FMT_RAW;
  f.m_sampleRate = rate;
  f.m_streamInfo.m_type = type;
  f.m_channelLayout = CAEChannelInfo(CH_2_0);
  return f;
}

// a bitstream as the ALSA sink opens it: the 16-bit PCM that carries it, its channels AE_CH_RAW, one
// per slot (CAESinkALSA::Initialize, GetChannelLayoutRaw: 2 for AC-3, E-AC-3 and DTS, 8 for TrueHD
// and DTS-HD MA). They print as FL, FR, ... (CAEChannelInfo's string), as in the box's log.
AEAudioFormat Carried(CAEStreamInfo::DataType type, unsigned int rate = 48000, unsigned int slots = 2)
{
  AEAudioFormat f = Raw(type, rate);
  f.m_dataFormat = AE_FMT_S16NE;
  CAEChannelInfo carrier;
  for (unsigned int i = 0; i < slots; ++i)
    carrier += AE_CH_RAW;
  f.m_channelLayout = carrier;
  return f;
}

// the engine's device as Kodi listed it on the box with Virtual Sound off
// (kodi.log, 2026-11-27 19:31:16): 8 channels, S24NE4 S32NE S16NE S16LE RAW
CAEDeviceInfo Engine(const AEChannel* channels = CH_7_1)
{
  CAEDeviceInfo d;
  d.m_deviceName = "hdmi:CARD=YSE,DEV=0";
  d.m_channels = CAEChannelInfo(channels);
  d.m_sampleRates = {32000, 44100, 48000, 88200, 96000, 176400, 192000};
  d.m_dataFormats = {AE_FMT_S24NE4, AE_FMT_S32NE, AE_FMT_S16NE, AE_FMT_S16LE, AE_FMT_RAW};
  d.m_streamTypes = {CAEStreamInfo::STREAM_TYPE_AC3, CAEStreamInfo::STREAM_TYPE_EAC3,
                     CAEStreamInfo::STREAM_TYPE_TRUEHD};
  return d;
}

std::string Read(const std::string& rel)
{
  std::ifstream in(std::string(KODI_SOURCE_DIR) + "/" + rel);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}

// the body of a function defined in src, up to the next one at column 0
std::string Body(const std::string& src, const std::string& signature)
{
  const size_t at = src.find(signature);
  if (at == std::string::npos)
    return {};
  const size_t end = src.find("\n}\n", at);
  return src.substr(at, end == std::string::npos ? std::string::npos : end - at);
}

const char* const ACTIVEAE = "xbmc/cores/AudioEngine/Engines/ActiveAE/ActiveAE.cpp";
const char* const ALSA = "xbmc/cores/AudioEngine/Sinks/AESinkALSA.cpp";
} // namespace

// The box's case: Kodi set to 2.0, a 5.1 AC-3 decoded after Virtual Sound
// went off, the sink open at 2.0 S24NE4 48 kHz; listed again, the device still
// offers that: no reopen.
TEST(EngineCapsReopen, ASinkTheDeviceStillOffersIsNotReopened)
{
  const CAEDeviceInfo now = Engine();
  EXPECT_FALSE(CapsReopenNeeded(Pcm(CH_2_0), Pcm(CH_2_0, AE_FMT_S24NE4), &now));
  // the device's channel order is not a change of what was opened
  EXPECT_FALSE(CapsReopenNeeded(Pcm(CH_5_1), Pcm(CH_5_1_ALSA, AE_FMT_S24NE4), &now));
  // nor a layout opened wider than asked
  EXPECT_FALSE(CapsReopenNeeded(Pcm(CH_5_1), Pcm(CH_7_1, AE_FMT_S24NE4), &now));
  // a bitstream the device still takes, as the sink opened it (Virtual Sound on, an AC-3 passed
  // through: box 2026-11-28, the first build of 29_20 took its 16-bit carrier for a PCM asked for
  // in place of the bitstream and reopened at every On; the second took its AE_CH_RAW slots for
  // channels the device no longer lists, and still did: debug log 2026-11-28 03:32:33, the listing
  // offering RAW, AC-3, 48 kHz and eight channels)
  EXPECT_EQ(CapsReopenWhy(Raw(CAEStreamInfo::STREAM_TYPE_AC3),
                          Carried(CAEStreamInfo::STREAM_TYPE_AC3), &now),
            CapsReopen::NONE);
  EXPECT_EQ(CapsReopenWhy(Raw(CAEStreamInfo::STREAM_TYPE_TRUEHD, 192000),
                          Carried(CAEStreamInfo::STREAM_TYPE_TRUEHD, 192000, 8), &now),
            CapsReopen::NONE);
  EXPECT_EQ(CapsReopenWhy(Raw(CAEStreamInfo::STREAM_TYPE_EAC3, 192000),
                          Carried(CAEStreamInfo::STREAM_TYPE_EAC3, 192000), &now),
            CapsReopen::NONE);
}

// What 29_17 is for: a 5.1 film sent as a 2-channel downmix because the TV
// offered two; Virtual Sound on offers eight: reopened.
TEST(EngineCapsReopen, ASinkThatGotFewerChannelsThanAskedReopens)
{
  const CAEDeviceInfo now = Engine();
  EXPECT_EQ(CapsReopenWhy(Pcm(CH_5_1), Pcm(CH_2_0, AE_FMT_S24NE4), &now),
            CapsReopen::FEWER_CHANNELS);
}

// The device no longer offers what is open: its channels, rate, sample format
// or bitstream.
TEST(EngineCapsReopen, ASinkTheDeviceNoLongerOffersReopens)
{
  const CAEDeviceInfo stereo = Engine(CH_2_0);
  EXPECT_TRUE(CapsReopenNeeded(Pcm(CH_7_1), Pcm(CH_7_1, AE_FMT_S24NE4), &stereo));
  CAEDeviceInfo slow = Engine();
  slow.m_sampleRates = {44100};
  EXPECT_TRUE(CapsReopenNeeded(Pcm(CH_2_0), Pcm(CH_2_0, AE_FMT_S24NE4), &slow));
  CAEDeviceInfo s16 = Engine();
  s16.m_dataFormats = {AE_FMT_S16NE, AE_FMT_RAW};
  EXPECT_TRUE(CapsReopenNeeded(Pcm(CH_2_0), Pcm(CH_2_0, AE_FMT_S24NE4), &s16));
  CAEDeviceInfo pcmOnly = Engine();
  pcmOnly.m_streamTypes.clear();
  EXPECT_EQ(CapsReopenWhy(Raw(CAEStreamInfo::STREAM_TYPE_AC3),
                          Carried(CAEStreamInfo::STREAM_TYPE_AC3), &pcmOnly),
            CapsReopen::STREAM_GONE);
  CAEDeviceInfo noRaw = Engine();
  noRaw.m_dataFormats = {AE_FMT_S24NE4, AE_FMT_S16NE};
  EXPECT_EQ(CapsReopenWhy(Raw(CAEStreamInfo::STREAM_TYPE_AC3),
                          Carried(CAEStreamInfo::STREAM_TYPE_AC3), &noRaw),
            CapsReopen::RAW_GONE);
  CAEDeviceInfo noCarrier = Engine();
  noCarrier.m_sampleRates = {48000};
  EXPECT_EQ(CapsReopenWhy(Raw(CAEStreamInfo::STREAM_TYPE_EAC3, 192000),
                          Carried(CAEStreamInfo::STREAM_TYPE_EAC3, 192000), &noCarrier),
            CapsReopen::CARRIER_RATE_GONE);
  // a TrueHD's eight slots on a device that offers two
  EXPECT_EQ(CapsReopenWhy(Raw(CAEStreamInfo::STREAM_TYPE_TRUEHD, 192000),
                          Carried(CAEStreamInfo::STREAM_TYPE_TRUEHD, 192000, 8), &stereo),
            CapsReopen::CARRIER_CHANNELS_GONE);
  // and what each PCM case says
  EXPECT_EQ(CapsReopenWhy(Pcm(CH_7_1), Pcm(CH_7_1, AE_FMT_S24NE4), &stereo),
            CapsReopen::CHANNELS_GONE);
  EXPECT_EQ(CapsReopenWhy(Pcm(CH_2_0), Pcm(CH_2_0, AE_FMT_S24NE4), &slow), CapsReopen::RATE_GONE);
  EXPECT_EQ(CapsReopenWhy(Pcm(CH_2_0), Pcm(CH_2_0, AE_FMT_S24NE4), &s16), CapsReopen::FORMAT_GONE);
}

// Not what was asked (a rate converted), or the device not listed at all:
// reopened, as a device change would.
TEST(EngineCapsReopen, ASinkNotOpenedAsAskedOrADeviceGoneReopens)
{
  const CAEDeviceInfo now = Engine();
  EXPECT_EQ(CapsReopenWhy(Pcm(CH_2_0, AE_FMT_FLOAT, 44100), Pcm(CH_2_0, AE_FMT_S24NE4), &now),
            CapsReopen::OTHER_RATE);
  EXPECT_EQ(CapsReopenWhy(Pcm(CH_2_0), Pcm(CH_2_0, AE_FMT_S24NE4), nullptr),
            CapsReopen::NOT_LISTED);
  EXPECT_TRUE(CapsReopenNeeded(Pcm(CH_2_0), Pcm(CH_2_0, AE_FMT_S24NE4), nullptr));
}

// The watcher asks for the caps change, not the hotplug's device change.
TEST(EngineCapsReopen, TheWatcherAsksForACapsChange)
{
  const std::string alsa = Read(ALSA);
  ASSERT_FALSE(alsa.empty());
  EXPECT_NE(alsa.find("ae->DeviceCapsChange(due.mayReopen, due.number);"), std::string::npos);
  EXPECT_EQ(alsa.find("ae->DeviceChange();"), std::string::npos);
  // what ActiveAE answered goes to the follower before it decides, and to the add-on's file
  const std::string run = Body(alsa, "  void Run()");
  ASSERT_FALSE(run.empty());
  const size_t take = run.find("follower.Answered(ask, answer);");
  const size_t due = run.find("follower.Due(generation, playing);");
  ASSERT_NE(take, std::string::npos);
  ASSERT_NE(due, std::string::npos);
  EXPECT_LT(take, due);
  EXPECT_NE(run.find("AMLSyncEngine::WriteCapsLine(line);"), std::string::npos);
}

// 29_31: a reopen under a paused film has the player put its stream back on the film's time
// before "reopened" is written; the player alone makes the seek, as an audio stream switch does,
// and says it made at the streams' sync. No sink open of any other cause asks anything.
TEST(EngineCapsReopen, AReopenUnderAPausedFilmRestoresItsStreamFirst)
{
  const std::string alsa = Read(ALSA);
  const std::string run = Body(alsa, "  void Run()");
  ASSERT_FALSE(run.empty());
  const size_t reopened = run.find("follower.TakeReopened() && paused && appPlayer->CanSeek()");
  const size_t ask = run.find("restoring = AMLSyncEngine::AskRestoreSeek();");
  const size_t hold = run.find("follower.HoldReopened(true);");
  const size_t made = run.find("AMLSyncEngine::IsRestoreSeekMade(*restoring)");
  const size_t release = run.find("follower.HoldReopened(false);");
  const size_t write = run.find("AMLSyncEngine::WriteCapsLine(line);");
  for (size_t at : {reopened, ask, hold, made, release, write})
    ASSERT_NE(at, std::string::npos);
  EXPECT_LT(reopened, ask);
  EXPECT_LT(ask, hold);
  EXPECT_LT(hold, made);
  EXPECT_LT(made, release);
  EXPECT_LT(release, write);
  EXPECT_EQ(Read("xbmc/utils/AMLSyncEngine.h").find("SinkOpenListener"), std::string::npos);

  const std::string player = Read("xbmc/cores/VideoPlayer/VideoPlayer.cpp");
  const size_t take = player.find("m_processInfo->RestoreSeekAsked(); ask != m_restoreSeekTaken");
  const size_t messages = player.find("HandleMessages();", take);
  ASSERT_NE(take, std::string::npos);
  ASSERT_NE(messages, std::string::npos);
  const std::string taken = player.substr(take, messages - take);
  for (const char* part : {"m_State.canseek && !m_pInputStream->IsRealtime()",
                           "m_playSpeed == DVD_PLAYSPEED_PAUSE", "mode.accurate = true;",
                           "mode.trickplay = true;", "mode.sync = true;",
                           "m_messenger.Put(std::make_shared<CDVDMsgPlayerSeek>(mode));",
                           "m_processInfo->SetRestoreSeekMade(ask);"})
    EXPECT_NE(taken.find(part), std::string::npos) << part;
  EXPECT_EQ(taken.find("OnPlayBackSeek"), std::string::npos);
  EXPECT_NE(player.find("m_processInfo->SetRestoreSeekMade(std::exchange(m_restoreSeekFlushed, 0u));"),
            std::string::npos);
}

// ActiveAE lists the devices again and decides before anything is unconfigured;
// a reopen that is needed waits while a player plays; a sink with no stream
// reopens as before. Every way out answers the ask.
TEST(EngineCapsReopen, ActiveAEDecidesBeforeItUnconfigures)
{
  const std::string src = Read(ACTIVEAE);
  ASSERT_FALSE(src.empty());
  EXPECT_NE(src.find("HandleEngineCapsChange(caps->mayReopen, caps->ask);"), std::string::npos);
  const std::string handler =
      Body(src, "void CActiveAE::HandleEngineCapsChange(bool mayReopen, unsigned int ask)");
  ASSERT_FALSE(handler.empty());
  const size_t list = handler.find("m_sink.EnumerateSinkList(true, \"\");");
  const size_t decide = handler.find("AMLSyncEngine::CapsReopenWhy(m_sinkRequestFormat, m_sinkFormat,");
  const size_t kept = handler.find("AMLSyncEngine::AnswerCaps(ask, AMLSyncEngine::CapsAnswer::KEPT);");
  const size_t waits = handler.find("if (!mayReopen)");
  const size_t waitsAnswer = handler.find("AMLSyncEngine::AnswerCaps(ask, AMLSyncEngine::CapsAnswer::WAITS);");
  const size_t unconfigure = handler.find("UnconfigureSink();");
  const size_t reopened = handler.find("AMLSyncEngine::AnswerCaps(ask, AMLSyncEngine::CapsAnswer::REOPENED);");
  for (size_t at : {list, decide, kept, waits, waitsAnswer, unconfigure, reopened})
    ASSERT_NE(at, std::string::npos);
  EXPECT_LT(list, decide);
  EXPECT_LT(decide, kept);
  EXPECT_LT(kept, waits);
  EXPECT_LT(waits, waitsAnswer);
  EXPECT_LT(waitsAnswer, unconfigure);
  EXPECT_LT(unconfigure, reopened);
  EXPECT_NE(handler.find("if (!m_streams.empty())"), std::string::npos);
  // the condition is said whenever a sink reopens or waits to
  EXPECT_NE(handler.find("AMLSyncEngine::CapsReopenName(why)"), std::string::npos);
  // where nothing is open to keep (waiting for the init, after an error, suspended) the ask is
  // answered too, and a queued one is never purged unanswered
  size_t answered = 0;
  for (size_t at = src.find("AnswerCapsChange(msg, AMLSyncEngine::CapsAnswer::REOPENED);");
       at != std::string::npos;
       at = src.find("AnswerCapsChange(msg, AMLSyncEngine::CapsAnswer::REOPENED);", at + 1))
    ++answered;
  EXPECT_EQ(answered, 3u);
  EXPECT_EQ(src.find("PurgeOut(CActiveAEControlProtocol::DEVICECAPSCHANGE)"), std::string::npos);
}

// Whatever reconfigures the sink, a stream whose queue was flushed with it is
// put on the clock again, not left in sync against samples that are gone.
TEST(EngineCapsReopen, AFlushOfAStreamsQueueRestartsItsSync)
{
  const std::string src = Read(ACTIVEAE);
  const std::string configure = Body(src, "void CActiveAE::Configure(AEAudioFormat *desiredFmt)");
  ASSERT_FALSE(configure.empty());
  const size_t flush = configure.find("(*it)->m_processingBuffers->Flush();");
  ASSERT_NE(flush, std::string::npos);
  const size_t restart = configure.find("(*it)->m_syncState = CAESyncInfo::AESyncState::SYNC_START;", flush);
  ASSERT_NE(restart, std::string::npos);
  EXPECT_LT(restart, configure.find("(*it)->m_processingBuffers.reset();", flush));
}

// 29_22: a renderer takes the stream's own channels, a receiver what the speaker setting says. When
// a renderer comes or goes on the engine's device the stream asks for another layout, and the sink
// reopens for it even though the device still offers what is open: Virtual Sound on with a 5.1 film
// opened at the 2.0 the setting asked for (box 12-01: the renderer took "S24_LE x 2" for an AAC 5.1
// film), and off with the 5.1 the renderer took (the receiver gets the setting's 2.0 again).
TEST(EngineCapsReopen, ARendererComingOrGoingReopensForTheLayoutTheStreamAsksNow)
{
  const CAEDeviceInfo now = Engine();
  const AEAudioFormat stereo = Pcm(CH_2_0);
  const AEAudioFormat surround = Pcm(CH_5_1);
  // on: asked 2.0, opened 2.0, the stream asks its 5.1 now
  EXPECT_EQ(CapsReopenWhy(stereo, Pcm(CH_2_0, AE_FMT_S24NE4), &now, &surround),
            CapsReopen::ASKS_OTHER);
  // off: asked and opened 5.1 (the device's order), the setting asks 2.0 now
  EXPECT_EQ(CapsReopenWhy(surround, Pcm(CH_5_1_ALSA, AE_FMT_S24NE4), &now, &stereo),
            CapsReopen::ASKS_OTHER);
  // a stereo film asks 2.0 either way: kept
  EXPECT_EQ(CapsReopenWhy(stereo, Pcm(CH_2_0, AE_FMT_S24NE4), &now, &stereo), CapsReopen::NONE);
  // a 5.1 film with the setting at 5.1 asks the same either way: kept
  EXPECT_EQ(CapsReopenWhy(surround, Pcm(CH_5_1_ALSA, AE_FMT_S24NE4), &now, &surround),
            CapsReopen::NONE);
  // a bitstream then and now is the audio player's codec switch (29_04), not a layout
  const AEAudioFormat ac3 = Raw(CAEStreamInfo::STREAM_TYPE_AC3);
  EXPECT_EQ(CapsReopenWhy(ac3, Carried(CAEStreamInfo::STREAM_TYPE_AC3), &now, &ac3),
            CapsReopen::NONE);
  // PCM encoded to AC-3 for a 2.0 receiver (the transcode setting), the renderer there now: its
  // PCM is asked, not the encode
  EXPECT_EQ(CapsReopenWhy(ac3, Carried(CAEStreamInfo::STREAM_TYPE_AC3), &now, &surround),
            CapsReopen::ASKS_OTHER);
  EXPECT_EQ(CapsReopenWhy(surround, Pcm(CH_5_1_ALSA, AE_FMT_S24NE4), &now, &ac3),
            CapsReopen::ASKS_OTHER);
  // no renderer came or went: decided as before, whatever the stream would ask
  EXPECT_EQ(CapsReopenWhy(stereo, Pcm(CH_2_0, AE_FMT_S24NE4), &now, nullptr), CapsReopen::NONE);
  EXPECT_FALSE(CapsReopenNeeded(stereo, Pcm(CH_2_0, AE_FMT_S24NE4), &now));
  // a device not listed is still that
  EXPECT_EQ(CapsReopenWhy(stereo, Pcm(CH_2_0, AE_FMT_S24NE4), nullptr, &surround),
            CapsReopen::NOT_LISTED);
}

// Where 29_22 sits in ActiveAE, read from the patched tree: the settings give way to the renderer
// only while it renders, the speaker setting's downmix and its AC-3 encode are both skipped, a
// fixed configuration stands, and the caps change hands the decision what the stream asks now only
// when a renderer came or went since the sink was asked.
TEST(EngineCapsReopen, ActiveAEGivesARendererTheStreamsOwnLayout)
{
  const std::string src = Read(ACTIVEAE);
  ASSERT_FALSE(src.empty());
  const std::string helper = Body(src, "bool RendererTakesPcm(const std::string& device)");
  ASSERT_FALSE(helper.empty());
  EXPECT_NE(helper.find("CAESinkFactory::RendererDecodes(device, AEAudioFormat()) != RendererTake::NONE"),
            std::string::npos);

  const std::string apply = Body(src, "void CActiveAE::ApplySettingsToFormat(AEAudioFormat& format,");
  ASSERT_FALSE(apply.empty());
  const size_t renders = apply.find("const bool renders = RendererTakesPcm(settings.device);");
  const size_t pcmOnly = apply.find("const bool renderer = renders && format.m_dataFormat != AE_FMT_RAW;");
  const size_t notFixed =
      apply.find("const bool streamLayout = renderer && settings.config != AE_CONFIG_FIXED;");
  const size_t remembered = apply.find("m_sinkRequestRenders = renders;");
  const size_t transcode = apply.find("else if (settings.channels <= AE_CH_LAYOUT_2_0 && // no multichannel pcm\n           !renderer &&");
  const size_t speakers = apply.find("if (!streamLayout &&\n        ((format.m_channelLayout.Count() > 2) ||");
  const size_t own = apply.find("else if (streamLayout && format.m_channelLayout.Count() > 2)");
  const size_t eight = apply.find("format.m_channelLayout.ResolveChannels(AE_CH_LAYOUT_7_1);", own);
  const size_t kept = apply.find("m_internalFormat.m_channelLayout.ContainsChannels(format.m_channelLayout)", own);
  const size_t stereoKeep = apply.find("// don't change from multi to stereo in AUTO mode");
  for (size_t at : {renders, pcmOnly, notFixed, remembered, transcode, speakers, own, eight, kept, stereoKeep})
    ASSERT_NE(at, std::string::npos);
  EXPECT_LT(remembered, transcode);
  EXPECT_LT(speakers, own);
  EXPECT_LT(own, stereoKeep);
  EXPECT_LT(kept, stereoKeep);

  const std::string handler =
      Body(src, "void CActiveAE::HandleEngineCapsChange(bool mayReopen, unsigned int ask)");
  ASSERT_FALSE(handler.empty());
  const size_t asks = handler.find("ApplySettingsToFormat(asks, m_settings);");
  const size_t moved =
      handler.find("const bool rendererMoved = RendererTakesPcm(m_settings.device) != m_sinkRequestRenders;");
  const size_t decide = handler.find("rendererMoved ? &asks : nullptr);");
  for (size_t at : {asks, moved, decide})
    ASSERT_NE(at, std::string::npos);
  EXPECT_LT(asks, decide);
  EXPECT_LT(moved, decide);
}

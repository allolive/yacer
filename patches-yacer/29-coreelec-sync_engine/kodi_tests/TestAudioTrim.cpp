/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Audio PLL trimming: the engine's flag Kodi writes and when the core may be
// restarted with it (never while anything plays: a restart cuts its sound),
// and the notice that playback is not on the engine.

#include "utils/AMLSyncEngine.h"

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#include <sys/stat.h>
#include <unistd.h>

#include <gtest/gtest.h>

using namespace AMLSyncEngine;

namespace
{
constexpr int64_t S = 1000000000;

std::string Read(const std::string& path)
{
  std::ifstream f(path);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

class AudioTrim : public ::testing::Test
{
protected:
  void SetUp() override
  {
    char tmpl[] = "/tmp/yse-trim-XXXXXX";
    ASSERT_NE(mkdtemp(tmpl), nullptr);
    m_dir = tmpl;
  }
  void TearDown() override { EXPECT_EQ(std::system(("rm -rf " + m_dir).c_str()), 0); }

  // a /proc with one process per name
  std::string Proc(std::initializer_list<const char*> comms)
  {
    const std::string root = m_dir + "/proc";
    mkdir(root.c_str(), 0755);
    mkdir((root + "/self").c_str(), 0755);
    std::ofstream(root + "/self/comm") << "yse-core\n"; // not a pid: never counted
    int pid = 100;
    for (const char* comm : comms)
    {
      const std::string dir = root + "/" + std::to_string(pid++);
      mkdir(dir.c_str(), 0755);
      std::ofstream(dir + "/comm") << comm << "\n";
    }
    return root;
  }

  std::string m_dir;
};
} // namespace

TEST_F(AudioTrim, NoFlagIsNoValue)
{
  EXPECT_EQ(ReadTrimFlag(m_dir + "/yse-trim"), std::nullopt);
}

TEST_F(AudioTrim, TheFlagIsWrittenWholeAndReadBack)
{
  const std::string flag = m_dir + "/yse-trim";
  ASSERT_TRUE(WriteTrimFlag(false, flag));
  EXPECT_EQ(Read(flag), "off\n") << "yse-start reads this word";
  EXPECT_EQ(ReadTrimFlag(flag), false);
  ASSERT_TRUE(WriteTrimFlag(true, flag));
  EXPECT_EQ(Read(flag), "on\n");
  EXPECT_EQ(ReadTrimFlag(flag), true);
  EXPECT_NE(access((flag + ".new").c_str(), F_OK), 0) << "no temporary file left";
}

TEST_F(AudioTrim, AnUnknownWordIsNoValue)
{
  std::ofstream(m_dir + "/yse-trim") << "maybe\n";
  EXPECT_EQ(ReadTrimFlag(m_dir + "/yse-trim"), std::nullopt);
}

TEST_F(AudioTrim, AFlagThatCannotBeWrittenSaysSo)
{
  EXPECT_FALSE(WriteTrimFlag(false, m_dir + "/missing/yse-trim"));
}

// a change in the settings while nothing plays: the core restarts at once
TEST(TrimApply, AChangeWhileIdleIsDueAtOnce)
{
  CTrimApply t(true);
  EXPECT_FALSE(t.Pending());
  EXPECT_FALSE(t.Due(false, 10 * S));
  t.Want(false, false, 10 * S);
  EXPECT_TRUE(t.Pending());
  EXPECT_TRUE(t.Due(false, 10 * S));
  EXPECT_FALSE(t.Pending());
  EXPECT_FALSE(t.Due(false, 11 * S)) << "once";
}

// never while anything plays (paused included: IsPlaying is true then), and
// not in the moment between a playlist's items either
TEST(TrimApply, AChangeDuringPlaybackWaitsForTheStop)
{
  CTrimApply t(true);
  t.Want(false, true, 100 * S);
  for (int64_t at = 100; at < 200; ++at)
    EXPECT_FALSE(t.Due(true, at * S));
  EXPECT_FALSE(t.Due(false, 200 * S)) << "stopped only just";
  EXPECT_FALSE(t.Due(false, 200 * S + TRIM_IDLE_NS - 1));
  EXPECT_TRUE(t.Due(false, 200 * S + TRIM_IDLE_NS));
}

TEST(TrimApply, TheNextItemOfAPlaylistPutsItOffAgain)
{
  CTrimApply t(true);
  t.Want(false, true, 0);
  EXPECT_FALSE(t.Due(true, 50 * S));
  EXPECT_FALSE(t.Due(false, 51 * S)); // the item ended
  EXPECT_FALSE(t.Due(true, 51 * S + S / 2)); // the next one plays
  EXPECT_FALSE(t.Due(false, 51 * S + TRIM_IDLE_NS)) << "the next item stopped only now";
  EXPECT_FALSE(t.Due(true, 90 * S));
  EXPECT_FALSE(t.Due(false, 91 * S));
  EXPECT_TRUE(t.Due(false, 91 * S + TRIM_IDLE_NS));
}

// turned off and on again during the film: the core never restarts
TEST(TrimApply, BackToWhatTheCoreRunsIsNoRestart)
{
  CTrimApply t(true);
  t.Want(false, true, 0);
  t.Want(true, true, S);
  EXPECT_FALSE(t.Pending());
  EXPECT_FALSE(t.Due(false, 100 * S));
}

// a change while it plays, made before the core picked an earlier one up
TEST(TrimApply, TheLastValueIsTheOneApplied)
{
  CTrimApply t(false);
  t.Want(true, false, 0);
  ASSERT_TRUE(t.Due(false, 0));
  t.Want(false, true, S);
  EXPECT_TRUE(t.Pending());
  EXPECT_FALSE(t.Due(false, 2 * S)) << "the stop";
  EXPECT_TRUE(t.Due(false, 2 * S + TRIM_IDLE_NS));
  EXPECT_FALSE(t.Pending());
}

TEST(Bypass, TheEnginesDeviceWithTheEngineRunningIsNone)
{
  EXPECT_EQ(BypassFor("ALSA:hdmi:CARD=YSE,DEV=0", true), Bypass::NONE);
  EXPECT_EQ(BypassFor("ALSA:hdmi:CARD=YSE,DEV=0|YSE, HDMI", true), Bypass::NONE);
}

TEST(Bypass, AnotherDeviceIsKodisOwnHandling)
{
  for (const char* device : {"ALSA:hdmi:CARD=AMLAUGESOUND,DEV=0|AML-AUGESOUND",
                             "ALSA:@|Default (AML-AUGESOUND Analog)", "ALSA:hw:CARD=YSEX,DEV=0",
                             "PULSE:Default", ""})
  {
    EXPECT_EQ(BypassFor(device, true), Bypass::DEVICE) << device;
    EXPECT_EQ(BypassFor(device, false), Bypass::DEVICE) << device;
  }
}

// the engine's device with its daemons down hands Kodi the AML card's own PCM
TEST(Bypass, TheEnginesDeviceWithTheEngineDown)
{
  EXPECT_EQ(BypassFor("ALSA:hdmi:CARD=YSE,DEV=0", false), Bypass::ENGINE_DOWN);
}

TEST_F(AudioTrim, TheEngineRunsWithBothDaemons)
{
  EXPECT_TRUE(EngineRunning(Proc({"kodi.bin", "yse-holder", "systemd", "yse-core"})));
}

TEST_F(AudioTrim, OneDaemonIsTheEngineDown)
{
  EXPECT_FALSE(EngineRunning(Proc({"kodi.bin", "yse-holder"})));
}

TEST_F(AudioTrim, NoDaemonIsTheEngineDown)
{
  EXPECT_FALSE(EngineRunning(Proc({"kodi.bin"})));
  EXPECT_FALSE(EngineRunning(m_dir + "/no-proc"));
}

// a name that only starts the same is another process
TEST_F(AudioTrim, OnlyTheDaemonsOwnNamesCount)
{
  EXPECT_FALSE(EngineRunning(Proc({"yse-holder-test", "yse-core2"})));
}

// once per boot: the marker lives in /run, a Kodi restart does not show it again
TEST_F(AudioTrim, TheNoticeIsShownOnce)
{
  const std::string marker = m_dir + "/noticed";
  EXPECT_TRUE(FirstNoticeThisBoot(marker));
  EXPECT_FALSE(FirstNoticeThisBoot(marker));
  EXPECT_FALSE(FirstNoticeThisBoot(marker));
}

// no marker possible: still shown (Kodi keeps it to once per run itself)
TEST_F(AudioTrim, NoMarkerStillShowsIt)
{
  EXPECT_TRUE(FirstNoticeThisBoot(m_dir + "/missing/noticed"));
}

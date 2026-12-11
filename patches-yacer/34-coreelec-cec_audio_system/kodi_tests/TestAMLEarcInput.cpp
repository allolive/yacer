/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  Whether the board's eARC input is switched on, read from the sound card's PCM list. The
 *  function is the shipped one, cut out of AMLUtils.cpp by this directory's CMakeLists.txt
 *  (the rest of that file needs the settings and the windowing), with the file it reads,
 *  /proc/asound/pcm, replaced by kPcmFile: the file each test writes.
 */

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

namespace
{
// what the shipped function reads in place of /proc/asound/pcm
std::string pcmFile;
}

#define kPcmFile pcmFile
#include "AMLEarcInputFunction.inc"
#undef kPcmFile

namespace
{
// The sound card of an AM9 Pro as /proc/asound/pcm lists it, one line per device. The eARC
// receiver is 00-04: capture only.
const char* const kWithoutEarc =
    "00-00: SPDIF-B-dummy soc:dummy-0 :  : playback 1\n"
    "00-01: TDM-C-es8388 ES8388.5-0010-1 :  : playback 1 : capture 1\n"
    "00-02: SPDIF-dummy soc:dummy-2 :  : playback 1 : capture 1\n"
    "00-03: TDM-B-dummy soc:dummy-3 :  : playback 1 : capture 1\n";
const char* const kEarcLine = "00-04: EARC/ARC-dummy-alsaPORT-earc soc:dummy-4 :  : capture 1\n";
const char* const kHdmiLine = "01-00: HDMI : HDMI : playback 1 : capture 1\n";

class AMLEarcInput : public ::testing::Test
{
protected:
  void SetUp() override
  {
    char name[] = "/tmp/yacer-pcm-XXXXXX";
    int fd = mkstemp(name);
    ASSERT_GE(fd, 0);
    close(fd);
    m_path = name;
    pcmFile = m_path;
  }
  void TearDown() override { std::remove(m_path.c_str()); }

  void Write(const std::string& text)
  {
    std::ofstream out(m_path, std::ios::trunc);
    out << text;
  }

  std::string m_path;
};
} // namespace

TEST_F(AMLEarcInput, TheBoxWithTheInputOnHasTheReceiverCapture)
{
  Write(std::string(kWithoutEarc) + kEarcLine + kHdmiLine);
  EXPECT_TRUE(aml_earc_input_present());
}

TEST_F(AMLEarcInput, TheSameCardWithoutTheReceiverLineHasNoInput)
{
  Write(std::string(kWithoutEarc) + kHdmiLine);
  EXPECT_FALSE(aml_earc_input_present());
}

TEST_F(AMLEarcInput, AnEarcDeviceThatOnlyPlaysIsTheOutputNotTheInput)
{
  Write(std::string(kWithoutEarc) +
        "00-04: EARC/ARC-dummy-alsaPORT-earc soc:dummy-4 :  : playback 1\n" + kHdmiLine);
  EXPECT_FALSE(aml_earc_input_present());
}

// Only the receiver's own link: another device that names EARC and captures is not it, nor is a
// device of the eARC DAI on another link, nor "capture" in a device's name.
TEST_F(AMLEarcInput, OnlyTheReceiversOwnCaptureDeviceIsTheInput)
{
  Write(std::string(kWithoutEarc) + "00-05: TDM-A-EARC-dummy soc:dummy-5 :  : capture 1\n" +
        kHdmiLine);
  EXPECT_FALSE(aml_earc_input_present());
  Write(std::string(kWithoutEarc) +
        "00-04: EARC/ARC-dummy-alsaPORT-spdif soc:dummy-4 :  : capture 1\n" + kHdmiLine);
  EXPECT_FALSE(aml_earc_input_present());
  Write(std::string(kWithoutEarc) + "01-00: HDMI : EARC/ARC capture : playback 1\n");
  EXPECT_FALSE(aml_earc_input_present());
  Write(std::string(kWithoutEarc) +
        "00-04: EARC/ARC-dummy-alsaPORT-earc soc:dummy-4 : EARC capture : playback 1\n");
  EXPECT_FALSE(aml_earc_input_present());
}

TEST_F(AMLEarcInput, AMissingFileHasNoInput)
{
  std::remove(m_path.c_str());
  EXPECT_FALSE(aml_earc_input_present());
}

TEST_F(AMLEarcInput, AnEmptyFileHasNoInput)
{
  Write("");
  EXPECT_FALSE(aml_earc_input_present());
}

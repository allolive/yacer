// yse-start picks the CPU both daemons pin to. On the box it read the CPU
// count with nproc, which CoreELEC's busybox does not have: the CPU came out
// -1, the core refused the argument (usage, status 2) and never ran, and the
// holder ran without SCHED_FIFO. Run here with a PATH holding only what the
// script needs from busybox (sh, sed, head, grep), no nproc.

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#include <gtest/gtest.h>
#include <unistd.h>

namespace
{
std::string Read(const std::string& path)
{
  std::ifstream f(path);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

class Start : public ::testing::Test
{
protected:
  void SetUp() override
  {
    char tmpl[] = "/tmp/yse-start-XXXXXX";
    ASSERT_NE(mkdtemp(tmpl), nullptr);
    m_dir = tmpl;
    ASSERT_EQ(std::system(("mkdir -p " + m_dir + "/bin " + m_dir + "/path").c_str()), 0);
    // the daemons: their arguments, one line each
    for (const char* d : {"yse-holder", "yse-core"})
    {
      const std::string p = m_dir + "/bin/" + d;
      std::ofstream(p) << "#!/bin/sh\necho \"" << d << "${*:+ $*}\" >> " << m_dir << "/args\n";
      ASSERT_EQ(std::system(("chmod +x " + p).c_str()), 0);
    }
    // a PATH with the tools the script uses and nothing else
    for (const char* t : {"sh", "sed", "head", "grep"})
    {
      const std::string cmd = "ln -s \"$(command -v " + std::string(t) + ")\" " + m_dir + "/path/" + t;
      ASSERT_EQ(std::system(cmd.c_str()), 0);
    }
  }
  void TearDown() override { EXPECT_EQ(std::system(("rm -rf " + m_dir).c_str()), 0); }

  void CpuInfo(int processors, const std::string& serial)
  {
    std::ofstream f(m_dir + "/cpuinfo");
    for (int i = 0; i < processors; ++i)
      f << "processor\t: " << i << "\nBogoMIPS\t: 48.00\n\n";
    f << "Serial\t\t: " << serial << "\n";
  }

  std::string Run(const std::string& which, const std::string& env = "")
  {
    const std::string cmd = "env -i PATH=" + m_dir + "/path YSE_CPUINFO=" + m_dir + "/cpuinfo YSE_BIN=" +
                            m_dir + "/bin " + env + " " + m_dir + "/path/sh " YSE_START " " + which;
    EXPECT_EQ(std::system(cmd.c_str()), 0) << cmd;
    return Read(m_dir + "/args");
  }

  std::string m_dir;
};
} // namespace

// the box: four A55s (S6, serial 48...): the last CPU, for both daemons
TEST_F(Start, FourCoresWithoutNprocPinsTheLast)
{
  CpuInfo(4, "48080b0000000000000000000000abcd");
  EXPECT_EQ(Run("holder"), "yse-holder --log-file /storage/.kodi/temp/yse.log --rt-cpu 3\n");
}

TEST_F(Start, TheCoreGetsThePageAndTheSameCpu)
{
  CpuInfo(4, "48080b0000000000000000000000abcd");
  EXPECT_EQ(Run("core"), "yse-core --page /run/yse/page --start-file /run/yse/start --lead-in-ms 500 --rt-cpu 3 --log-file /storage/.kodi/temp/yse.log\n");
}

// g12b (serial 29...): the second A53
TEST_F(Start, G12bPinsCpu1)
{
  CpuInfo(6, "290b0a0000000000000000000000abcd");
  EXPECT_EQ(Run("core"), "yse-core --page /run/yse/page --start-file /run/yse/start --lead-in-ms 500 --rt-cpu 1 --log-file /storage/.kodi/temp/yse.log\n");
}

// a CPU it cannot name (an override past the last, a count it cannot read):
// started unpinned rather than given an argument the daemon refuses
TEST_F(Start, ACpuItCannotNameIsNoArgument)
{
  CpuInfo(4, "48080b0000000000000000000000abcd");
  EXPECT_EQ(Run("core", "YSE_RT_CPU=7"), "yse-core --page /run/yse/page --start-file /run/yse/start --lead-in-ms 500 --log-file /storage/.kodi/temp/yse.log\n");
}

TEST_F(Start, NoProcessorLinesIsNoArgument)
{
  CpuInfo(0, "48080b0000000000000000000000abcd");
  EXPECT_EQ(Run("holder"), "yse-holder --log-file /storage/.kodi/temp/yse.log\n");
}

// "Audio PLL trimming" off: Kodi writes "off" to the engine's flag, and the
// core starts without its trim
TEST_F(Start, TheTrimFlagOffStartsTheCoreWithoutTrim)
{
  CpuInfo(4, "48080b0000000000000000000000abcd");
  std::ofstream(m_dir + "/yse-trim") << "off\n";
  EXPECT_EQ(Run("core", "YSE_TRIM=" + m_dir + "/yse-trim"),
            "yse-core --page /run/yse/page --start-file /run/yse/start --lead-in-ms 500 --rt-cpu 3 --no-trim --log-file /storage/.kodi/temp/yse.log\n");
}

TEST_F(Start, TheTrimFlagOnOrAbsentTrims)
{
  CpuInfo(4, "48080b0000000000000000000000abcd");
  EXPECT_EQ(Run("core", "YSE_TRIM=" + m_dir + "/no-such-file"),
            "yse-core --page /run/yse/page --start-file /run/yse/start --lead-in-ms 500 --rt-cpu 3 --log-file /storage/.kodi/temp/yse.log\n");
  std::ofstream(m_dir + "/yse-trim") << "on\n";
  EXPECT_EQ(Run("core", "YSE_TRIM=" + m_dir + "/yse-trim"),
            "yse-core --page /run/yse/page --start-file /run/yse/start --lead-in-ms 500 --rt-cpu 3 --log-file /storage/.kodi/temp/yse.log\n"
            "yse-core --page /run/yse/page --start-file /run/yse/start --lead-in-ms 500 --rt-cpu 3 --log-file /storage/.kodi/temp/yse.log\n");
}

// a flag without its newline, or with blanks around it, still says off;
// anything else is not off
TEST_F(Start, TheTrimFlagIsReadAsOneWord)
{
  CpuInfo(4, "48080b0000000000000000000000abcd");
  std::ofstream(m_dir + "/yse-trim") << "  off";
  EXPECT_EQ(Run("core", "YSE_TRIM=" + m_dir + "/yse-trim"),
            "yse-core --page /run/yse/page --start-file /run/yse/start --lead-in-ms 500 --rt-cpu 3 --no-trim --log-file /storage/.kodi/temp/yse.log\n");
  std::ofstream(m_dir + "/yse-trim2") << "offline\n";
  EXPECT_EQ(Run("core", "YSE_TRIM=" + m_dir + "/yse-trim2"),
            "yse-core --page /run/yse/page --start-file /run/yse/start --lead-in-ms 500 --rt-cpu 3 --no-trim --log-file /storage/.kodi/temp/yse.log\n"
            "yse-core --page /run/yse/page --start-file /run/yse/start --lead-in-ms 500 --rt-cpu 3 --log-file /storage/.kodi/temp/yse.log\n");
}

// the holder has no trim to turn off
TEST_F(Start, TheHolderIgnoresTheTrimFlag)
{
  CpuInfo(4, "48080b0000000000000000000000abcd");
  std::ofstream(m_dir + "/yse-trim") << "off\n";
  EXPECT_EQ(Run("holder", "YSE_TRIM=" + m_dir + "/yse-trim"), "yse-holder --log-file /storage/.kodi/temp/yse.log --rt-cpu 3\n");
}

// the timed start's lead-in (yse.conf YSE_LEADIN_MS)
TEST_F(Start, TheLeadInComesFromTheConfig)
{
  CpuInfo(4, "48080b0000000000000000000000abcd");
  EXPECT_EQ(Run("core", "YSE_LEADIN_MS=700"), "yse-core --page /run/yse/page --start-file /run/yse/start --lead-in-ms 700 --rt-cpu 3 --log-file /storage/.kodi/temp/yse.log\n");
}

// a lead-in that is not a number: the default (each test its own args log)
TEST_F(Start, ALeadInThatIsNoNumberIsTheDefault)
{
  CpuInfo(4, "48080b0000000000000000000000abcd");
  EXPECT_EQ(Run("core", "YSE_LEADIN_MS=x"), "yse-core --page /run/yse/page --start-file /run/yse/start --lead-in-ms 500 --rt-cpu 3 --log-file /storage/.kodi/temp/yse.log\n");
}

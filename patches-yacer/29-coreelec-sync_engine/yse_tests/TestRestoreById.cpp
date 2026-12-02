// CoreELEC's settings add-on sets Kodi's audio device back at every Kodi
// start from what it remembered, "<id>|<label>". After the engine's card was
// renamed ("Dummy, Dummy PCM" to "YSE, HDMI") the old string matched no
// device and Kodi fell back to "Default (AML-AUGESOUND Analog)"; build 10
// set the bare id instead, which Kodi does not map at run time either (the
// log: the setting set to "ALSA:hdmi:CARD=YSE,DEV=0", then "@" opened).
// The patch sets the device Kodi lists now with the remembered id: both
// restores go through _kodi_device, and _listed_device (run here with
// python3, as the add-on runs it, on the options Kodi listed on the box)
// returns the listed string.

#include <array>
#include <cstdio>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

namespace
{
std::string Patch()
{
  std::ifstream f(YSE_SETTINGS_PATCH);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

// the helper the patch adds, as Python source (its added lines, '+' dropped)
std::string Helper(const std::string& patch)
{
  std::stringstream in(patch), out;
  std::string line;
  bool on = false;
  while (std::getline(in, line))
  {
    if (line.rfind("+    @staticmethod", 0) == 0)
      on = true;
    if (on)
    {
      // the static method alone: up to the next method
      if (line.empty() || line[0] != '+' || line.rfind("+    def _kodi_device", 0) == 0)
        break;
      out << line.substr(1) << "\n";
    }
  }
  return out.str();
}

std::string RunPython(const std::string& py)
{
  char path[] = "/tmp/yse-restore-XXXXXX";
  int fd = mkstemp(path);
  if (fd < 0)
    return "mkstemp failed";
  FILE* w = fdopen(fd, "w");
  fputs(py.c_str(), w);
  fclose(w);
  std::string cmd = std::string("python3 ") + path + " 2>&1";
  std::array<char, 512> b{};
  std::string r;
  FILE* p = popen(cmd.c_str(), "r");
  if (!p)
    return "popen failed";
  while (fgets(b.data(), b.size(), p))
    r += b.data();
  pclose(p);
  unlink(path);
  return r;
}
} // namespace

TEST(RestoreById, BothRestoresSetTheDeviceKodiListsNow)
{
  const std::string p = Patch();
  ASSERT_FALSE(p.empty()) << YSE_SETTINGS_PATCH;
  std::regex look("\\+\\s*listed = self\\._kodi_device\\(saved_device\\)");
  EXPECT_EQ(std::distance(std::sregex_iterator(p.begin(), p.end(), look), std::sregex_iterator()), 2)
      << "the start-up restore and the Bluetooth-disconnect restore";
  std::regex set("\\+\\s*'value': listed,");
  EXPECT_EQ(std::distance(std::sregex_iterator(p.begin(), p.end(), set), std::sregex_iterator()), 2);
  std::regex old("\\n-\\s*'value': saved_device,");
  EXPECT_EQ(std::distance(std::sregex_iterator(p.begin(), p.end(), old), std::sregex_iterator()), 2);
}

TEST(RestoreById, TheRememberedIdFindsTheListedDevice)
{
  std::string h = Helper(Patch());
  ASSERT_FALSE(h.empty());
  // the options audiooutput.audiodevice listed on the box (build 10)
  std::string py = "class B:\n" + h +
                   "f = B._listed_device\n"
                   "opts = [\"ALSA:@|Default (AML-AUGESOUND Analog)\", \"ALSA:sysdefault:CARD=AMLAUGESOUND|AML-AUGESOUND\",\n"
                   "        \"ALSA:hdmi:CARD=AMLAUGESOUND,DEV=0|AML-AUGESOUND\", \"ALSA:hdmi:CARD=YSE,DEV=0|YSE, HDMI\\nHDMI Audio Output\",\n"
                   "        \"PULSE:Default|Bluetooth Audio (PULSEAUDIO)\"]\n"
                   "print(repr(f(\"ALSA:hdmi:CARD=YSE,DEV=0|Dummy, Dummy PCM\\nHDMI Audio Output\", opts)))\n"
                   "print(repr(f(\"ALSA:hdmi:CARD=YSE,DEV=0\", opts)))\n"
                   "print(repr(f(\"PULSE:Default|old\", opts)))\n"
                   "print(repr(f(\"ALSA:hdmi:CARD=GONE,DEV=0|x\", opts)))\n"
                   "print(repr(f(\"\", opts)))\n";
  EXPECT_EQ(RunPython(py), "'ALSA:hdmi:CARD=YSE,DEV=0|YSE, HDMI\\nHDMI Audio Output'\n"
                           "'ALSA:hdmi:CARD=YSE,DEV=0|YSE, HDMI\\nHDMI Audio Output'\n"
                           "'PULSE:Default|Bluetooth Audio (PULSEAUDIO)'\n"
                           "None\nNone\n");
}

// The options Kodi lists once the engine's device has its one-line hint and
// ALSA's default is the engine's (yse package config/50-yse.conf): the string
// remembered before ("YSE, HDMI" and "HDMI Audio Output" on two lines) and
// the bare id both find the one-line "YSE, HDMI", the engine's own entry the
// user chose, never the default; the analog id finds the AML card's analog
// entry; Kodi's old "ALSA:@" is no longer listed.
TEST(RestoreById, TheRememberedTwoLineNameFindsTheOneLineDevice)
{
  std::string h = Helper(Patch());
  ASSERT_FALSE(h.empty());
  std::string py = "class B:\n" + h +
                   "f = B._listed_device\n"
                   "opts = [\"ALSA:default|Default (YSE, HDMI)\", \"ALSA:sysdefault:CARD=AMLAUGESOUND|AML-AUGESOUND\",\n"
                   "        \"ALSA:surround71:CARD=AMLAUGESOUND,DEV=0|AML-AUGESOUND\", \"ALSA:iec958:CARD=AMLAUGESOUND,DEV=0|AML-AUGESOUND\",\n"
                   "        \"ALSA:hdmi:CARD=AMLAUGESOUND,DEV=0|AML-AUGESOUND\", \"ALSA:hdmi:CARD=YSE,DEV=0|YSE, HDMI\",\n"
                   "        \"PULSE:Default|Bluetooth Audio (PULSEAUDIO)\"]\n"
                   "print(repr(f(\"ALSA:hdmi:CARD=YSE,DEV=0|YSE, HDMI\\nHDMI Audio Output\", opts)))\n"
                   "print(repr(f(\"ALSA:hdmi:CARD=YSE,DEV=0\", opts)))\n"
                   "print(repr(f(\"ALSA:sysdefault:CARD=AMLAUGESOUND\", opts)))\n"
                   "print(repr(f(\"ALSA:@|Default (AML-AUGESOUND Analog)\", opts)))\n";
  EXPECT_EQ(RunPython(py), "'ALSA:hdmi:CARD=YSE,DEV=0|YSE, HDMI'\n"
                           "'ALSA:hdmi:CARD=YSE,DEV=0|YSE, HDMI'\n"
                           "'ALSA:sysdefault:CARD=AMLAUGESOUND|AML-AUGESOUND'\n"
                           "None\n");
}

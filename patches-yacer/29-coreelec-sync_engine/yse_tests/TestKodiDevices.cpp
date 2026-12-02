// yse-kodi-devices, the step that moves Kodi's audio devices to the sync
// engine's once, before Kodi starts. On the box it left Kodi's main device on
// "ALSA:@|Default (AML-AUGESOUND Analog)" (ALSA's default device, the AML
// card). The CoreELEC settings add-on sets Kodi's device at every Kodi start
// to the one it remembers, from its own option when chosen: those move too,
// as the engine's id alone (a stored name for it can go stale, and then Kodi
// falls back to its default device).

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#include <gtest/gtest.h>
#include <unistd.h>

namespace
{
const std::string YSE = "ALSA:hdmi:CARD=YSE,DEV=0";

std::string Read(const std::string& path)
{
  std::ifstream f(path);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

void Write(const std::string& path, const std::string& text)
{
  std::ofstream(path) << text;
}

class KodiDevices : public ::testing::Test
{
protected:
  void SetUp() override
  {
    char tmpl[] = "/tmp/yse-kodi-devices-XXXXXX";
    ASSERT_NE(mkdtemp(tmpl), nullptr);
    m_dir = tmpl;
    ASSERT_EQ(std::system(("mkdir -p " + m_dir + "/addon_data/service.coreelec.settings").c_str()), 0);
  }
  void TearDown() override { EXPECT_EQ(std::system(("rm -rf " + m_dir).c_str()), 0); }

  std::string Gui() const { return m_dir + "/guisettings.xml"; }
  std::string Ce() const { return m_dir + "/addon_data/service.coreelec.settings/oe_settings.xml"; }

  void Guisettings(const std::string& audio, const std::string& passthrough)
  {
    Write(Gui(), "<settings version=\"2\">\n"
                 "    <setting id=\"audiooutput.audiodevice\">" + audio + "</setting>\n"
                 "    <setting id=\"audiooutput.passthroughdevice\">" + passthrough + "</setting>\n"
                 "    <setting id=\"audiooutput.channels\">10</setting>\n"
                 "</settings>\n");
  }
  void Remembered(const std::string& device, const std::string& chosen = "")
  {
    Write(Ce(), "<coreelec>\n  <settings>\n    <bluetooth>\n      <default_audio_device>" + device +
                    "</default_audio_device>\n      <restore_audio_device>" + chosen +
                    "</restore_audio_device>\n    </bluetooth>\n  </settings>\n</coreelec>\n");
  }

  void Run(const std::string& step = "")
  {
    const std::string cmd = "YSE_USERDATA=" + m_dir + " YSE_TRIM=" + Trim() + " sh " YSE_KODI_DEVICES " " +
                            step + " > /dev/null";
    ASSERT_EQ(std::system(cmd.c_str()), 0);
  }
  std::string Trim() const { return m_dir + "/config/yse-trim"; }

  bool Device(const std::string& id, const std::string& value) const
  {
    return Read(Gui()).find("<setting id=\"" + id + "\">" + value + "</setting>") != std::string::npos;
  }
  std::string Element(const std::string& tag) const
  {
    const std::string s = Read(Ce());
    const auto a = s.find("<" + tag + ">") + tag.size() + 2;
    return s.substr(a, s.find("</" + tag + ">") - a);
  }
  std::string RememberedNow() const { return Element("default_audio_device"); }
  std::string ChosenNow() const { return Element("restore_audio_device"); }

  std::string m_dir;
};
} // namespace

// the box's case: the main device on ALSA's default (the AML card), the
// remembered one too; the loopback gone with aloop
TEST_F(KodiDevices, ALSAsDefaultDeviceIsTheAMLCardAndMoves)
{
  Guisettings("ALSA:@|Default (AML-AUGESOUND Analog)", "ALSA:iec958:CARD=AMLAUGESOUND,DEV=0|AML-AUGESOUND");
  Remembered("ALSA:@|Default (AML-AUGESOUND Analog)");
  Run();
  EXPECT_TRUE(Device("audiooutput.audiodevice", YSE)) << Read(Gui());
  EXPECT_TRUE(Device("audiooutput.passthroughdevice", YSE)) << Read(Gui());
  EXPECT_EQ(RememberedNow(), YSE) << "CoreELEC would put the old device back at Kodi's start";
  EXPECT_NE(Read(Gui()).find("audiooutput.channels\">10<"), std::string::npos) << "nothing else touched";
}

TEST_F(KodiDevices, TheLoopbackMoves)
{
  Guisettings("ALSA:surround71:CARD=Loopback,DEV=0|Virtual Sound", "ALSA:surround71:CARD=Loopback,DEV=0|Virtual Sound");
  Remembered("ALSA:surround71:CARD=Loopback,DEV=0|Virtual Sound");
  Run();
  EXPECT_TRUE(Device("audiooutput.audiodevice", YSE));
  EXPECT_TRUE(Device("audiooutput.passthroughdevice", YSE));
  EXPECT_EQ(RememberedNow(), YSE);
}

// a device the user chose (another card) stays, in Kodi and remembered
TEST_F(KodiDevices, ADeviceOfAnotherCardStays)
{
  const std::string usb = "ALSA:hw:CARD=DAC,DEV=0|USB DAC";
  Guisettings(usb, usb);
  Remembered(usb);
  Run();
  EXPECT_TRUE(Device("audiooutput.audiodevice", usb));
  EXPECT_TRUE(Device("audiooutput.passthroughdevice", usb));
  EXPECT_EQ(RememberedNow(), usb);
}

// once: after the step, a device chosen again is never moved
TEST_F(KodiDevices, OnceOnly)
{
  Guisettings("ALSA:@|Default (AML-AUGESOUND Analog)", "ALSA:@|Default (AML-AUGESOUND Analog)");
  Run();
  Guisettings("ALSA:@|Default (AML-AUGESOUND Analog)", "ALSA:@|Default (AML-AUGESOUND Analog)");
  Run();
  EXPECT_TRUE(Device("audiooutput.audiodevice", "ALSA:@|Default (AML-AUGESOUND Analog)"));
}

// no CoreELEC settings file: nothing written there
TEST_F(KodiDevices, NoCoreELECFileIsLeftAbsent)
{
  Guisettings("ALSA:@|Default (AML-AUGESOUND Analog)", "ALSA:@|Default (AML-AUGESOUND Analog)");
  Run();
  EXPECT_TRUE(Device("audiooutput.audiodevice", YSE));
  EXPECT_FALSE(std::ifstream(Ce()).good());
}

// the user chose the AML card's device in CoreELEC's own option: that one is
// what it restores from at every start, so it moves too, as the bare id
TEST_F(KodiDevices, CoreELECsChosenAMLDeviceMovesAsTheBareId)
{
  Guisettings("ALSA:hdmi:CARD=AMLAUGESOUND,DEV=0|AML-AUGESOUND", "ALSA:hdmi:CARD=AMLAUGESOUND,DEV=0|AML-AUGESOUND");
  Remembered("ALSA:hdmi:CARD=AMLAUGESOUND,DEV=0|AML-AUGESOUND", "ALSA:hdmi:CARD=AMLAUGESOUND,DEV=0|AML-AUGESOUND");
  Run();
  EXPECT_EQ(ChosenNow(), YSE);
  EXPECT_EQ(RememberedNow(), YSE);
}

// "Auto-detect" (empty) stays empty: the remembered device is what counts
TEST_F(KodiDevices, CoreELECsAutoDetectStaysEmpty)
{
  Guisettings("ALSA:@|Default (AML-AUGESOUND Analog)", "ALSA:@|Default (AML-AUGESOUND Analog)");
  Remembered("ALSA:@|Default (AML-AUGESOUND Analog)", "");
  Run();
  EXPECT_EQ(ChosenNow(), "");
  EXPECT_EQ(RememberedNow(), YSE);
}

// a card the user chose in CoreELEC's option stays
TEST_F(KodiDevices, CoreELECsChosenOtherCardStays)
{
  const std::string usb = "ALSA:hw:CARD=DAC,DEV=0|USB DAC";
  Guisettings(usb, usb);
  Remembered(usb, usb);
  Run();
  EXPECT_EQ(ChosenNow(), usb);
}

// "Audio PLL trimming" (coreelec.amlogic.audiopll), back in Kodi as the
// engine's trim switch. An image without it had Kodi drop it at its first
// save; the device step's copy (guisettings.xml.yse-bak) still has it.
namespace
{
const std::string PLL_OFF = "    <setting id=\"coreelec.amlogic.audiopll\">false</setting>\n";
const std::string PLL_ON = "    <setting id=\"coreelec.amlogic.audiopll\" default=\"true\">true</setting>\n";

std::string Settings(const std::string& extra)
{
  return "<settings version=\"2\">\n"
         "    <setting id=\"audiooutput.audiodevice\">ALSA:hdmi:CARD=YSE,DEV=0</setting>\n" +
         extra + "    <setting id=\"audiooutput.channels\">10</setting>\n</settings>\n";
}
} // namespace

// the update's case: Kodi dropped it, the copy from before says off
TEST_F(KodiDevices, TrimOffBeforeTheUpdateStaysOff)
{
  Write(Gui(), Settings(""));
  Write(Gui() + ".yse-bak", Settings(PLL_OFF));
  Run("trim");
  EXPECT_EQ(Read(Trim()), "off\n") << "the core starts with --no-trim";
  const std::string gui = Read(Gui());
  EXPECT_NE(gui.find(PLL_OFF), std::string::npos) << gui;
  EXPECT_EQ(gui.find("coreelec.amlogic.audiopll"), gui.rfind("coreelec.amlogic.audiopll")) << "once";
  EXPECT_NE(gui.find("audiooutput.channels\">10<"), std::string::npos) << "nothing else touched";
  EXPECT_EQ(Read(Gui() + ".yse-bak"), Settings(PLL_OFF)) << "the copy is left as it is";
}

// still in Kodi's file (an image that had it): that value counts, kept as it is
TEST_F(KodiDevices, TrimOffInKodisFileIsTheFlag)
{
  Write(Gui(), Settings(PLL_OFF));
  Run("trim");
  EXPECT_EQ(Read(Trim()), "off\n");
  EXPECT_EQ(Read(Gui()), Settings(PLL_OFF));
}

// Kodi's file wins over the copy: the user turned it on again since
TEST_F(KodiDevices, TrimInKodisFileWinsOverTheCopy)
{
  Write(Gui(), Settings(PLL_ON));
  Write(Gui() + ".yse-bak", Settings(PLL_OFF));
  Run("trim");
  EXPECT_FALSE(std::ifstream(Trim()).good()) << "no flag: the core trims";
  EXPECT_EQ(Read(Gui()), Settings(PLL_ON));
}

// on (the default) or never set: nothing written anywhere
TEST_F(KodiDevices, TrimOnOrUnsetWritesNothing)
{
  Write(Gui(), Settings(""));
  Write(Gui() + ".yse-bak", Settings(PLL_ON));
  Run("trim");
  EXPECT_FALSE(std::ifstream(Trim()).good());
  EXPECT_EQ(Read(Gui()), Settings(""));

  // a profile older than the setting, without a copy either
  EXPECT_EQ(std::system(("rm -f " + m_dir + "/.yse-trim-setting " + Gui() + ".yse-bak").c_str()), 0);
  Run("trim");
  EXPECT_FALSE(std::ifstream(Trim()).good());
  EXPECT_EQ(Read(Gui()), Settings(""));
}

// once: turned off and back on in Kodi since, the old copy never wins again
TEST_F(KodiDevices, TrimCarriedOverOnceOnly)
{
  Write(Gui(), Settings(""));
  Write(Gui() + ".yse-bak", Settings(PLL_OFF));
  Run("trim");
  ASSERT_EQ(Read(Trim()), "off\n");
  Write(Gui(), Settings("")); // Kodi saved it at its default
  Write(Trim(), "on\n");      // Kodi wrote the flag
  Run("trim");
  EXPECT_EQ(Read(Trim()), "on\n");
  EXPECT_EQ(Read(Gui()), Settings(""));
}

// a fresh profile: nothing to carry over, nothing written
TEST_F(KodiDevices, TrimOnAFreshProfileWritesNothing)
{
  Run("trim");
  EXPECT_FALSE(std::ifstream(Trim()).good());
  EXPECT_FALSE(std::ifstream(Gui()).good());
}

// the two steps are apart: the trim step moves no device, the device step
// touches no trim setting
TEST_F(KodiDevices, TheStepsAreApart)
{
  Guisettings("ALSA:@|Default (AML-AUGESOUND Analog)", "ALSA:@|Default (AML-AUGESOUND Analog)");
  Write(Gui() + ".yse-bak", Settings(PLL_OFF));
  Run("trim");
  EXPECT_TRUE(Device("audiooutput.audiodevice", "ALSA:@|Default (AML-AUGESOUND Analog)"));
  EXPECT_FALSE(std::ifstream(m_dir + "/.yse-devices").good());
  EXPECT_EQ(std::system(("rm -f " + Trim() + " " + m_dir + "/.yse-trim-setting").c_str()), 0);
  Guisettings("ALSA:@|Default (AML-AUGESOUND Analog)", "ALSA:@|Default (AML-AUGESOUND Analog)");
  Run();
  EXPECT_TRUE(Device("audiooutput.audiodevice", YSE));
  EXPECT_FALSE(std::ifstream(Trim()).good());
  EXPECT_EQ(Read(Gui()).find("coreelec.amlogic.audiopll"), std::string::npos);
  EXPECT_FALSE(std::ifstream(m_dir + "/.yse-trim-setting").good());
}

// the unit: before the core (it reads the flag at its start), Kodi and the
// device step (both write guisettings.xml), once
TEST(TrimSettingUnit, RunsBeforeTheCoreKodiAndTheDeviceStep)
{
  const std::string dir = std::string(YSE_KODI_DEVICES).substr(0, std::string(YSE_KODI_DEVICES).rfind("/scripts/"));
  const std::string unit = Read(dir + "/system.d/yse-trim-setting.service");
  ASSERT_FALSE(unit.empty());
  EXPECT_NE(unit.find("\nBefore=yse-core.service kodi.service yse-kodi-devices.service\n"), std::string::npos) << unit;
  EXPECT_NE(unit.find("\nConditionPathExists=!/storage/.kodi/userdata/.yse-trim-setting\n"), std::string::npos);
  EXPECT_NE(unit.find("\nExecStart=/usr/lib/yse/yse-kodi-devices trim\n"), std::string::npos);
  EXPECT_NE(unit.find("\nWantedBy=kodi.service\n"), std::string::npos);
  EXPECT_EQ(unit.find("After="), std::string::npos) << "the core never waits on another unit through it";
  EXPECT_NE(Read(dir + "/package.mk").find("enable_service yse-trim-setting.service"), std::string::npos);
  // the step's marker and the unit's condition are the same file
  EXPECT_NE(Read(YSE_KODI_DEVICES).find("TRIMDONE=$U/.yse-trim-setting"), std::string::npos);
}

// "name": ALSA's default is the engine's now and Kodi no longer lists
// "ALSA:@" ("Default (AML-AUGESOUND Analog)"); a main device still on it,
// chosen after the device step, stays on that output, the AML card's analog,
// by its own id (Kodi lists it as "AML-AUGESOUND, PCM")
namespace
{
const std::string ANALOG = "ALSA:sysdefault:CARD=AMLAUGESOUND";
const std::string OLD_DEFAULT = "ALSA:@|Default (AML-AUGESOUND Analog)";
const std::string YSE_TWO_LINES = "ALSA:hdmi:CARD=YSE,DEV=0|YSE, HDMI\nHDMI Audio Output";
} // namespace

TEST_F(KodiDevices, NameTheOldDefaultStaysOnTheAnalogOutput)
{
  Guisettings(OLD_DEFAULT, "ALSA:hdmi:CARD=YSE,DEV=0|YSE, HDMI");
  Remembered(OLD_DEFAULT, "ALSA:@");
  Run("name");
  EXPECT_TRUE(Device("audiooutput.audiodevice", ANALOG)) << Read(Gui());
  EXPECT_TRUE(Device("audiooutput.passthroughdevice", "ALSA:hdmi:CARD=YSE,DEV=0|YSE, HDMI")) << Read(Gui());
  EXPECT_EQ(RememberedNow(), ANALOG);
  EXPECT_EQ(ChosenNow(), ANALOG);
  EXPECT_NE(Read(Gui()).find("audiooutput.channels\">10<"), std::string::npos) << "nothing else touched";
}

// the engine's device, under the two-line name Kodi stored before: left to
// Kodi, which finds it by its id at its start and stores the new name itself
// (the add-on's restore finds it by its id too: RestoreById)
TEST_F(KodiDevices, NameTheEnginesDeviceIsLeftToKodi)
{
  Guisettings(YSE_TWO_LINES, YSE_TWO_LINES);
  Remembered(YSE_TWO_LINES, "");
  const std::string gui = Read(Gui()), ce = Read(Ce());
  Run("name");
  EXPECT_EQ(Read(Gui()), gui);
  EXPECT_EQ(Read(Ce()), ce);
}

// Kodi's default (default="true"), another card, the analog by its own name:
// all stay
TEST_F(KodiDevices, NameOnlyTheOldDefaultChosenMoves)
{
  Write(Gui(), "<settings version=\"2\">\n"
               "    <setting id=\"audiooutput.audiodevice\" default=\"true\">" + OLD_DEFAULT + "</setting>\n"
               "</settings>\n");
  const std::string kodis = Read(Gui());
  Run("name");
  EXPECT_EQ(Read(Gui()), kodis) << "Kodi's own default follows ALSA's default";
  for (const std::string& d : {std::string("ALSA:hw:CARD=DAC,DEV=0|USB DAC"), ANALOG + "|AML-AUGESOUND",
                               std::string("ALSA:@x|y")})
  {
    EXPECT_EQ(std::system(("rm -f " + m_dir + "/.yse-device-name").c_str()), 0);
    Guisettings(d, d);
    Remembered(d, d);
    Run("name");
    EXPECT_TRUE(Device("audiooutput.audiodevice", d)) << d;
    EXPECT_EQ(RememberedNow(), d);
    EXPECT_EQ(ChosenNow(), d);
  }
}

// once, and apart from the device step: chosen again afterwards, it stays;
// the device step alone never runs it, nor it the device step
TEST_F(KodiDevices, NameOnceOnlyAndApart)
{
  Guisettings(OLD_DEFAULT, OLD_DEFAULT);
  Run("name");
  ASSERT_TRUE(Device("audiooutput.audiodevice", ANALOG));
  EXPECT_FALSE(std::ifstream(m_dir + "/.yse-devices").good());
  Guisettings(OLD_DEFAULT, OLD_DEFAULT);
  Run("name");
  EXPECT_TRUE(Device("audiooutput.audiodevice", OLD_DEFAULT));
  EXPECT_EQ(std::system(("rm -f " + m_dir + "/.yse-device-name").c_str()), 0);
  Run();
  EXPECT_TRUE(Device("audiooutput.audiodevice", YSE)) << "the device step moves it to the engine";
  EXPECT_FALSE(std::ifstream(m_dir + "/.yse-device-name").good());
}

// a profile without guisettings.xml or the add-on's file: nothing written
TEST_F(KodiDevices, NameOnAFreshProfileWritesNothing)
{
  Run("name");
  EXPECT_FALSE(std::ifstream(Gui()).good());
  EXPECT_FALSE(std::ifstream(Ce()).good());
}

// the unit: the device step, then the name step, each on its own marker (no
// unit condition on the device step's: the name step runs on profiles the
// device step has done)
TEST(KodiDevicesUnit, RunsTheDeviceStepThenTheNameStep)
{
  const std::string dir = std::string(YSE_KODI_DEVICES).substr(0, std::string(YSE_KODI_DEVICES).rfind("/scripts/"));
  const std::string unit = Read(dir + "/system.d/yse-kodi-devices.service");
  ASSERT_FALSE(unit.empty());
  const auto a = unit.find("\nExecStart=/usr/lib/yse/yse-kodi-devices\n");
  const auto b = unit.find("\nExecStart=/usr/lib/yse/yse-kodi-devices name\n");
  ASSERT_NE(a, std::string::npos) << unit;
  ASSERT_NE(b, std::string::npos) << unit;
  EXPECT_LT(a, b);
  EXPECT_NE(unit.find("\nType=oneshot\n"), std::string::npos);
  EXPECT_NE(unit.find("\nBefore=kodi.service\n"), std::string::npos);
  EXPECT_EQ(unit.find("ConditionPathExists"), std::string::npos) << unit;
  const std::string script = Read(YSE_KODI_DEVICES);
  EXPECT_NE(script.find("DONE=$U/.yse-devices"), std::string::npos);
  EXPECT_NE(script.find("NAMEDONE=$U/.yse-device-name"), std::string::npos);
}

/*
 *  Copyright (C) 2026 Team CoreELEC
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// The control's gate and the migration of a persisted Active 3D
// (windowing/amlogic/AMLFs3d.h).

#include "windowing/amlogic/AMLFs3d.h"

#include <string>

#include <gtest/gtest.h>

namespace
{

std::string GuiSettings(const std::string& preferred, const std::string& current)
{
  return "<settings version=\"2\">\n"
         "    <setting id=\"videoscreen.monitor\">Default</setting>\n"
         "    <setting id=\"videoscreen.preferedstereoscopicmode\"" +
         preferred + "\n    <setting id=\"videoscreen.stereoscopicmode\"" + current +
         "\n    <setting id=\"videoscreen.whitelist\" default=\"true\"></setting>\n"
         "</settings>\n";
}

} // namespace

TEST(AMLFs3dGate, ASinkWithItsOwn3DIsA3DSinkWhateverTheControl)
{
  EXPECT_TRUE(AMLFs3d::Support3D(true, false, false));
  EXPECT_TRUE(AMLFs3d::Support3D(true, true, false));
  EXPECT_TRUE(AMLFs3d::Support3D(true, false, true));
}

TEST(AMLFs3dGate, AnEmulableSinkIs3DOnlyWithTheControlOn)
{
  EXPECT_TRUE(AMLFs3d::Support3D(false, true, true));
  EXPECT_FALSE(AMLFs3d::Support3D(false, true, false));
}

TEST(AMLFs3dGate, ASinkTheDriversCannotEmulateStays2D)
{
  EXPECT_FALSE(AMLFs3d::Support3D(false, false, true));
  EXPECT_FALSE(AMLFs3d::Support3D(false, false, false));
}

TEST(AMLFs3dGate, TheDriversEmulateOnlyWithTheControlOn)
{
  EXPECT_STREQ(AMLFs3d::SwitchValue(true), "auto");
  EXPECT_STREQ(AMLFs3d::SwitchValue(false), "off");
}

TEST(AMLFs3dGate, EmulableIsAnyModeInFs3dCap)
{
  EXPECT_TRUE(AMLFs3d::Emulable("1080p24hz 4 1920x1080p165hzV 165\n"));
  EXPECT_FALSE(AMLFs3d::Emulable(""));
  EXPECT_FALSE(AMLFs3d::Emulable("\n"));
}

TEST(AMLFs3dMigration, ActiveAs3DPreferredTurnsTheControlOn)
{
  const auto m = AMLFs3d::ReadStereoMigration(GuiSettings(">10</setting>", ">0</setting>"));
  EXPECT_TRUE(m.preferred);
  EXPECT_FALSE(m.current);
  EXPECT_TRUE(m.TurnsControlOn());
}

TEST(AMLFs3dMigration, ActiveAs3DCurrentTurnsTheControlOn)
{
  const auto m = AMLFs3d::ReadStereoMigration(
      GuiSettings(" default=\"true\">100</setting>", ">10</setting>"));
  EXPECT_FALSE(m.preferred);
  EXPECT_TRUE(m.current);
  EXPECT_TRUE(m.TurnsControlOn());
}

TEST(AMLFs3dMigration, BothAreMigrated)
{
  const auto m = AMLFs3d::ReadStereoMigration(GuiSettings(">10</setting>", "> 10 </setting>"));
  EXPECT_TRUE(m.preferred);
  EXPECT_TRUE(m.current);
}

TEST(AMLFs3dMigration, NeitherLeavesTheControlOff)
{
  for (const char* value : {">8</setting>", ">100</setting>", " default=\"true\">0</setting>",
                            " />", ">1</setting>", ">101</setting>"})
  {
    const auto m = AMLFs3d::ReadStereoMigration(GuiSettings(value, value));
    EXPECT_FALSE(m.TurnsControlOn()) << value;
  }
}

TEST(AMLFs3dMigration, AFileWithoutTheSettingsMigratesNothing)
{
  EXPECT_FALSE(AMLFs3d::ReadStereoMigration("").TurnsControlOn());
  EXPECT_FALSE(AMLFs3d::ReadStereoMigration("<settings version=\"2\"></settings>").TurnsControlOn());
  // a truncated file
  EXPECT_FALSE(AMLFs3d::ReadStereoMigration(
                   "<settings><setting id=\"videoscreen.stereoscopicmode\">10")
                   .TurnsControlOn());
}

TEST(AMLFs3dMigration, OnlyTheExactIdsCount)
{
  const std::string xml = "<settings>\n"
                          "<setting id=\"videoscreen.stereoscopicmode.old\">10</setting>\n"
                          "<setting id=\"xvideoscreen.preferedstereoscopicmode\">10</setting>\n"
                          "</settings>\n";
  EXPECT_FALSE(AMLFs3d::ReadStereoMigration(xml).TurnsControlOn());
}

TEST(AMLFs3dHold, HeldWhileTheNextFilmOpens)
{
  using namespace std::chrono_literals;
  // the next decoder not open yet, or open on a stereo layout
  EXPECT_TRUE(AMLFs3d::KeepHold(true, 0s, std::nullopt));
  EXPECT_TRUE(AMLFs3d::KeepHold(true, 4999ms, std::nullopt));
  // the 5 s bound, from the decoder closing or the next one made
  EXPECT_FALSE(AMLFs3d::KeepHold(true, 5s, std::nullopt));
  EXPECT_FALSE(AMLFs3d::KeepHold(true, 6s, std::nullopt));
}

TEST(AMLFs3dHold, AMonoFilmLeavesWithin1500ms)
{
  using namespace std::chrono_literals;
  EXPECT_TRUE(AMLFs3d::KeepHold(true, 1s, 0ms));
  EXPECT_TRUE(AMLFs3d::KeepHold(true, 1s, 1499ms));
  EXPECT_FALSE(AMLFs3d::KeepHold(true, 1s, 1500ms));
  // and at the 5 s bound whatever the mono wait
  EXPECT_FALSE(AMLFs3d::KeepHold(true, 5s, 100ms));
}

TEST(AMLFs3dHold, AStopLeavesAtOnce)
{
  using namespace std::chrono_literals;
  EXPECT_FALSE(AMLFs3d::KeepHold(false, 0s, std::nullopt));
  EXPECT_FALSE(AMLFs3d::KeepHold(false, 1s, 0ms));
}

TEST(AMLFs3dStop, TheDesktopAtAStopIsNotAStackedSurface)
{
  // Kodi's stop: the desktop 1080p60 asked for while still hardware based, sized
  // 1080 * 2 + 0 by GraphicContext; it is drawn at its own 1080
  EXPECT_TRUE(AMLFs3d::StereoDoubledOn2D(true, false, 2160, 1080, 0));
  // the frame-packed mode itself is stacked on purpose
  EXPECT_FALSE(AMLFs3d::StereoDoubledOn2D(true, true, 2205, 1080, 45));
  // stereo mode off, or a 2D resolution at its own height
  EXPECT_FALSE(AMLFs3d::StereoDoubledOn2D(false, false, 2160, 1080, 0));
  EXPECT_FALSE(AMLFs3d::StereoDoubledOn2D(true, false, 1080, 1080, 0));
  // a 4K desktop
  EXPECT_TRUE(AMLFs3d::StereoDoubledOn2D(true, false, 4320, 2160, 0));
}

TEST(AMLFs3dStop, AWindowIsKeptOnlyAtItsSurfacesSize)
{
  // the GUI surface made at 2160 for the stop's stacked desktop, then the stereo
  // mode off asks for 1080 on the same mode: made again, not kept
  EXPECT_FALSE(AMLFs3d::SurfaceFits(1920, 2160, 1920, 1080));
  EXPECT_TRUE(AMLFs3d::SurfaceFits(1920, 1080, 1920, 1080));
  EXPECT_TRUE(AMLFs3d::SurfaceFits(1920, 2205, 1920, 2205));
}

TEST(AMLFs3dStop, ThePlaneNeverReachesPastA2DMode)
{
  // with the drivers' emulation
  // frame packed: the plane covers the stacked frame
  EXPECT_EQ(AMLFs3d::PlaneHeight(true, true, true, 2205, 1080), 2205);
  // hardware based on the stop's 2D desktop: the screen's height, not 2160
  EXPECT_EQ(AMLFs3d::PlaneHeight(true, true, false, 2160, 1080), 1080);
  EXPECT_EQ(AMLFs3d::PlaneHeight(true, false, false, 1080, 1080), 1080);
}

TEST(AMLFs3dStop, ARealThreeDTvKeepsKodisPlane)
{
  // no emulation: hardware based covers the stacked frame whatever the mode,
  // as stock Kodi does, so a real 3D TV gets both eyes' GUI
  EXPECT_EQ(AMLFs3d::PlaneHeight(false, true, false, 2160, 1080), 2160);
  EXPECT_EQ(AMLFs3d::PlaneHeight(false, true, true, 2205, 1080), 2205);
  EXPECT_EQ(AMLFs3d::PlaneHeight(false, false, false, 1080, 1080), 1080);
}

namespace
{
//! What CreateNewWindow and the mode set make of a resolution, through the
//! functions they call (18_61): the surface's size and the plane's height.
struct Window
{
  int width;
  int height;
  int planeHeight;
};

//! plainHeight: the listed 2D mode's GUI height (PlainSize in CreateNewWindow)
Window Made(bool emulated, bool hardwareBased, bool framePacked, int width, int height,
            int screenHeight, int blanking, int plainHeight)
{
  const AMLFs3d::Size surface = AMLFs3d::SurfaceSize(emulated, hardwareBased, framePacked,
                                                     {width, height}, screenHeight, blanking,
                                                     {width, plainHeight});
  return {surface.width, surface.height,
          AMLFs3d::PlaneHeight(emulated, hardwareBased, framePacked, surface.height,
                               screenHeight)};
}
} // unnamed namespace

TEST(AMLFs3dStop, StopThenAnInputAwayAndBack)
{
  // the 3D film: frame-packed 1080p23.976, surface and plane at the stacked 2205
  const Window film = Made(true, true, true, 1920, 2205, 1080, 45, 1080);
  EXPECT_EQ(film.height, 2205);
  EXPECT_EQ(film.planeHeight, 2205);
  // the stop: the desktop 1080p60 while still hardware based (sized 2160 by Kodi)
  const Window stop = Made(true, true, false, 1920, 2160, 1080, 0, 1080);
  EXPECT_EQ(stop.height, 1080);
  EXPECT_EQ(stop.planeHeight, 1080);
  // the stereo mode off: the same mode at 1080, the window kept
  const Window off = Made(true, false, false, 1920, 1080, 1080, 0, 1080);
  EXPECT_TRUE(AMLFs3d::SurfaceFits(stop.width, stop.height, off.width, off.height));
  // the TV to another input and back: the hotplug sets the GUI's mode again,
  // stereo off, and finds a 1080 surface and a 1080 plane
  const Window back = Made(true, false, false, 1920, 1080, 1080, 0, 1080);
  EXPECT_EQ(back.height, 1080);
  EXPECT_EQ(back.planeHeight, 1080);
  EXPECT_TRUE(AMLFs3d::SurfaceFits(off.width, off.height, back.width, back.height));
}

TEST(AMLFs3dStop, A4KDesktopWithGuiScalingStopsAtTheListedSize)
{
  // a 2160p desktop with the GUI at 1080: Kodi asks 1920x4320 while still
  // hardware based; the surface is the listed mode's 1920x1080, not 2160
  const Window stop = Made(true, true, false, 1920, 4320, 2160, 0, 1080);
  EXPECT_EQ(stop.height, 1080);
  EXPECT_EQ(stop.planeHeight, 2160);
}

TEST(AMLFs3dStop, ARealThreeDTvIsSizedAsKodiAsks)
{
  // no emulation: hardware based on a 2D mode stays Kodi's stacked surface
  const Window stop = Made(false, true, false, 1920, 2160, 1080, 0, 1080);
  EXPECT_EQ(stop.height, 2160);
  EXPECT_EQ(stop.planeHeight, 2160);
}

TEST(AMLFs3dStop, AHotplugDuringThe3DFilmAndAfterA2DFilm)
{
  // during the 3D film the hotplug keeps the film's frame-packed mode
  const Window during = Made(true, true, true, 1920, 2205, 1080, 45, 1080);
  EXPECT_EQ(during.height, 2205);
  EXPECT_EQ(during.planeHeight, 2205);
  // after a 2D film (stereo off throughout) nothing is ever stacked
  const Window after2D = Made(true, false, false, 1920, 1080, 1080, 0, 1080);
  EXPECT_EQ(after2D.height, 1080);
  EXPECT_EQ(after2D.planeHeight, 1080);
  // a window made for the 3D film is never kept for a 2D mode
  EXPECT_FALSE(AMLFs3d::SurfaceFits(during.width, during.height, after2D.width, after2D.height));
}

TEST(AMLFs3dStereoChange, OnlyEnteringOrLeavingTheEmulationForcesASwitch)
{
  using M = RenderStereoMode;
  // entry: off to hardware based, not emulating yet
  EXPECT_EQ(AMLFs3d::EmulatedStereoChangeForces(true, M::OFF, M::HARDWAREBASED, false),
            std::optional<bool>(true));
  // the stop: hardware based to off once the desktop's mode set has left
  EXPECT_EQ(AMLFs3d::EmulatedStereoChangeForces(true, M::HARDWAREBASED, M::OFF, false),
            std::optional<bool>(false));
  // hardware based to off while still emulating: it leaves
  EXPECT_EQ(AMLFs3d::EmulatedStereoChangeForces(true, M::HARDWAREBASED, M::OFF, true),
            std::optional<bool>(true));
}

TEST(AMLFs3dStereoChange, NoChangeForcesNothing)
{
  using M = RenderStereoMode;
  // a refused film (hardware based, not emulating): the renderer's request
  // for the same resolution later is no change, so no second mode set
  EXPECT_EQ(AMLFs3d::EmulatedStereoChangeForces(true, M::HARDWAREBASED, M::HARDWAREBASED, false),
            std::optional<bool>(false));
  // quit stereo mode on stop off: hardware based kept on the 2D desktop
  EXPECT_EQ(AMLFs3d::EmulatedStereoChangeForces(true, M::HARDWAREBASED, M::HARDWAREBASED, true),
            std::optional<bool>(false));
}

TEST(AMLFs3dStereoChange, SideBySideAndTopBottomKeepKodisRule)
{
  using M = RenderStereoMode;
  EXPECT_EQ(AMLFs3d::EmulatedStereoChangeForces(true, M::OFF, M::SPLIT_HORIZONTAL, false),
            std::nullopt);
  EXPECT_EQ(AMLFs3d::EmulatedStereoChangeForces(true, M::SPLIT_VERTICAL, M::OFF, false),
            std::nullopt);
  // no emulation: never this rule
  EXPECT_EQ(AMLFs3d::EmulatedStereoChangeForces(false, M::OFF, M::HARDWAREBASED, false),
            std::nullopt);
}

TEST(AMLFs3dRepick, TheFramePackedModeAtTheFilmsRate)
{
  const std::vector<AMLFs3d::ListedMode> modes{
      {3840, 2160, 60.0f, false, false},  {3840, 2160, 23.976f, false, false},
      {1920, 1080, 23.976f, false, false}, {1920, 1080, 23.976f, true, false},
      {1920, 1080, 24.0f, true, false},   {1920, 1080, 60.0f, true, false}};
  // a 4K desktop with no whitelist: the 1080p frame-packed mode at 23.976
  EXPECT_EQ(AMLFs3d::PickFramePacked(modes, 23.976f, 1920, 1080), 3);
  EXPECT_EQ(AMLFs3d::PickFramePacked(modes, 24.0f, 1920, 1080), 4);
  // nothing frame packed at the rate: none (the film plays in 2D)
  EXPECT_EQ(AMLFs3d::PickFramePacked(modes, 25.0f, 1920, 1080), -1);
}

TEST(AMLFs3dRepick, TheNearestSizeAndNeverInterlaced)
{
  const std::vector<AMLFs3d::ListedMode> modes{{1920, 1080, 50.0f, true, true},
                                               {1280, 720, 50.0f, true, false},
                                               {1920, 1080, 50.0f, true, false}};
  EXPECT_EQ(AMLFs3d::PickFramePacked(modes, 50.0f, 1920, 1080), 2);
  EXPECT_EQ(AMLFs3d::PickFramePacked(modes, 50.0f, 1280, 720), 1);
}

TEST(AMLFs3dModeSet, AForcedSwitchToAnotherModeSetsItOnce)
{
  // a 3D film's exit to a 2D film's 2160p24: forced, and another mode than the
  // 1080p24 in use: the commit sets it, no UPDATE after it
  EXPECT_FALSE(AMLFs3d::UpdateAfterModeSet(true, false, true, false));
  EXPECT_FALSE(AMLFs3d::UpdateAfterModeSet(true, false, true, true));
  // not forced: never
  EXPECT_FALSE(AMLFs3d::UpdateAfterModeSet(false, false, true, false));
  EXPECT_FALSE(AMLFs3d::UpdateAfterModeSet(false, false, false, false));
  EXPECT_FALSE(AMLFs3d::UpdateAfterModeSet(false, false, false, true));
}

TEST(AMLFs3dModeSet, AFractionalChangeOnTheSameModeSetsItOnce)
{
  // 23.976 HDR10 to 24 Dolby Vision on 2160p24: the 1000/1001 policy changes, a
  // mode set in the driver with Dolby Vision's colour: no UPDATE after it
  EXPECT_FALSE(AMLFs3d::UpdateAfterModeSet(true, false, false, true));
  // forced on the same mode and the same policy (an HDR or Dolby Vision change
  // alone): the commit changes nothing in the driver, UPDATE sets it
  EXPECT_TRUE(AMLFs3d::UpdateAfterModeSet(true, false, false, false));
}

TEST(AMLFs3dModeSet, AHotplugSwitchAlwaysSetsTheLinkAgain)
{
  // Kodi's record of the mode in use is not the output's after a TV re-synced:
  // a hotplug switch sends UPDATE whatever the mode names say
  EXPECT_TRUE(AMLFs3d::UpdateAfterModeSet(true, true, true, false));
  EXPECT_TRUE(AMLFs3d::UpdateAfterModeSet(true, true, false, false));
  EXPECT_TRUE(AMLFs3d::UpdateAfterModeSet(true, true, false, true));
}

TEST(AMLFs3dEntryOnce, TheFirstAskWhileNotEmulatingForces)
{
  AMLFs3d::EntryOnce entry;
  EXPECT_TRUE(entry.Force(true, true, true, false, "1080p60 fp"));
  // refused: the renderer sets the resolution again, and nothing is forced
  EXPECT_FALSE(entry.Force(true, true, true, false, "1080p60 fp"));
  // another mode asked for is another entry
  EXPECT_TRUE(entry.Force(true, true, true, false, "1080p24 fp"));
}

TEST(AMLFs3dEntryOnce, TheNextFilmIsForcedAgain)
{
  AMLFs3d::EntryOnce entry;
  EXPECT_TRUE(entry.Force(true, true, true, false, "1080p60 fp"));
  EXPECT_FALSE(entry.Force(true, true, true, true, "1080p60 fp"));
  // the desktop kept hardware based at the stop, on a 2D mode
  EXPECT_FALSE(entry.Force(true, true, false, false, "1080p60"));
  EXPECT_TRUE(entry.Force(true, true, true, false, "1080p60 fp"));
  // or the stop alone
  entry.Reset();
  EXPECT_TRUE(entry.Force(true, true, true, false, "1080p60 fp"));
}

TEST(AMLFs3dEntryOnce, NothingIsForcedWhileEmulatingOrWithoutEmulation)
{
  AMLFs3d::EntryOnce entry;
  EXPECT_FALSE(entry.Force(true, true, true, true, "1080p24 fp"));
  EXPECT_FALSE(entry.Force(true, true, true, false, "1080p24 fp"));
  EXPECT_FALSE(entry.Force(false, true, true, false, "1080p60 fp"));
  EXPECT_FALSE(entry.Force(true, false, true, false, "1080p60 fp"));
}

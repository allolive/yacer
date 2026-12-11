# Frame-sequential 3D

Show 3D films on a 2D display with active shutter glasses: the drivers emulate
frame packing on a display with game VRR, and Kodi's stock hardware-based 3D
mode plays on it, with the CoreELEC control "3D on a VRR display" on. The video
layer alternates the eyes on every vsync, game VRR runs the output at a whole
multiple of the film rate, each eye gets its own GUI at full 1080p, and an
external emitter follows the eye the box reports; the emitter, the glasses
delay and the per-film depths are the `service.shutter3d.allolive` add-on's.

The kernel patches:
- 01 reports which eye each vsync carries, and lets it be swapped.
- 02 makes game VRR settable under DRM and exact on any base mode (its
  `vrr_rate` attribute goes with 16, the emulation setting the rate itself).
- 03 scans out the GUI half that matches the eye the video shows on each frame
  (its `osd_fa_3d` parameter goes with 17, the emulation choosing the layout).
- 04 shows MVC one eye per vsync on linear-MIF chips (S6): one full picture, the
  eye of each vsync loaded into it, a frame kept by a pause included.
- 05 switches vd2 off when MVC is shown as one picture: the frames before the 3D
  mode was set had switched it on for the second eye.
- 06 adds 1080p165 (read from a DisplayID) as a game-VRR base, with exact
  1000/1001 rates on it: the TV draws each eye in 5.6 ms instead of 8.
- 07 refuses a game-VRR rate the mode cannot take before touching VRR (-EINVAL),
  and leaving VRR gives back the mode's line count and clears the VRR packet,
  also when the output goes away (plugout, suspend, reboot).
- 08 keeps a 3D type the player sets from being lost to the vsync's MVC bit.
- 09 publishes VRR as enabled only after the configuration it enables.
- 10 places one eye that many pixels right for 3D depth (`fa_depth`), on its
  vsyncs only, where the video window leaves the room on screen.
- 11 sends a VESA timing (1080p165) as YCbCr 4:4:4, 10-bit where it fits, when
  the sink takes 4:4:4: the RGB the S6 made for it was full range in a frame
  stating limited, and the picture came out dark.
- 12 makes the fast game-VRR base the sink's own fastest 1080p above 120 Hz
  (144, 165, 240 Hz), read from its EDID (DisplayID Type I or VII, detailed
  timings) within the link's 600 MHz, in place of one fixed 1080p165 timing.
- 13 makes fa_sync give the eye on screen (the one RDMA put out at this vsync,
  not the one chosen for the next) and the time its first active line leaves
  the encoder: a glasses delay of 0 is the start of the eye's picture.
- 14 keeps the format and depth a Dolby Vision tunnel decides on a VESA
  timing (4:2:2 12-bit for low-latency DV on 1080p165), where 11 made it
  4:4:4 and it fell to 8-bit under a frame stating 4:2:2.
- 15-17 let the drivers emulate frame packing on a 2D display with game
  VRR, so stock Kodi's hardware-based 3D mode plays frame-sequentially:
  behind `amhdmitx0/fs3d` ("off" by default; Kodi writes it from its
  control, 18_52). 15 is the video layer's part and the one
  state the others share: the eye phase from time, the alternation owned by
  the output, the film's frames picked to land at a group's first vsync,
  the timing per group, `osd_eye_invert`, the frame-packed window on one
  eye narrowed by `fa_depth`. 16 is the HDMI side: the switch, `fs3d_cap`,
  `fs3d_state`, frame packing held as a virtual stereo flag rather than the
  hardware one. 17 is DRM's: the base mode swapped in at atomic_check and
  attributed on itself, VRR after the mode set, the real mode for the
  hardware, the GUI on one eye, vblanks, flips, fences and CRC once per group
  with a virtual scanout position, the GUI table armed at a group's last
  vsync, and the leave on `3doff` and when Kodi goes. Host tests of the
  arithmetic (`fs3d_logic.h`) are in `common_drivers_tests`.
  Dolby Vision (owner's decision 2026-11-24): the Dolby Vision and HDR
  pipeline plays the film as on any mode, its global settings deciding
  (tone mapping included). When Dolby Vision itself goes out, the base is
  one the sink carries it on (owner, 2026-11-24: side by side and top and
  bottom 3D must play with Dolby Vision or HDR): today's, else 1080p120,
  else 1080p60 with the film at twice its rate; `refused dolby-vision` only
  when none carries it. HDR10 and Dolby Vision side-by-side films played
  in 3D on the box with their signalling intact.
- 18 adds `/sys/class/video/pic_probe`: per real vsync, in every output mode,
  the 90 kHz pts of the frame on screen from it and the time its first
  active line leaves the encoder (CLOCK_MONOTONIC_RAW), with the
  frame-packed group and place while emulating, and how that vsync's pass
  wrote its registers (RDMA or directly), which decides the frame shown.
  The picture side of an A/V delta taken from the driver alone, without
  Kodi's clock or its vblank pairing.

The decoder patch (media_modules-aml):
- 01 pins both MVC views' buffers for a frame kept on screen (pause, seek), so
  the paused 3D picture is not overwritten.
- 02 hands MVC frame slots out and takes them back in any order, with a slot
  pool, a ready queue and buffers returned by reference, so a picture held by
  the display no longer blocks the next one or leaks a buffer after a restart.
- 03 reports a 720p picture as 720 lines high, not 736.
- 04 publishes a picture only once both its views are decoded.
- 05 looks a picture's pts up a little inside its own packet: the firmware
  now and then reports a position just before it, and two neighbouring
  pictures then came out with each other's timestamps.

The Kodi patches:
- MVC is decoded with both views, and Kodi's own 3D handling applies, where
  aml_display_support_3d says so: the sink's HDMI 3D, or the drivers'
  emulation with the control on (52). On a 2D TV with game VRR and the
  control off, 3D files play as 2D, as before.
- 03 adds the action stereoinvert and the infolabel Player.StereoInvert, so
  a skin can offer the eye swap next to the audio and subtitle offsets.
- 06 starts MVC, after an open or a seek, at a picture that carries its own
  SPS and PPS: a remux whose header holds stale ones never showed a picture
  when it was resumed at an IDR without them. A seek waits only for a stream
  whose own sets differ from the header's.
- 07 lets Kodi start on a 1000/1001 mode its list has no entry for: one that
  died in 3D at 23.976 fps left the output at 119.88 Hz, and every restart
  failed to create its window until a reboot.
- 08 draws the HDR GUI composite over the whole of a frame-packed GUI and
  the HDR subtitles for each eye; subtitles drawn once for both eyes take
  no depth.
- 11 consumes an empty packet instead of handing it back forever.
- 12 starts the Blu-ray second view where the first starts, after a seek too.
- 13-17 make the AML decoder recover on its own: one NAL walker for the
  packet scanners (in its own header, testable on its own); the
  hvcC length size read as the converter reads it; a decoder timed out on no
  progress or no picture rather than on the last picture; each packet's header
  and pts written once, with its outcome reported (added, dropped, retry,
  reset), a refused packet fed again unchanged; and after a reset, decoding
  resumes at a keyframe instead of on macroblocks.
- 18-20 are plain Kodi fixes the Blu-ray 3D work needs: a Blu-ray stream set
  up again is not its own duplicate, a menu-selected stream takes its new
  hints, and the play item's clip is found again after an angle change.
- 21-31 make the Blu-ray 3D second view follow the first: restarted at a clip
  join or seek, kept across a stream change, read on through a failed read or
  a stalled source, the base view's wait for it bounded (resynced by the play
  item each picture came from), and, when it cannot be read, the base view
  played alone as 2D for the rest of the playlist.
- 32 picks the output mode again when the HDMI 3D signal changes in playback,
  so a 2D fallback leaves frame packing.
- 43 puts back the timestamps of two pictures the MVC decoder hands out
  swapped after a restart, holding one picture back; one older than a picture
  already out goes as a drop rather than stepping the film back.
- 46 shows a 3D disc menu's still picture.
- 47 keeps a 3D picture's time as it was read.
- 50 keeps a 3D disc's second view when it is opened over a playing film:
  whether the video stream player decodes it is answered for the codec its
  OpenStream has just created, no longer read from the video thread's codec,
  which is empty while that thread closes the previous film's decoder (the
  extension was turned off, and the disc played in 2D, a few times in a hundred).
- 51 holds what Kodi's AML code decides about the drivers' emulation: the
  gate of aml_display_support_3d with the CoreELEC control "3D on a VRR
  display", the value Kodi writes to fs3d, and the migration of a persisted
  Active 3D (10 becomes hardware-based and turns the control on).
- 52-56 turn the drivers' emulation on from Kodi: the CoreELEC control "3D on
  a VRR display" (moved to System > Yacer > Video by 98_01) gates
  aml_display_support_3d on fs3d_cap and writes fs3d; a saved Active 3D
  becomes the hardware-based mode with the control on (52). Gated on the
  emulation: one mode set at entry and stop, the film's frame-packed
  resolution, Invert at once and for the GUI, side by side and top and
  bottom, the film waiting for the switch (53); one notification and the
  latency tweak by the real rate (54); 3D kept through a TV re-syncing its
  link (56).
- 57 keeps the drivers' 3D from one film to the next (a decoder closed in 3D
  less than 5 s ago, the player playing, the next decoder not yet open or
  open on a stereo layout, a mono one left within 1.5 s) as the driver's
  hold (hdmitx `fs3d_hold`): a plain mode of the same base keeps the link,
  and the driver leaves when the hold ends.
- 58 has the AML re-pick take the frame-packed mode at the film's rate
  straight from the mode list (not the whitelist, whose default list on a
  4K desktop leaves every 1080p frame-packed mode out); where there is
  none, the film plays in 2D rather than Hardware based on a 2D mode. AML
  code only: a real 3D sink keeps Kodi's choice.
- 59 compares the mode in use at the frame-packed size while the drivers
  emulate it, so the renderer's request for the frame-packed resolution
  once the film's rate is known finds it set (one mode set at entry).
- 60 forces a mode switch for a stereo change to or from hardware based
  only where it starts or ends the drivers' emulation, so a stop (the
  desktop mode set while still hardware based, then the stereo mode off)
  sets one mode; other stereo changes keep Kodi's rule.
- 61 draws the stop's desktop at its own size with the emulation: hardware
  based on a 2D mode is that mode (not a surface of two stacked eyes, nor a
  plane of their height), and a window is kept only where its surface is the
  size asked for. A real 3D TV keeps Kodi's surface and plane.
- 62 sends the connector's UPDATE after a forced mode switch only where
  neither the mode nor the 1000/1001 policy changed, or at a hotplug, so
  leaving 3D for a 4K film, or 23.976 HDR10 to 24 Dolby Vision on one mode,
  sets it once.
- 63 takes a whole refresh of the real output rate (fs3d_state) out of the
  frame latency at each start while the drivers emulate, as 18_44 did in
  HFR VRR, until a box A/B shows the emulation does without it.
- 66 has AMLLatency take the picture's alignment from pic_probe (kernel
  18): the first line of each picture newly on screen against Kodi's clock
  at it, in place of the pts_video and vblank pairing, which read a whole
  period out wherever the poll met the frame handover (the -42 ms samples
  in 3D). Off on a kernel without pic_probe.
- 68 lists the header-only AML parts in their library's HEADERS.
- 73 works a 3D disc's MVC view order out from the stream's own stereo mode
  (with Invert, the helper GetPicture uses) until the first picture gives the
  player its copy, and again when that copy comes, rather than from an empty
  copy that swapped the eyes for the whole film at random; the order applied
  is logged with what it came from.

Gone with HFR VRR, Kodi's own frame-sequential mode (step 5 of the move into
the drivers): 01, 02, 04, 05, 35-37, 39-42, 44 (now 63), 45 and 49, and the
HFR VRR parts of 03 and 08. The glasses delay, the picture depth and the per-film
subtitle depth are the shutter3d add-on's; 49's film file is 23_04.

Gone to upstream's own reading of the disc's subtitle depth (CoreELEC/xbmc
840aacc9ac, 1c628974d3, 45dde9dc21) and 30-coreelec-mvc_subtitle_depth on
top of it: 09 (our parser and tables), 38 (every subtitle, zeros), 55 (the
film's offset), 67 (the latch) and an earlier 69 (the offset's reset).

MV-HEVC 3D films (upstream rewrites their two views into one HEVC stream)
play eye by eye here: the decoder keeps both views as full pictures at the
source's size and bit depth (media_modules-aml 06), the video layer shows
each eye its own (common_drivers 19), and Kodi asks for it (kodi 69).
The demuxer flags such a film as 3D at 3840x2160 and 1920x1080 or 1088, or
where the container states a stereo mode; other sizes play the base view.
The rewritten stream keeps the film's own reorder depth (kodi 70): a fixed 9
used up every buffer eye by eye.
Frame-sequential 3D keeps the vinfo of the base on the wire, and a Dolby
Vision picture larger than its core can read in the base's line time is
averaged two into one by the video layer's reader (common_drivers 20).
- 71 enters 3D again for the film after a stop, where the frame-packed mode
  carries the desktop mode's name.
- 72 sets the mode once where such a film is left.

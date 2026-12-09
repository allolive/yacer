# Audio and video in step

The display and the receiver each run their own clock, so picture and sound
drift apart and the player can only correct in steps big enough to notice.
The picture side stays here: where each frame really lands on the display,
and the clock held in step with the refresh. The sound side is the sync
engine's (group 29): it measures the delay from the drivers' own timeline,
lands the start, and trims the audio rate (common_drivers 01's control)
against the picture residual this group publishes.

The picture's timing: shared display helpers (01), the measured display
latency (02), the genlock that ticks the clock in step with the display (03,
20), and its placement of the picture through the frame latency instead of a
clock step (29). AMLLatency measures the pipeline and keeps the figure across
playbacks (06), schedules a start with the pipeline measured before rather
than the buffer-count guess (36), and, where a frame spans several refreshes,
aims past the early threshold and takes a steady whole-refresh offset out
(48). Patch 05 carries the audio sync error from Kodi's audio engine to the player and
the platform (ProcessInfo), which the page the sync engine reads publishes;
its old lip-sync log line went with the audio measurement. 04, 15 and 23 are
safety fixes in the same code: the crtc id instead of a pointer a TV
reconnect may free, the clock read under its lock, and the resolution read
on the main thread only.

Starts after a mode change: playback starts only once a queued refresh rate
change has been made, and stays paused for "Wait after a display change"
(1.5 s by default) while the TV and a receiver behind it find the sound
again (25); audio and video are put on the clock after the change, against
the output the film plays on (26). The picture held through that wait is
placed for the new mode as soon as the display is back, not with the next
frame (49). Patch 32 lets the platform say where in the
refresh a frame would land; 41 takes that phase out of the clock at a start
or seek, so the first frame lands centred.

ActiveAE's correction, as stock Kodi does it, with single-bug fixes the
platforms without a trim rely on: a stepped clock by the error measured, not
less (08); one correction after every resynchronisation (09); no sync
reading across a sink reopen (11); the error credited in the domain it is
measured in (12); a resync across a display reset (13); the band judged in
real time too (14); the first correction after a resync aimed at zero (39);
late audio corrected here rather than handed to the player's clock, which
with 05, 08 and 39 would correct the same error twice (47).

Frames reach the decoder from CoreELEC's vsync presenter, which keeps turning
whatever the GUI does. The timing patches observe each refresh in the
presenter's vsync wait and act where it hands a frame over; the render loop
does both only when the presenter is not running.

`kodi_tests/TestAMLGenlock.cpp` runs the genlock against a test clock.

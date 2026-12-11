# Sync engine seam

What Kodi tells the sync engine, the ALSA card "YSE" whose one device carries
every output mode - PCM, bitstream and Virtual Sound - to the AML card through
the engine, which owns the AML card's PCMs, their routing and the clock trim.
Kodi plays to `hdmi:CARD=YSE,DEV=0` as to any ALSA device; these patches add
only what the engine cannot learn from the stream itself:

- **01** the codec, before the open: the engine's enumerated control
  "Audio Codec" (items numbered as `IEC958_mode_codec`) is set in the same
  pre-open step that sets the AML card's codec controls. The engine prepares
  the AML backend from it. The AML card's own devices are untouched.
- **02** where the audio player flushed its sink: a process-wide listener on
  `CProcessInfo`, called after each `m_audioSink.Flush()` returns, so the
  engine cuts the tail it still holds at exactly that point (shared code: only
  `CVideoPlayerAudio` knows when its flush returned).
- **03** the player page, `/run/yse/page` (`struct yse_kpage` of the engine,
  under a seqlock): the frame on screen and the vblank it started drawing at,
  Kodi's clock with its CLOCK_MONOTONIC_RAW stamp and speed, the flush and
  generation marks, Kodi's sync state, the display mode and the player
  session. The engine computes the picture residual it lands from it. The
  pairing behind it belongs to `11-coreelec-av_sync` patch 02
  (`CAMLLatency::Update`, `RDMA_COMMIT_VBLANKS`); this group only reads it out
  through one call, so it moves with that code.
- **04** a renderer takes the bitstreams it decodes: a sink driver can say a
  device decodes some bitstreams itself, and `CActiveAE::SupportsRaw` passes
  those through whatever the passthrough settings say - they describe what a
  receiver is sent. When that changes, the audio player switches its codec as
  after a display reset (shared code: the decision is ActiveAE's, the switch
  the audio player's).
- **05** the engine's renderer: while Virtual Sound renders, the engine lists
  what it decodes in `/run/yse/renderer`; the ALSA sink answers 04 from it for
  the engine's device. With Virtual Sound off Kodi's settings are obeyed as
  they stand, and they are never changed.
- **06** the page's picture from the driver's own stamp: where AMLLatency
  takes its alignment from `pic_probe` (`18-coreelec-frame_sequential_3d`
  kodi 66), 03's call carries that picture (the vblank before the one its
  first line came at, and its pts) in place of the pairing's; the fields
  keep their meaning. Without the stamp, as 03.
- **07** "Audio PLL trimming" (`coreelec.amlogic.audiopll`, on by default)
  turns the engine's clock trim off for receivers that crackle on a moving
  clock: the AML window system writes `/storage/.config/yse-trim` ("on"/"off";
  the yse package's `yse-start` adds `--no-trim` for "off") and restarts
  `yse-core` only once nothing has played for two seconds, never while a
  film or music plays or is paused. A note, "Needs the YSE audio output",
  shows under it while Kodi's audio device is another. Each playback start
  that does not go through the engine (another device, or the engine's
  daemons down) is logged, and the first in a boot shows "Audio not on YSE".
  A value saved before the update is carried over by `yse-kodi-devices trim`
  (`yse-trim-setting.service`, before the core and Kodi) from the copy of
  guisettings.xml the device step made before Kodi dropped the setting.
- **08** a pause holds what the sink was given: a sink driver that can hold
  its output (`IAESink::Hold`, `Release`) is held at a pause instead of
  flushed; the sink thread then reads none of its queue and writes nothing,
  and the resume goes on from the first sample not heard without a resync
  (no muted window). A flush, a closed device or the stream going away ends
  the hold and discards it; a sink that cannot hold pauses as before
  (shared code: the pause and its flush are ActiveAE's, the queue its sink
  thread's).
- **09** the engine's device holds (`snd_pcm_pause`), where its PCM can
  pause; a flush while held drops it. The card's own devices keep Kodi's
  pause: their DMA would stop the HDMI carrier. A PCM prepared and not
  started (a seek while paused) holds by the sink writing nothing.
- **10** the page tells the clock stop and restart: `CAMLCodec::SetSpeed`
  publishes, with the generation it moves, the clock as it stands, its
  CLOCK_MONOTONIC_RAW stamp and its speed (0 at a stop: a pause, caching,
  the wait for sync). The engine stops the sound where the clock stopped
  and plays what it took since first when it runs again.
- **11** ALSA's default is the engine's device while it is the engine's
  plugin: the yse package makes it so (`pcm.!default`, type `yse`), and Kodi
  lists it as "Default (YSE, HDMI)". Until then Kodi knew the engine's device
  only by "CARD=YSE" in its name, and on the default set no codec, held no
  pause and said "Audio not on YSE". A default of another type (a user's
  `asound.conf`) is not the engine.
- **13** a stream starts from its first sample on the engine's device: its
  told delay is exact from that sample, so a start, seek or resync goes from
  SYNC_START straight to adjusting, from that sample's error (silence ahead
  of a sample the clock has not reached, a skip only of samples it has
  passed), with no window of the film muted to measure it. Other sinks keep
  ActiveAE's window (shared code: the start of a stream's sync is
  ActiveAE's).
- **14** the engine's device gets no silence of the sink's own: ActiveAE's
  sink wrote a buffer of silence ahead of a start out of idle and kept
  writing it while no stream played; neither is in the delay the first
  sample (13) is measured against, so either written around a start moved
  it, and 11_09 stepped the clock by it. IAESink::NeedsSilence() lets an
  output say no; the ALSA sink does on the engine's device, which keeps its
  own carrier. Shared code: the silence is written by ActiveAE's sink
  thread.
- **15** an un-pause starts the sound ahead of the picture (the timed
  start, page proto 2): with the clock still stopped Kodi asks on the page,
  the engine replays the end of what was heard (the lead-in) and answers in
  /run/yse/start when its first held frame is told; the player restarts the
  clock moved to read the stop at that instant, running over the lead-in
  while the picture holds. No answer within the lead-in configured, or no
  stream on the engine's device: the clock starts at once. Shared code: one
  CProcessInfo accessor and the player's clock restart, which only the
  player can do.
- **16** a timed start lands on the display grid (page proto 3): the request
  carries the instant at which the clock reading its start value puts the
  picture at phase 0 (the genlock's own phase, from the AML codec) and the
  vblank period; the engine answers on that grid, so the picture keeps its
  phase against the refresh across the restart.
- **17** the engine's device is listed again when Virtual Sound changes what
  it offers: under Virtual Sound it advertises the renderer's layouts (its
  channel maps, 2 to 8 channels, every IEC 61937 carrier rate) whatever the
  TV's ELD offers, the TV's again with it off. Kodi lists a device when it
  enumerates and keeps an idle sink open, so the ALSA sink watches the
  engine's count (`caps_generation`) and asks ActiveAE for a device change,
  the HDMI hotplug's path, once no player plays (a change seen mid-film waits
  for the pause or the stop). Shared code: none beyond the ALSA sink's AML
  block, where the engine's device is known.
- **20** that caps change reopens the sink only when what it opened needs
  it: ActiveAE lists the devices again (the next open takes the new
  capabilities) and reconfigures only if the device is gone, the sink got
  less than it asked for (fewer channels, another rate), or the device no
  longer offers what is open (a bitstream: its type, its carrier's rate and
  its carrier's channel count: the carrier's slots are AE_CH_RAW). A reconfigure
  flushes the stream's buffers, about a second the player had handed over:
  mid-film in the add-on's pause the resume went on a second ahead of the
  picture and was then muted back. Any reconfigure that flushes a stream now
  puts it on the clock again. Shared code: ActiveAE's reconfigure and its
  flush (IAE::DeviceCapsChange, CActiveAESink::DeviceInfo); the decision is
  AMLSyncEngineCaps.h.
- **21** a caps change is told at once, playing or not, and a reopen that is
  needed waits for the film's pause: ActiveAE answers each numbered ask
  (kept, waits, reopened) and the watcher writes the answer to
  /run/yse/kodi-caps, so the add-on pauses only when a reopen waits (before,
  every On and Off mid-film paused a second). The reason for a reopen is
  logged. Shared code: the wait and the answers are in ActiveAE's handler
  and message loop (MsgCapsChange); IAE::DeviceCapsChange takes whether it
  may reopen and the ask's number.
- **22** a renderer takes a stream's own channels: while the engine's
  renderer renders on the PCM device (04's hook answers for PCM),
  ActiveAE gives it the stream's own layout up to eight channels,
  whatever the speaker setting says, and does not encode the PCM to
  AC-3 for a 2.0 receiver; a layout kept across streams only when it
  holds every channel of the stream; a fixed configuration stands.
  Before, a 2.0 setting had the renderer take a downmix (L + 0.707 C +
  0.707 Ls, no LFE) of every multichannel PCM film. When a renderer comes
  or goes with a film playing, the stream asks for another layout and
  the caps change (20, 21) reopens for it (ASKS_OTHER): On gets a 5.1
  film its 5.1, Off gets the receiver the setting's layout again. With
  no renderer, nothing changes. Shared code: the layout is ActiveAE's
  decision, the reopen its caps change handler's.
- **23** a buffering hold mid-film ends on the display's grid: the source
  underrun hold (`02-kodi-nfs_stall` 06), or any buffering that stopped
  the running clock, restarted it at the instant the cache came back, off
  the display's grid, and the picture moved against the clock by the
  hold's length modulo the refresh (box 12-02: +17.1 to -12.5 ms at seven
  holds, the trim then taking minutes at 50 ppm). Its end on
  CACHESTATE_PLAY is now held, the clock still stopped, to the first grid
  instant at which the picture keeps its phase (16's grid, at most one
  refresh, slept to its last millisecond and read the rest of the way),
  and the AML codec writes the restart to the page at that instant, so the
  engine releases the sound there and not when the video thread's SetSpeed
  publishes (0.3 to 6.0 ms later on the box). No lead-in, nothing played
  again. A flush, a start, a seek, the end or a stream closing ask
  nothing. Shared code: one CProcessInfo accessor, asked in SetCaching
  right before the player restarts the clock.
- **24** a start on the engine's device is timed by the engine (page proto
  4, the SPOT request): a film's start, a seek and a saved spot ask at the
  streams' sync, the clock still stopped and nothing of the new audio
  written; the engine answers the instant the clock reads its start value,
  on 16's grid, the clock is put on it, and ActiveAE takes no correction:
  nothing filled, nothing skipped. Paused at the sync, the un-pause is the
  start. A saved spot starts its sound the configured lead-in ahead of the
  spot (the demuxer seeks that much earlier, the pictures before the spot
  decoded and not shown). Shared code: CProcessInfo accessors, the
  player's request and clock, and the time of the first sample the audio
  player gave the output, which only it knows.
- **25** a buffering hold's end on the engine's device is timed by the
  engine: 23's restart is asked as the timed un-pause (15, on 16's grid), so
  a late core tick within the engine's release budget moves nothing. AML
  code only.
- **26** is free: the ActiveAE flush fix filed here first is
  `01-kodi-hardening` 20, as it is not the engine's.
- **27** a codec that goes leaves its successor's hooks in place: a film
  opened while another plays makes the new AML codec before the one playing
  closes, whose destructor cleared the new one's hooks (11_32's phase, 15,
  23, 24, 25): no timed start, un-pause or lead-in for the rest of that film.
  The hooks are claimed first and cleared only by their owner
  (utils/AMLHookOwner.h).
- **28** a start the engine does not answer puts the clock on its first
  sample: ActiveAE measures the first sample's error as the output tells its
  delay and the AML codec moves the running clock by it, checked, read and
  moved in one step of the clock's (CDVDClock::MoveRunning); nothing is filled
  or skipped. A flush ends any arming.
- **29** a start that is not timed says why (the AML side's reasons: no stream
  open on the engine's device, no answer file, no player page).
- **30** every restart of the clock on the engine's device is timed by the
  engine and on the page: the clock asks the platform before it restarts from a
  stop (an un-pause request, unless the player asked for that restart already)
  and tells every stop, restart and setting to a listener that writes the
  clock to the page at once, a picture or not. The hooks are copied out and
  called with no lock of the clock's held, on any path: a change made under
  the clock's lock (ErrorAdjust, MoveRunning) is told once the lock is let
  go, as the listener reads the clock. A restart being timed blocks nothing
  else of the clock. Shared code: two generic hooks in CDVDClock, the one
  place every restart goes through, and its lock knowing its holder.
- **31** a Virtual Sound toggle while paused gives the un-pause its timed
  start: a reopen the caps watcher (21) asked for under a paused film has the
  player put its stream back on the time on screen first (the restore seek of
  an audio stream switch, no announcement), and "reopened" is said only once
  it is made, so the add-on's un-pause is 24's SPOT; nothing filled, nothing
  skipped. A stream that cannot be sought, or a live one, is not sought, and
  a lost display (no sync can come) ends the wait at once, the seek made
  when the display is back. A stream that never syncs with the display there
  is waited for as long as the film stays paused: Kodi does not bound that
  wait, Virtual Sound's add-on does (it un-pauses after 10 s without
  "reopened"). A move told during the wait is held with it, said with its own
  generation as "asked" until the seek is made.
  Shared code: CProcessInfo's numbered ask and answer, and the seek in
  VideoPlayer, which alone can make it.

What the engine side provides: the "Audio Codec" control on the YSE card, and
`/run/yse/renderer` (`magic 0x31525359 "YSR1"`, `proto 1`, `generation`,
`codecs`: `1 << IEC958_mode_codec` per bitstream, generation written after the
codecs; `caps_generation`, a fifth word, moving when the advertised
capabilities change for the renderer (17)), created before Kodi starts and never removed; and a pause callback
on its PCM (09): `snd_pcm_pause` stops it taking frames at once, keeps what
was written, tells the delay of what it holds, keeps the carrier alive with
its own pause bursts, and goes on from the first frame not heard.

And from the drivers, so it places audio by the box's own timing:

- **CoreELEC-settings/01** the settings add-on sets Kodi's audio device back
  (at every Kodi start, and when a Bluetooth sink goes) as Kodi lists it now,
  found by the remembered id: the "<id>|<label>" it remembered matched no
  device once the engine's card was renamed, nor does a bare id set at run
  time, and Kodi fell back to its default output.
- **linux/01** snd-dummy's card and PCM names as module options (`name`,
  `pcm_name`): the engine's card is an snd-dummy, and alsa-lib names the
  card's devices from them ("YSE, HDMI" rather than the hard-coded "Dummy,
  Dummy PCM"). The yse package sets them. Kodi shows the engine's device by
  its hint's description (the plugin reports no card): alsa-lib's own is two
  lines, so the package hides it and gives the device a one-line hint, "YSE,
  HDMI" (`config/50-yse.conf`, `config/Dummy.conf`).
- **common_drivers/01** "FRDDR FIFO Bytes" on each playback PCM of the AML
  card, the FIFO behind its DMA (depth, and fill while it runs), so the engine
  counts the frame leaving the FIFO rather than the one the DMA fetched.

# Passthrough bitstreams packed and timed right

Bitstreamed audio - TrueHD, Atmos, DTS-HD, DTS:X - is decoded by the receiver
rather than the box. Five generic Kodi fixes to how it is packed and timed:
the pause filler is cached by everything that shapes it, not by its length
alone (01); a codec reset clears the MAT packer's half-built output, so a seek
cannot mix the old stream's payload into the new (06); a raw buffer is
charged its encoded frame's duration, not its byte count over the sample
rate (08); and TrueHD takes its timestamps from the access units it carries,
so the first frame after a seek or a start is not labelled with the time of
the units dropped ahead of the first major sync (13). And a seek while paused
whose first picture is well after its audio (14): a flush keeps the stream's
pause (ActiveAE starts a flushed stream running, so the audio ran while the
player was paused), and the audio from before where playback starts is dropped
by the audio player before the sink, the frame across the start kept whole,
rather than by the engine's sync once the picture moves.

Keeping the carrier alive across a pause, and holding a resume until the
receiver plays, are the sync engine's (group 29): the engine keeps the IEC
carrier with the session's own pause bursts while Kodi pauses, and lands the
resume itself, so the player-side preparation these patches once carried is
gone.

`kodi_tests/` runs the real packers and codec: the pause cache (`TestIECPause`),
the MAT reset (`TestMATReset`) and the TrueHD timeline over six rates, dropped
units, a split major, packets without a PTS, several units per packet, RAW
and a reset (`TestTrueHDTimeline`, which fails on the tree without 13); the
real audio sink over an engine stream that starts running on a flush, as
ActiveAE's does (`TestAudioSinkPause`, three of four cases fail without 14),
and the drop before the start with where the audio player applies it
(`TestAudioPreroll`).

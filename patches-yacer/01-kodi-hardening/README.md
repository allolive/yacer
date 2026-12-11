# Kodi robustness

Kodi's own parsers and helpers should survive malformed, truncated or
unreadable input rather than trusting it, and its threads should not outlive
what they use. A disc's title change should not hold the player up either:
stop, pause and seek keep working while the old title plays out, and the
time shown is the picture's. Writing the log file waits on storage, so a
thread of its own does it rather than every thread that logs. When the audio
engine's sync empties a buffer, the sink must not fill the time with
silence. A window opened again animates again: one made in code, such as the
dim screensaver, kept the animations a skin's unload turned off, and stayed
on at its dim level once closed. An add-on can set a class attribute of its
own subclass of a Kodi class, as any Python class allows. A broadcast whose
video DTS lag its PTS, and that leaves the DTS out of some PES, keeps its
timestamps: a DTS that is only the PTS copied is replaced by the stream's
own run rather than read as a jump. An audio sink that failed to open is
opened again at the next configuration rather than taken as open in the
format it had before, though never while the sink thread has not answered
the last one; a resampler that could not be set up, at a stream's start or
in its middle, is never called and the engine configures again; and the
engine's delay counts encoded frames only for a sink that has them. A flush
of the engine's resample and tempo stages forgets the time of the last
sample they had, so a first buffer stamped 0 after a seek back to the start
is not stamped with the time before the seek. No Amlogic in any of it, so it
is all upstreamable.

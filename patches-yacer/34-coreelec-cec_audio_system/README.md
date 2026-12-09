# CEC: the box as an audio system

A TV talks audio over CEC (System Audio Mode, ARC and eARC requests) only to a
device that says it is an audio system. The CEC client device mode in Kodi offers
Recording, Playback and Tuner; this adds Audio System, so a box that takes the TV's
eARC audio itself can present itself as the TV's sound system, as an AVR does.
The device type default is Automatic: an audio system where the board's eARC input is on (it only works on the TV's ARC port, and nothing at boot says which port the cable is in), a recording device elsewhere. A type already chosen is kept.

A TV that sends its sound to an audio system asks it over CEC whether it is on, which
sound formats it takes, and to start the audio return channel. libCEC refused the last
two as unknown, so the TV gave up and asked again every few seconds, restarting the
playing source's audio each time. The libcec patch answers them for a device libCEC runs
as an audio system: on, the formats the box takes, and the ARC start/stop exchange.

The audio system also keeps the TV's picture of the audio return channel true: it opens it
when it is up (Kodi's CEC client start, and wake), ending first whatever the TV believed from
before, and ends it when it goes down (sleep through Kodi, reboot / shutdown / Kodi stopping
through libCEC's client close), as Android's audio system does, one second at most per step.

Once the channel is open (and at every restart of it, which an input change comes through) the
audio system also asks the TV for its current latency over CEC (HDMI 2.0 Request Current Latency).
It is a probe, only logged: whether this TV answers when asked is what it finds out.

An audio system also reports its own volume and mute: Kodi's level goes to libCEC (a new
SetAudioSystemStatus), which answers a source's or the TV's Give Audio Status with it and reports a
change to the TV while the system audio mode is on. A source that forwards its volume keys
to the audio system (a second box on the TV) then gets a level to show instead of "unknown".

# CEC: the box as an audio system

A TV talks audio over CEC (System Audio Mode, ARC and eARC requests) only to a
device that says it is an audio system. The CEC client device mode in Kodi offers
Recording, Playback and Tuner; this adds Audio System, so a box that takes the TV's
eARC audio itself can present itself as the TV's sound system, as an AVR does.
The device type default is Automatic: an audio system where the board's eARC input is on (it only works on the TV's ARC port, and nothing at boot says which port the cable is in), a recording device elsewhere. A type already chosen is kept.

A bus has one audio system address (5). Where another device holds it (an AVR or a soundbar
on the TV), the box is not the audio system: libCEC logs that and registers it as a recording
device, with full CEC (libcec/08), where before it registered nothing and the box had no CEC.
Kodi acts as an audio system only where libCEC holds address 5 for it (the bus, not the
configured type, is the test), so it then acts as a recording device: volume keys to the AVR, no
ARC start, the active-source activations a source makes. Kodi sends its configuration again
after any CEC setting change, the type still Audio System; libCEC keeps the type it registered
as. The fallback lasts until Kodi opens CEC again (a restart, or CEC switched off and on), even
if address 5 frees meanwhile: only a new registration asks for 5 again.

What the box can know of the link does not say more at start. The eARC receiver reports what
it attends ("eARC_RX attended type": DISCONNECT, ARC or eARC): eARC means the cable is on the
TV's eARC port with eARC running, but DISCONNECT does not mean another port. ARC is attended
only once the TV has started ARC over CEC, which it does only with an audio system, and after
the box starts with the TV on, the TV stays on CEC ARC until its own eARC engine restarts (33's
known limitation). Choosing the audio system only with the link up would therefore leave the box
a recording device on nearly every start, so Automatic does not wait for it.

A TV that sends its sound to an audio system asks it over CEC whether it is on, which
sound formats it takes, and to start the audio return channel. libCEC refused the last
two as unknown, so the TV gave up and asked again every few seconds, restarting the
playing source's audio each time. The libcec patch answers them for a device libCEC runs
as an audio system: on, the formats the box takes, and the ARC start/stop exchange.

The audio system also keeps the TV's picture of the audio return channel true, through two
libCEC calls of its own (AudioSystemStartArc, AudioSystemEndArc): it opens the channel when it
is up (Kodi's CEC client start, and wake), ending first whatever the TV believed from before,
and ends it when it goes down (sleep through Kodi, reboot / shutdown / Kodi stopping through
libCEC's client close), as Android's audio system does, one second at most per step.

An audio system is never made the active source, by Kodi or by libCEC. When the TV routed to the
box's address, libCEC made the audio system active. It cannot send Active Source, so the activation
was retried every second, and each retry powered the TV on, which then could not be turned off. The
libcec patch refuses that activation: nothing is sent and nothing is left pending. A standby from
the TV also ends any activation still waiting for its retry, whatever the device type, and an
activation that fails while the TV is in standby arms no retry (Kodi's own activation failing just
after the standby), so libCEC never turns back on a TV the user has just turned off: on a TV using
libCEC's base handler every retry of a source's activation sent Image View On, as the audio
system's did on the LG.

An audio system also reports its own volume and mute: Kodi's level goes to libCEC (a new
SetAudioSystemStatus), which answers a source's or the TV's Give Audio Status with it and reports a
change to the TV while the system audio mode is on. A source that forwards its volume keys
to the audio system (a second box on the TV) then gets a level to show instead of "unknown".

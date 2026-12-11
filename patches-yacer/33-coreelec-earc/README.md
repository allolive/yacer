# eARC input on the Ugoos AM9 Pro

The AM9 Pro's HDMI port can receive audio sent back by a TV over eARC: its
S905X5 has an eARC receiver, which upstream's device tree leaves off. These
patches let the receiver and its sound card come up and ship both enabled (04),
and a switch in dtb.xml, earc_receiver (default on), turns both off or on again.
A fresh install reads its dtb.xml options from the dtb, so it starts on; the
switch's name is new so that an "off" an earlier test build's migration saved
under the old name, earc_input, is dropped. Without an eARC partner the receiver's
discovery times out and nothing else happens; a TV set to eARC then sends its
audio to the box. Measured with a TV playing: eARC connected, Dolby TrueHD
(MAT) and Dolby Digital Plus with Atmos captured intact, the TrueHD decoding to
the same samples as the source.

Probe failures unpublish the receiver (05); a hot-plug callback, and every helper
the other audio drivers call, reads the receiver under the lock its removal clears it
under, so none follows it into freed memory or queues work after the removal has
cancelled it. The hot-plug callbacks run in atomic context (hdmitx's from its interrupt
handler) and only record and queue: the receiver is set up from a work item under the
driver's mutex, as the suspend's disconnect is. The probe sets up the work items before
the callbacks that queue them are registered, and from the suspend's start to the
resume a hot-plug is recorded, not acted on, so nothing turns the clocks back on while
the suspend gives them back; the resume acts on what was recorded. After a suspend the receiver attends the
cable again (06): once every device has resumed, it takes the hot-plug state hdmitx read
in its own resume, since the board has no hdmitx_5v pin whose pulse would report it.

The receiver lists LPCM as 8 channels in the capabilities it hands to the TV (07); with
2 listed, a source the TV decoded to 5.1 or 7.1 arrived as stereo.

It also lists DTS and DTS-HD (08), for TVs that send them; the LG used for the measurements
sends only Dolby formats over eARC.

## Known limitation

The box cannot make the TV start eARC discovery: the TV drives the hot-plug line, the
receiver only senses it, and this board has no +5 V control. After the box boots or
resumes with the TV already on, the TV settles on CEC ARC (Dolby Digital / Digital Plus
work); lossless eARC starts when the TV restarts its own eARC engine: its "eARC support"
setting off and on, or a cable reseat. A TV power cycle keeps eARC once it is running.
Software on the box that was tried without effect: HDMI mode change, output off and on,
display off, CEC terminate / re-initiate, receiver restarts, a full HDMI suspend and resume.

# Brightness for shutter glasses: Dolby Vision and SDR

In frame-sequential 3D each eye sees the picture for part of the time only.
A Dolby Vision film is brightened by exactly that, up to the display's own
peak, using the lens timing the shutter glasses add-on reports. Where the add-on also says how much
light an open lens lets through, the picture is brightened for that too. Only in that
3D. The add-on may switch the brightening off; the less light it says an open
lens lets through, the more the picture is brightened.
The add-on may also say how to make up for the colour of the lenses, as a red,
green and blue balance, which goes into a Dolby Vision picture, brightened or
not, and into SDR sent as HDR10. Kodi tells the add-on the numbers of the last
boost it worked out.

It handles HEVC Dolby Vision without an enhancement layer (profiles 5, 8 and
20); a profile 7 stream goes on as it came unless it is converted, and AV1 is
not looked at. A tint grows with the level, and a little room is left under
the display's peak for its strongest colour.

With the add-on's switch for it, an SDR film in the same 3D goes out as HDR10:
its white at 100 nits times the boost, with the tint, and never
above 70 % of the display's peak (the Dolby VSVDB's, else the HDR10 static
metadata's; a display stating neither is left alone). The video is decoded with
BT.1886's 2.4. The video driver converts it only in the 3D it was asked in, and
not where SBTM supplies the matrix. With the brightening off, SDR stays SDR. The menus and the subtitles are brightened too, as
the glasses darken them as much: the driver's own gain for them (their white at
312.5 nits) times the film's multiplier, no higher than the film's limit, 70 % of
the display's peak (the last two values of the driver's fs3d_sdr_hdr, the
multiplier in thousandths and that limit in nits; none where the multiplier rounds
to 1). Starting from a brighter white than the film's 100 nits, they reach that
limit at a smaller multiplier, and from there on are brightened less than the film;
on a display whose 70 % is below their own white they keep their own, never
dimmed. They are not tinted. A change made while paused is taken up on resume; between two films in a
held 3D the picture is SDR until the next one asks. HDR10 and HLG films go out
as they came.

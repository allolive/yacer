# Dolby Vision brightness for shutter glasses

In frame-sequential 3D each eye sees the picture for part of the time only.
A Dolby Vision film is brightened by exactly that, up to the display's own
peak, using the lens timing the shutter glasses add-on reports. Where the add-on also says how much
light an open lens lets through, the picture is brightened for that too. Only in that
3D, and nothing to set.
The add-on may also say how to make up for the colour of the lenses, as a red,
green and blue balance, which goes into the picture with the brightness.

It handles HEVC Dolby Vision without an enhancement layer (profiles 5, 8 and
20); a profile 7 stream goes on as it came unless it is converted, and AV1 is
not looked at. A tint grows with the level, and a little room is left under
the display's peak for its strongest colour.

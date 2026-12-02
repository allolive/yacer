# MVC subtitle depth

A 3D Blu-ray's subtitles and menu drawn at the depth the disc sets, frame by
frame. Upstream CoreELEC reads the depth (CoreELEC/xbmc 840aacc9ac,
`CMVCOffsetMetadata`), passes each PG stream's offset sequence to the decoder
(45dde9dc21) and carries the depth with each render buffer, scaled with the
subtitle's picture, in frame packing and the split modes (1c628974d3). These
patches are what we change on top of it; none of them reads the stream
itself.

- 01 makes the disc's depth replace `subtitles.stereoscopicdepth` instead of
  adding to it; the setting covers subtitles the disc gives no depth. The
  depth travels as a `std::optional<int>`, empty where there is none.
- 02 (AML) counts a sequence that has given nothing but zeros as no depth,
  so the setting stands in until the disc gives a value; from then on its
  zeros are depths, through seeks too.
- 03 gives text subtitles (a file's, a translated one, SSA) and DVD subtitles
  the disc's depth too, not only picture subtitles; text follows the
  picture's scale on screen as picture subtitles do.
- 04 holds a subtitle's depth from its first drawn frame until it goes, per
  subtitle source (`OverlayStereoDepth.*`): a subtitle on screen never moves
  in depth by itself. The viewer's settings still move it at once.
- 05 adds the hidden `subtitles.stereoscopicdepthoffset` (-20..20), the
  film's own subtitle depth the `service.shutter3d.allolive` add-on sets,
  added to whichever depth applies; reset to 0 at Kodi's start.
- 06 draws a disc menu at the depth of its own offset sequence (the IG
  stream's, from the playlist's STN_table_SS) and flat where the disc gives
  none; a menu follows its sequence frame by frame and takes neither the
  setting nor the film's offset. BD-J menus stay flat: libbluray does not
  implement the BD-J 3D graphics offset API, so a Java program's depth
  never reaches the player.

- 07 gives a subtitle from outside a 3D disc (a text, .sup or VobSub file)
  the offset sequence of a disc subtitle stream of the play item: the first
  in the file's language, else the first, stream number 1, the disc's
  default; streams that name none are passed over. A subtitle with its own
  sequence (a disc stream's, an MKV 3d-plane tag) keeps it.

Host tests (`kodi_tests`): upstream's reader compiled with 02's rule and
07's choice of sequence, and 04's latch.

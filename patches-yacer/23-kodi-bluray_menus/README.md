# Blu-ray menus

The menus Blu-ray discs carry, Java ones included, playing as a standalone player
plays them.

The `libbluray` patch fixes the library Kodi plays them through.

Kodi patch 02 builds on Kodi's own disc-menu overlays, which outlive a flush:
it hands each plane over on its own, so only the menu's plane outlives a
flush and counts as a menu, and the subtitles libbluray draws are flushed
with the video.

Kodi patch 04 keeps values for each film on this player, in the profile's
`films.json` rather than the shared video database (CFilmFile).

Kodi patch 08 lets each disc play as the region chosen for it from its playback
choices, or as the only region its HDMV program asks for; it keeps the choice in
that film file.

Kodi patch 09 ends playback when a disc's HDMV program has ended, where Kodi read
again and again at once until stopped by hand.

Kodi patch 10 counts a Java disc as in a menu only while its graphics show, so
Select opens the player bar during the film instead of going to an empty menu.

Kodi patch 11 shows a Java menu when the player reaches it, not when the disc's
program draws it: seconds earlier, over the clip before it, where its buttons
did nothing.

# Stereo playback

Upstreamable Kodi fixes for how a 3D film picks its stereo mode.

- **01** when a stereo mode (frame packed, side by side, top and bottom) is
  looked for, the stereo variant of each whitelisted 2D mode - the same size,
  scan and refresh rate - counts as whitelisted with it. Before, a 3D film in
  Hardware based on a 3D sink with such a whitelist stayed on the 2D mode and
  showed its stacked frame top and bottom. Searches for 2D modes are unchanged.
- **02** with the playback mode at Mono, a 3D video's stream change sets Mono
  and tells the player only when Mono is not set yet. Before, every stream
  change did, the player chose the resolution again and reported a stream
  change again: once a frame, with an extra presenter wake each time.

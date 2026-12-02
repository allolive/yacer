# Memory

What playback leaves behind goes back to the system once nothing plays, so
Kodi's memory comes back to the same floor after every film instead of
climbing film after film.

Movable memory fills the regular and the CMA area evenly, and only what CMA
cannot give back stays out of it, so an allocation that cannot use CMA does
not meet an out-of-memory kill while CMA is free, and a decoder still gets
its contiguous memory when a film starts.

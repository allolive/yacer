# Tests for the Dolby Vision brightness in glasses 3D.

# the numbers: gain, lens timing, the sink's peak: header-only
yacer_add_test(
  NAME AMLGlassesBoost
  STANDARD 17
  SOURCES TestAMLGlassesBoost.cpp
)

# the RPU rewriter, on made-up RPUs
yacer_add_test(
  NAME AMLRpuBoost
  STANDARD 17
  SOURCES TestAMLRpuBoost.cpp
  KODI_SOURCES xbmc/cores/VideoPlayer/DVDCodecs/Video/AMLRpuBoost.cpp
  INCLUDES ${KODI_SOURCE}/xbmc/cores/VideoPlayer/DVDCodecs/Video
)

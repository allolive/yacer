# The whitelist's stereo-variant rule: an inline function of Resolution.h,
# which carries nothing of Kodi with it.
yacer_add_test(
  NAME StereoWhitelist
  STANDARD 17
  SOURCES TestStereoWhitelist.cpp
)

# The stream change's "already as asked" rule: an inline function of
# StereoscopicsManager.h.
yacer_add_test(
  NAME StereoModeAsAsked
  STANDARD 20
  SOURCES TestStereoModeAsAsked.cpp
)

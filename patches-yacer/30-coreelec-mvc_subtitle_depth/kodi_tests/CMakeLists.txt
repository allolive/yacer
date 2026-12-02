# Tests for the MVC subtitle depth group.
#
# Upstream's offset reader (CMVCOffsetMetadata) compiled as it is, with the
# rule of 02 on what it reads: a sequence of zeros is no depth until the disc
# gives one, for subtitles and for a menu's own sequence alike. A subtitle from
# outside the disc takes a disc stream's sequence (07, Bluray3dSubtitlePlane.h).
yacer_add_test(
  NAME MvcSubtitleDepth
  STANDARD 20
  SOURCES TestMvcSubtitleDepth.cpp
  KODI_SOURCES xbmc/utils/MVCOffsetMetadata.cpp
  INCLUDES ${YACER_SHIMS}
)

# A subtitle's depth, held from its first draw (04): header-only.
yacer_add_test(
  NAME OverlayDepthLatch
  STANDARD 17
  SOURCES TestOverlayDepthLatch.cpp
)

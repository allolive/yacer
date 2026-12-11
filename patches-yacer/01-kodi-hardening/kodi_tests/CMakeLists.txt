# Tests for the patches in this group.
#
# The third patch, which bounds the vvcC parser, has no suite here: reaching
# CBitstreamConverter::Open means linking FFmpeg's libraries and compiling
# Kodi's FFmpeg wrapper, which pulls in the settings and threading stacks.
# Extracting the vvcC parse into a translation unit of its own - the way
# 11-coreelec-av_sync/17 extracted CSyncError - would make it testable here.

yacer_add_test(
  NAME HevcSei
  SOURCES TestHevcSei.cpp
  KODI_SOURCES xbmc/utils/HevcSei.cpp xbmc/utils/BitstreamReader.cpp
)

# The real queue and synchronise message, so the drain a stop has to end is
# the one the stream players wait in.
yacer_add_test(
  NAME MessageQueueDrain
  STANDARD 20
  SOURCES TestMessageQueueDrain.cpp
  KODI_SOURCES xbmc/cores/VideoPlayer/DVDMessage.cpp
               xbmc/cores/VideoPlayer/DVDMessageQueue.cpp
               xbmc/cores/VideoPlayer/DVDDemuxers/DemuxPacketStore.cpp
               xbmc/threads/Event.cpp
               xbmc/platform/posix/threads/RecursiveMutex.cpp
  INCLUDES ${YACER_SHIMS} ${KODI_SOURCE}/xbmc/platform/posix
           ${KODI_SOURCE}/xbmc/cores/VideoPlayer
)

# Header-only: the player's decision each pass while an old title plays out.
yacer_add_test(
  NAME NextStreamDrain
  SOURCES TestNextStreamDrain.cpp
)

# Header-only: which of a disc's times belongs to the picture on screen.
yacer_add_test(
  NAME DisplayTimeAnchors
  SOURCES TestDisplayTimeAnchors.cpp
)

# A video DTS that is only the PTS copied by a PES without a DTS, in a stream
# whose DTS lag its PTS: header-only.
yacer_add_test(
  NAME DemuxDtsFromPts
  STANDARD 17
  SOURCES TestDemuxDtsFromPts.cpp
)

# The broadcast's own DTS/PTS through the demuxer's guard and on through
# VideoPlayer's UpdateTimestamps and CheckContinuity, extracted unchanged from
# the patched tree at configure time.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${KODI_SOURCE}/xbmc/cores/VideoPlayer/VideoPlayer.cpp"
  "${KODI_SOURCE}/xbmc/cores/VideoPlayer/VideoPlayer.h"
  "${KODI_SOURCE}/xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemux.h"
  "${CMAKE_SOURCE_DIR}/videoplayer_continuity_sections.py")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/videoplayer_continuity_sections.py"
  "${KODI_SOURCE}" "${CMAKE_CURRENT_BINARY_DIR}/continuity"
  COMMAND_ERROR_IS_FATAL ANY)
yacer_add_test(
  NAME DemuxDtsContinuity
  STANDARD 20
  SOURCES TestDemuxDtsContinuity.cpp
  INCLUDES ${YACER_SHIMS} ${CMAKE_CURRENT_BINARY_DIR}/continuity
)

# A resampler that cannot be set up mid-stream (01_18): ActiveAEBuffer.cpp itself against a
# stand-in resampler, sample memory and format helpers the test defines; the engine's reaction
# and the sink's answered CONFIGUREs (01_17), read from the patched tree.
yacer_add_test(
  NAME ResampleFailure
  STANDARD 20
  SOURCES TestResampleFailure.cpp
  KODI_SOURCES xbmc/cores/AudioEngine/Engines/ActiveAE/ActiveAEBuffer.cpp
               xbmc/cores/AudioEngine/Utils/AEChannelInfo.cpp
  INCLUDES ${YACER_SHIMS} ${KODI_SOURCE}/xbmc/platform/posix
  DEFINES KODI_SOURCE_DIR="${KODI_SOURCE}"
)

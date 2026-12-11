# Tests for the Kodi side of the sync engine: what Kodi tells it and how.

# The codec the pre-open step names, the engine's device, and what its renderer
# decodes: AMLSyncEngine.cpp itself, with the logger shim.
yacer_add_test(
  NAME SyncEngineCodec
  STANDARD 20
  SOURCES TestSyncEngineCodec.cpp
  KODI_SOURCES xbmc/utils/AMLSyncEngine.cpp
  INCLUDES ${YACER_SHIMS}
)

# The player page: layout against the engine's header, the seqlock under a
# concurrent reader, the counts, and δ against CAMLLatency's alignment.
yacer_add_test(
  NAME SyncPage
  STANDARD 20
  SOURCES TestSyncPage.cpp
  KODI_SOURCES xbmc/utils/AMLSyncEngine.cpp
  INCLUDES ${YACER_SHIMS}
  LIBRARIES pthread
)

# The renderer hook: CAESinkFactory's routing to a driver, and the decision
# table for the engine's device with Virtual Sound on and off. ServiceBroker
# and StringUtils are ordinary functions the test binary defines; the
# ServiceBroker.h beside this file stands in for the tree's, whose global
# instance needs the whole application to construct.
yacer_add_test(
  NAME RendererPassthrough
  STANDARD 20
  SOURCES TestRendererPassthrough.cpp
  KODI_SOURCES xbmc/utils/AMLSyncEngine.cpp xbmc/cores/AudioEngine/AESinkFactory.cpp
               xbmc/cores/AudioEngine/Utils/AEChannelInfo.cpp
  INCLUDES ${CMAKE_CURRENT_SOURCE_DIR} ${YACER_SHIMS} ${KODI_SOURCE}/xbmc/platform/posix
)

# Where the shared lines sit: every flush of the audio sink is followed by the
# flush mark, and the renderer check leads SupportsRaw. Read from the patched
# tree, so a rebase that moves them fails here.
yacer_add_test(
  NAME SyncEngineSeam
  STANDARD 20
  SOURCES TestSyncEngineSeam.cpp
  DEFINES KODI_SOURCE_DIR="${KODI_SOURCE}"
)

# Audio PLL trimming: the engine's flag, when the core may restart with it
# (only once nothing plays), and the notice off the engine. AMLSyncEngine.cpp
# itself, with the logger shim.
yacer_add_test(
  NAME AudioTrim
  STANDARD 20
  SOURCES TestAudioTrim.cpp
  KODI_SOURCES xbmc/utils/AMLSyncEngine.cpp
  INCLUDES ${YACER_SHIMS}
)

# Where the setting, its note and the window system's calls sit, read from the
# patched tree (the Yacer menu's Audio group once 98_01 has moved it there).
yacer_add_test(
  NAME AudioTrimSeam
  STANDARD 20
  SOURCES TestAudioTrimSeam.cpp
  DEFINES KODI_SOURCE_DIR="${KODI_SOURCE}"
)

# The page goes out for every frame handed over: a long run (play, pause,
# resume, seek) at film and high refresh rates, the picture's stamp taken where
# it can be and the pairing otherwise. AMLPicProbe.h is header-only.
yacer_add_test(
  NAME SyncPageSource
  STANDARD 20
  SOURCES TestSyncPageSource.cpp
)

# A pause on the engine's device holds the output instead of flushing it:
# where those lines sit, read from the patched tree.
yacer_add_test(
  NAME PauseHoldSeam
  STANDARD 20
  SOURCES TestPauseHoldSeam.cpp
  DEFINES KODI_SOURCE_DIR="${KODI_SOURCE}"
)

# A start on the sync engine's device from its first sample, no muted window:
# where those lines sit, read from the patched tree.
yacer_add_test(
  NAME StartSyncSeam
  STANDARD 20
  SOURCES TestStartSyncSeam.cpp
  DEFINES KODI_SOURCE_DIR="${KODI_SOURCE}"
)

# No silence ahead of a start on the sync engine's device: the accessor's
# default on a real IAESink, and where the sink thread and the ALSA sink use
# it, read from the patched tree.
yacer_add_test(
  NAME StartSilence
  SOURCES TestStartSilence.cpp
  INCLUDES ${YACER_SHIMS} ${KODI_SOURCE}/xbmc/platform/posix
  DEFINES KODI_SOURCE_DIR="${KODI_SOURCE}"
)

# The timed start: the page's request outside the seqlock, the engine's answer
# file and the wait for it, the un-pause against a stand-in core; where the
# player restarts the clock on the answer, read from the patched tree.
yacer_add_test(
  NAME TimedStart
  STANDARD 20
  SOURCES TestTimedStart.cpp
  KODI_SOURCES xbmc/utils/AMLSyncEngine.cpp
  INCLUDES ${YACER_SHIMS}
  DEFINES KODI_SOURCE_DIR="${KODI_SOURCE}"
  LIBRARIES pthread
)

# A stream's timed start (29_24): a film's start, a seek and a saved spot ask
# the engine with the clock stopped, the clock reads its start value at the
# instant answered and ActiveAE takes no correction; against a stand-in core,
# and where the player, the audio player, ActiveAE and the AML codec take part,
# read from the patched tree.
yacer_add_test(
  NAME TimedStream
  STANDARD 20
  SOURCES TestTimedStream.cpp
  KODI_SOURCES xbmc/utils/AMLSyncEngine.cpp
  INCLUDES ${YACER_SHIMS}
  DEFINES KODI_SOURCE_DIR="${KODI_SOURCE}"
  LIBRARIES pthread
)

# Virtual Sound on or off mid-film: the sink open on the engine's device
# reopens only when what it opened needs the new capabilities, and a flush of a
# stream's queue restarts its sync; the decision, and where ActiveAE and the
# ALSA sink take it, read from the patched tree.
yacer_add_test(
  NAME EngineCapsReopen
  STANDARD 20
  SOURCES TestEngineCapsReopen.cpp
  KODI_SOURCES xbmc/cores/AudioEngine/Utils/AEChannelInfo.cpp
  INCLUDES ${YACER_SHIMS} ${KODI_SOURCE}/xbmc/platform/posix
  DEFINES KODI_SOURCE_DIR="${KODI_SOURCE}"
)

# A buffering hold mid-film ends on the display's grid: SetCaching, extracted
# unchanged from the patched tree, through the source underrun hold's states
# against a stand-in clock and platform; the picture keeps its phase against
# the display's refresh across each hold the box measured, and nothing asks for
# the engine's lead-in. The grid instant and the wait are AMLSyncEngine.cpp's.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${KODI_SOURCE}/xbmc/cores/VideoPlayer/VideoPlayer.cpp"
  "${KODI_SOURCE}/xbmc/cores/VideoPlayer/VideoPlayer.h"
  "${CMAKE_SOURCE_DIR}/videoplayer_caching_sections.py")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/videoplayer_caching_sections.py"
  "${KODI_SOURCE}" "${CMAKE_CURRENT_BINARY_DIR}/caching"
  COMMAND_ERROR_IS_FATAL ANY)
yacer_add_test(
  NAME CachingResume
  STANDARD 20
  SOURCES TestCachingResume.cpp
  KODI_SOURCES xbmc/utils/AMLSyncEngine.cpp
  INCLUDES ${YACER_SHIMS} ${CMAKE_CURRENT_BINARY_DIR}/caching
  LIBRARIES pthread
)

# A codec's hooks stay its successor's (29_27): the registry, header-only, with
# a close racing a claim; where the AML codec claims and releases, read from the
# patched tree.
yacer_add_test(
  NAME HookOwner
  STANDARD 20
  SOURCES TestHookOwner.cpp
  DEFINES KODI_SOURCE_DIR="${KODI_SOURCE}"
  LIBRARIES pthread
)

# A Virtual Sound toggle while paused (29_31): ProcessRestoreSeek, extracted
# unchanged from the patched tree, against a stand-in message queue and process
# info, through what can become of the seek it queues; the ask is said made
# once the streams are on the clock again, or at once when nothing was flushed,
# whatever the seek's fate, with nothing outside the player to end the wait; and at once while the
# display is lost, when no sync can come (the lost display's pass, read from the patched tree).
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${CMAKE_SOURCE_DIR}/videoplayer_restore_seek_sections.py")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/videoplayer_restore_seek_sections.py"
  "${KODI_SOURCE}" "${CMAKE_CURRENT_BINARY_DIR}/restore_seek"
  COMMAND_ERROR_IS_FATAL ANY)
yacer_add_test(
  NAME RestoreSeek
  STANDARD 20
  SOURCES TestRestoreSeek.cpp
  INCLUDES ${YACER_SHIMS} ${CMAKE_CURRENT_BINARY_DIR}/restore_seek
  DEFINES KODI_SOURCE_DIR="${KODI_SOURCE}"
)

# The player's clock with a change listener installed (29_30) and the one-step move of a
# running clock (29_28): DVDClock.cpp itself, copied beside a stand-in reference clock (the real
# one is a thread on the window system's vblanks) and included by the test. The audio player's
# ErrorAdjust against the player's other changes of the clock, on two threads, the listener
# reading the clock as the AML codec's does; no change told with the clock's lock held.
set(dvdclock_dir "${CMAKE_CURRENT_BINARY_DIR}/dvdclock")
configure_file("${KODI_SOURCE}/xbmc/cores/VideoPlayer/DVDClock.cpp" "${dvdclock_dir}/DVDClock.cpp"
               COPYONLY)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/VideoReferenceClockStandIn.h"
               "${dvdclock_dir}/VideoReferenceClock.h" COPYONLY)
yacer_add_test(
  NAME ClockHooks
  STANDARD 20
  SOURCES TestClockHooks.cpp
  KODI_SOURCES xbmc/platform/posix/threads/RecursiveMutex.cpp
  INCLUDES ${dvdclock_dir} ${YACER_SHIMS} ${KODI_SOURCE}/xbmc/platform/posix
           ${KODI_SOURCE}/xbmc/cores/VideoPlayer
  LIBRARIES pthread
)

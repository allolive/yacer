# Tests for the passthrough pause/resume patches in this group.

# Both production packers, so the bytes checked here are the bytes the sink
# would hand the HDMI carrier.
yacer_add_test(
  NAME IECPause
  SOURCES TestIECPause.cpp
  KODI_SOURCES xbmc/cores/AudioEngine/Utils/AEBitstreamPacker.cpp
               xbmc/cores/AudioEngine/Utils/AEPackIEC61937.cpp
               xbmc/cores/AudioEngine/Utils/AEChannelInfo.cpp
               xbmc/cores/AudioEngine/Utils/PackerMAT.cpp
               xbmc/utils/BitstreamReader.cpp
  INCLUDES ${YACER_SHIMS} ${KODI_SOURCE}/xbmc/platform/posix
)

# The real audio sink over an engine stream that does what ActiveAE does on a
# flush (starts it running): a flush keeps the pause of the stream it flushes.
set(sinkpause_shims "${CMAKE_CURRENT_BINARY_DIR}/sinkpause_shims")
file(WRITE "${sinkpause_shims}/ServiceBroker.h" "#pragma once
class IAE;
// the engine the test stands up
class CServiceBroker
{
public:
  static IAE* GetActiveAE();
};
")
file(WRITE "${sinkpause_shims}/cores/VideoPlayer/Process/ProcessInfo.h" "#pragma once
class CProcessInfo
{
};
")
yacer_add_test(
  NAME AudioSinkPause
  SOURCES TestAudioSinkPause.cpp
  KODI_SOURCES xbmc/cores/VideoPlayer/AudioSinkAE.cpp
               xbmc/cores/AudioEngine/Utils/AEChannelInfo.cpp
               xbmc/platform/posix/threads/RecursiveMutex.cpp
  INCLUDES ${sinkpause_shims} ${YACER_SHIMS} ${KODI_SOURCE}/xbmc/platform/posix
)

# Audio from before where playback starts, dropped before the sink: the rule,
# and where the audio player applies it, read from the patched tree.
yacer_add_test(
  NAME AudioPreroll
  SOURCES TestAudioPreroll.cpp
  DEFINES KODI_SOURCE_DIR="${KODI_SOURCE}"
)

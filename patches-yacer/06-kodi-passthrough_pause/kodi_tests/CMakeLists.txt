# Tests for the passthrough pause/resume patches in this group.

# The real packer: a reset test that compared against an imitation of MAT
# framing would prove nothing about the framing the box emits.
yacer_add_test(
  NAME MATReset
  SOURCES TestMATReset.cpp
  KODI_SOURCES xbmc/cores/AudioEngine/Utils/PackerMAT.cpp
               xbmc/utils/BitstreamReader.cpp
  INCLUDES ${YACER_SHIMS} ${KODI_SOURCE}/xbmc/platform/posix
)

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

# Stand-ins for the codec's collaborators that say nothing about how it stamps
# TrueHD, written here because a patch group holds no subdirectories: process
# information that asks for IEC (the MAT path) unless a test sets raw, empty
# stream hints and codec options, and no settings, so dialogue-normalisation
# defeat is off. The codec, parser and MAT packer are the real ones.
set(truehd_shims "${CMAKE_CURRENT_BINARY_DIR}/truehd_shims")
file(WRITE "${truehd_shims}/cores/VideoPlayer/Process/ProcessInfo.h" "#pragma once
// IEC (the MAT path) unless a test asks for raw passthrough.
class CProcessInfo
{
public:
  bool raw = false;
  bool WantsRawPassthrough() const { return raw; }
};
")
file(WRITE "${truehd_shims}/DVDStreamInfo.h" "#pragma once
struct CDVDStreamInfo
{
  int profile = 0;
  int bitspersample = 24;
};
")
file(WRITE "${truehd_shims}/DVDCodecs/DVDCodecs.h" "#pragma once
class CDVDCodecOptions
{
};
")
file(WRITE "${truehd_shims}/utils/Variant.h" "#pragma once
class CVariant
{
public:
  int asInteger() const { return 0; }
};
")
file(WRITE "${truehd_shims}/settings/Settings.h" "#pragma once
#include \"utils/Variant.h\"
#include <vector>
class CSettings
{
public:
  static constexpr const char* SETTING_COREELEC_AUDIO_DIALNORMDEFEAT = \"unused\";
  std::vector<CVariant> GetList(const char*) const { return {}; }
};
")
file(WRITE "${truehd_shims}/settings/SettingsComponent.h" "#pragma once
#include \"settings/Settings.h\"
class CSettingsComponent
{
public:
  CSettings* GetSettings() { return nullptr; }
};
")
file(WRITE "${truehd_shims}/ServiceBroker.h" "#pragma once
#include \"settings/SettingsComponent.h\"
class CServiceBroker
{
public:
  static CSettingsComponent* GetSettingsComponent() { return nullptr; }
};
")

# The real codec, parser and MAT packer, with libavutil's crc.c for the major
# header's checksum: a timestamp test against an imitation of any of them
# would prove nothing about what reaches the receiver.
yacer_add_test(
  NAME TrueHDTimeline
  STANDARD 20
  SOURCES TestTrueHDTimeline.cpp
  KODI_SOURCES xbmc/cores/VideoPlayer/DVDCodecs/Audio/DVDAudioCodecPassthrough.cpp
               xbmc/cores/AudioEngine/Utils/AEStreamInfo.cpp
               xbmc/cores/AudioEngine/Utils/PackerMAT.cpp
               xbmc/cores/AudioEngine/Utils/AEChannelInfo.cpp
               xbmc/utils/BitstreamReader.cpp
               .yacer-src/libavutil/crc.c
  INCLUDES ${truehd_shims} ${YACER_SHIMS}
           ${KODI_SOURCE}/xbmc/platform/posix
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

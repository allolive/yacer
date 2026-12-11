# Host tests of the patched libCEC, the box as the TV's audio system.
#
# Every libCEC translation unit above the adapter is compiled from the patched tree
# (prepare-tree.py stages it); the bus is FakeAdapter.h, which also defines the adapter
# factory in place of adapter/AdapterFactory.cpp. No hardware backend and no udev are built.
set(YACER_LIBCEC_CORE
    src/libcec/CECClient.cpp
    src/libcec/CECProcessor.cpp
    src/libcec/LibCEC.cpp
    src/libcec/devices/CECAudioSystem.cpp
    src/libcec/devices/CECBusDevice.cpp
    src/libcec/devices/CECDeviceMap.cpp
    src/libcec/devices/CECPlaybackDevice.cpp
    src/libcec/devices/CECRecordingDevice.cpp
    src/libcec/devices/CECTuner.cpp
    src/libcec/devices/CECTV.cpp
    src/libcec/implementations/ANCommandHandler.cpp
    src/libcec/implementations/AQCommandHandler.cpp
    src/libcec/implementations/CECCommandHandler.cpp
    src/libcec/implementations/PHCommandHandler.cpp
    src/libcec/implementations/RHCommandHandler.cpp
    src/libcec/implementations/RLCommandHandler.cpp
    src/libcec/implementations/SLCommandHandler.cpp
    src/libcec/implementations/SYCommandHandler.cpp
    src/libcec/implementations/VLCommandHandler.cpp
    # the EDID physical-address lookup LibCEC.cpp calls; reads nothing without a backend
    src/libcec/platform/posix/os-edid.cpp
)

yacer_add_test(
  NAME TvStandby
  STANDARD 17
  SOURCES TestTvStandby.cpp
  LIBCEC_SOURCES ${YACER_LIBCEC_CORE}
)

# Another device (an AVR) holds the audio system address: the box registers as a recording
# device instead of not at all.
yacer_add_test(
  NAME AudioSystemTaken
  STANDARD 17
  SOURCES TestAudioSystemTaken.cpp
  LIBCEC_SOURCES ${YACER_LIBCEC_CORE}
)

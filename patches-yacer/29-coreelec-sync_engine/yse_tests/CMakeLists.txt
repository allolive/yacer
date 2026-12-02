# The one-time move of Kodi's devices to the engine (overlay/packages/audio/yse
# scripts/yse-kodi-devices), run as the box runs it, on files a test writes.
yacer_add_test(
  NAME KodiDevices
  STANDARD 17
  SOURCES TestKodiDevices.cpp
  DEFINES "YSE_KODI_DEVICES=\"${CMAKE_CURRENT_SOURCE_DIR}/../../../overlay/packages/audio/yse/scripts/yse-kodi-devices\""
)

# yse-start, which starts both daemons, run against a stand-in /proc/cpuinfo
# and stand-in daemons, on a PATH without nproc (CoreELEC's busybox has none)
yacer_add_test(
  NAME Start
  STANDARD 17
  SOURCES TestStart.cpp
  DEFINES "YSE_START=\"${CMAKE_CURRENT_SOURCE_DIR}/../../../overlay/packages/audio/yse/scripts/yse-start\""
)

# The package's ALSA config: what the renderer's output goes through
yacer_add_test(
  NAME AlsaConf
  STANDARD 17
  SOURCES TestAlsaConf.cpp
  DEFINES "YSE_CONF_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/../../../overlay/packages/audio/yse\""
)

# The engine's device name in Kodi ("YSE, HDMI") and Kodi's start after the
# engine is ready
yacer_add_test(
  NAME DeviceName
  STANDARD 17
  SOURCES TestDeviceName.cpp
  DEFINES "YSE_PKG_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/../../../overlay/packages/audio/yse\"" "YSE_GROUP_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/..\""
)

# CoreELEC's settings add-on restores Kodi's audio device by its id
yacer_add_test(
  NAME RestoreById
  STANDARD 17
  SOURCES TestRestoreById.cpp
  DEFINES "YSE_SETTINGS_PATCH=\"${CMAKE_CURRENT_SOURCE_DIR}/../CoreELEC-settings/01-bluetooth-restore-the-audio-device-by-its-id.patch\""
)

# Host tests of the kernel's arithmetic for SDR sent as HDR10 in 3D.
#
# fs3d_sdr_hdr.h is added by this group's common_drivers patch and depends on
# nothing of the kernel. It is taken out of the patch that adds it, at
# configure time, so the test compiles the header exactly as it ships.

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(sdr_patches "${CMAKE_CURRENT_SOURCE_DIR}/../common_drivers")
file(GLOB sdr_patch_files CONFIGURE_DEPENDS "${sdr_patches}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${sdr_patch_files} "${CMAKE_SOURCE_DIR}/patch_new_file.py")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/patch_new_file.py"
  "${sdr_patches}" "include/linux/amlogic/media/video_sink/fs3d_sdr_hdr.h"
  "${CMAKE_CURRENT_BINARY_DIR}/sdr/fs3d_sdr_hdr.h"
  COMMAND_ERROR_IS_FATAL ANY)

yacer_add_test(
  NAME Fs3dSdrHdr
  STANDARD 17
  SOURCES TestFs3dSdrHdr.cpp
  INCLUDES ${CMAKE_CURRENT_BINARY_DIR}/sdr
)

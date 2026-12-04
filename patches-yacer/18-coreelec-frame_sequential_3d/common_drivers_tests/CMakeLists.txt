# Host tests of the kernel's frame-sequential 3D arithmetic.
#
# fs3d_logic.h is added by this group's common_drivers patches and depends on
# nothing of the kernel. It is taken out of the patch that adds it, at
# configure time, so the test compiles the header exactly as it ships.

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(fs3d_patches "${CMAKE_CURRENT_SOURCE_DIR}/../common_drivers")
file(GLOB fs3d_patch_files CONFIGURE_DEPENDS "${fs3d_patches}/*.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${fs3d_patch_files} "${CMAKE_SOURCE_DIR}/patch_new_file.py")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/patch_new_file.py"
  "${fs3d_patches}" "include/linux/amlogic/media/video_sink/fs3d_logic.h"
  "${CMAKE_CURRENT_BINARY_DIR}/fs3d/fs3d_logic.h"
  COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/patch_new_file.py"
  "${fs3d_patches}" "include/linux/amlogic/media/video_sink/fs3d_core1.h"
  "${CMAKE_CURRENT_BINARY_DIR}/fs3d/fs3d_core1.h"
  COMMAND_ERROR_IS_FATAL ANY)

yacer_add_test(
  NAME Fs3dLogic
  STANDARD 17
  SOURCES TestFs3dLogic.cpp
  INCLUDES ${CMAKE_CURRENT_BINARY_DIR}/fs3d
)

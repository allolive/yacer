# Tests for the box acting as a CEC audio system.

# aml_earc_input_present() lives in AMLUtils.cpp, which pulls in the settings, the windowing and
# libamcodec: none of it is needed to read a text file. The function's own text is cut out of the
# patched source, so the test runs the shipped code, not a copy of it, and is included into the
# test below. The one thing changed is the file it reads: the literal "/proc/asound/pcm" becomes
# the test's own file (kPcmFile), which the test writes. A source that no longer has the function,
# or reads another file, stops here.
file(READ "${KODI_SOURCE}/xbmc/utils/AMLUtils.cpp" amlutils_cpp)
set(earc_start "bool aml_earc_input_present()\n{")
string(FIND "${amlutils_cpp}" "${earc_start}" earc_at)
if(earc_at EQUAL -1)
  message(FATAL_ERROR "AMLUtils.cpp: aml_earc_input_present() not found")
endif()
string(SUBSTRING "${amlutils_cpp}" ${earc_at} -1 earc_rest)
string(FIND "${earc_rest}" "\n}\n" earc_len)
math(EXPR earc_len "${earc_len} + 3")
string(SUBSTRING "${earc_rest}" 0 ${earc_len} earc_function)
string(FIND "${earc_function}" "\"/proc/asound/pcm\"" earc_path_at)
if(earc_path_at EQUAL -1)
  message(FATAL_ERROR "AMLUtils.cpp: aml_earc_input_present() no longer reads /proc/asound/pcm")
endif()
string(REPLACE "\"/proc/asound/pcm\"" "kPcmFile" earc_function "${earc_function}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/AMLEarcInputFunction.inc" "${earc_function}")

yacer_add_test(
  NAME AMLEarcInput
  STANDARD 17
  SOURCES TestAMLEarcInput.cpp
  INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
)

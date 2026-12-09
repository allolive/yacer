# Tests for the box acting as a CEC audio system.

# aml_earc_input_present() lives in AMLUtils.cpp, which pulls in the settings, the windowing and
# libamcodec: none of it is needed to read a text file. The function's own text is cut out of the
# patched source, so the test runs the shipped code, not a copy of it, and is included into the
# test below. A source that no longer has the function, or the header's default path, stops here.
file(READ "${KODI_SOURCE}/xbmc/utils/AMLUtils.cpp" amlutils_cpp)
file(READ "${KODI_SOURCE}/xbmc/utils/AMLUtils.h" amlutils_h)
if(NOT amlutils_h MATCHES "aml_earc_input_present\\(const char\\* pcmFile = \"/proc/asound/pcm\"\\);")
  message(FATAL_ERROR "AMLUtils.h: aml_earc_input_present must default its path to /proc/asound/pcm")
endif()
set(earc_start "bool aml_earc_input_present(const char* pcmFile)\n{")
string(FIND "${amlutils_cpp}" "${earc_start}" earc_at)
if(earc_at EQUAL -1)
  message(FATAL_ERROR "AMLUtils.cpp: aml_earc_input_present(const char* pcmFile) not found")
endif()
string(SUBSTRING "${amlutils_cpp}" ${earc_at} -1 earc_rest)
string(FIND "${earc_rest}" "\n}\n" earc_len)
math(EXPR earc_len "${earc_len} + 3")
string(SUBSTRING "${earc_rest}" 0 ${earc_len} earc_function)
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/AMLEarcInputFunction.inc" "${earc_function}")

yacer_add_test(
  NAME AMLEarcInput
  STANDARD 17
  SOURCES TestAMLEarcInput.cpp
  INCLUDES ${CMAKE_CURRENT_BINARY_DIR}
)

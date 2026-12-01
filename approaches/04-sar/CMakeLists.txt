# Approach #4: acoustic VNA + SAR. Self-contained build; reuses the C core in ../../mac/core
# (audio, chirp, WAV) and adds sc_vna + sc_sar. No Qt needed.
cmake_minimum_required(VERSION 3.16)
project(SonarSAR LANGUAGES C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(MSVC)
  add_compile_definitions(_USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)
  # the audio code uses C11 <stdatomic.h>, which MSVC only enables with this flag (VS 2022 17.5+)
  add_compile_options($<$<COMPILE_LANGUAGE:C>:/experimental:c11atomics>)
endif()

set(MAC_CORE ${CMAKE_CURRENT_SOURCE_DIR}/../../mac/core)
if(NOT EXISTS ${MAC_CORE}/miniaudio.h)
  message(FATAL_ERROR "mac/core/miniaudio.h not found: run this from a full checkout of the repo")
endif()

add_library(sarcore STATIC
  ${MAC_CORE}/sc_dsp.c ${MAC_CORE}/sc_wav.c ${MAC_CORE}/sc_ping.c
  ${MAC_CORE}/sc_audio.c ${MAC_CORE}/miniaudio_impl.c
  core/sc_vna.c core/sc_sar.c)
target_include_directories(sarcore PUBLIC core ${MAC_CORE})
set_source_files_properties(${MAC_CORE}/miniaudio_impl.c PROPERTIES COMPILE_OPTIONS "-w")
if(APPLE)
  target_link_libraries(sarcore PUBLIC "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
elseif(NOT WIN32)
  find_package(Threads REQUIRED)
  target_link_libraries(sarcore PUBLIC m Threads::Threads ${CMAKE_DL_LIBS})
endif()

add_executable(sarscan tools/sarscan.c)
target_link_libraries(sarscan PRIVATE sarcore)

enable_testing()
add_executable(test_sar tests/test_sar.c)
target_link_libraries(test_sar PRIVATE sarcore)
add_test(NAME sar COMMAND test_sar)

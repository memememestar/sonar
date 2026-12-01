# Approach 1: room resonance presence detection. Standalone build, reuses the C core in ../../mac/core
# (FFT, WAV, miniaudio) but not the Qt app.
cmake_minimum_required(VERSION 3.16)
project(Resonance VERSION 0.1.0 LANGUAGES C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(MSVC)
  add_compile_definitions(_USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)
endif()

set(SC_CORE ${CMAKE_CURRENT_SOURCE_DIR}/../../mac/core)
add_library(rescore STATIC res_core.c ${SC_CORE}/sc_dsp.c ${SC_CORE}/sc_wav.c)
target_include_directories(rescore PUBLIC . ${SC_CORE})
if(NOT WIN32)
  target_link_libraries(rescore PUBLIC m)
endif()

add_library(resaudio STATIC res_audio.c ${SC_CORE}/miniaudio_impl.c)
target_include_directories(resaudio PUBLIC . ${SC_CORE})
set_source_files_properties(${SC_CORE}/miniaudio_impl.c PROPERTIES COMPILE_OPTIONS "-w")
if(APPLE)
  target_link_libraries(resaudio PUBLIC "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
elseif(NOT WIN32)
  find_package(Threads REQUIRED)
  target_link_libraries(resaudio PUBLIC m Threads::Threads ${CMAKE_DL_LIBS})
endif()

add_executable(resonance resonance.c)
target_link_libraries(resonance PRIVATE rescore resaudio)

enable_testing()
add_executable(test_resonance test_resonance.c)
target_link_libraries(test_resonance PRIVATE rescore)
add_test(NAME resonance COMMAND test_resonance)

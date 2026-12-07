cmake_minimum_required(VERSION 3.21)
project(HeartScope VERSION 0.1.0 LANGUAGES C)

# Heart-rate monitor by ultrasonic echo phase tracking (no wall). Reuses the approach #3 phase
# tracker (../approaches/03-vitals/core) and the shared C core (../mac/core) without changing them.
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
add_compile_definitions(_USE_MATH_DEFINES)
if(MSVC)
  add_compile_options(/utf-8 $<$<COMPILE_LANGUAGE:C>:/experimental:c11atomics>)
endif()
set(SC_CORE ${CMAKE_CURRENT_SOURCE_DIR}/../mac/core)
set(VT_CORE ${CMAKE_CURRENT_SOURCE_DIR}/../approaches/03-vitals/core)

add_library(hbcore STATIC
  ${SC_CORE}/sc_dsp.c ${SC_CORE}/sc_wav.c ${SC_CORE}/miniaudio_impl.c
  ${VT_CORE}/sc_vitals.c ${VT_CORE}/vt_audio.c
  core/hb_heart.c core/hb_heart.h)
target_include_directories(hbcore PUBLIC core ${VT_CORE} ${SC_CORE})
set_source_files_properties(${SC_CORE}/miniaudio_impl.c PROPERTIES COMPILE_OPTIONS "-w")
if(APPLE)
  target_link_libraries(hbcore PUBLIC "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
elseif(NOT WIN32)
  find_package(Threads REQUIRED)
  target_link_libraries(hbcore PUBLIC m Threads::Threads ${CMAKE_DL_LIBS})
endif()

add_executable(heartbeat cli/heartbeat.c)
target_link_libraries(heartbeat PRIVATE hbcore)

enable_testing()
add_executable(test_heart tests/test_heart.c)
target_link_libraries(test_heart PRIVATE hbcore)
add_test(NAME heart COMMAND test_heart)

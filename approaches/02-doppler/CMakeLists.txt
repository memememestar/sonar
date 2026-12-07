# Approach 2: CW Doppler motion detector. Self-contained build; reuses the SoundScope C core
# (FFT, WAV, audio I/O) from ../../mac/core without changing it. No Qt needed.
cmake_minimum_required(VERSION 3.16)
project(Doppler LANGUAGES C)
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

set(SC_CORE ${CMAKE_CURRENT_SOURCE_DIR}/../../mac/core)

# DSP only (no audio hardware): used by the tests and the offline modes
add_library(dopdsp STATIC
  src/sc_doppler.c src/sc_dopsim.c src/sc_multi.c src/sc_msim.c src/sc_mrun.c src/sc_mlive.c
  ${SC_CORE}/sc_dsp.c ${SC_CORE}/sc_wav.c)
target_include_directories(dopdsp PUBLIC src ${SC_CORE})

# audio I/O from the shared core
add_library(dopaudio STATIC src/sc_audio2.c ${SC_CORE}/sc_audio.c ${SC_CORE}/miniaudio_impl.c)
target_include_directories(dopaudio PUBLIC src ${SC_CORE})
set_source_files_properties(${SC_CORE}/miniaudio_impl.c PROPERTIES COMPILE_OPTIONS "-w")
if(APPLE)
  target_link_libraries(dopaudio PUBLIC "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
elseif(NOT WIN32)
  find_package(Threads REQUIRED)
  target_link_libraries(dopaudio PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
endif()

if(NOT MSVC)
  target_link_libraries(dopdsp PUBLIC m)
  set_source_files_properties(src/sc_doppler.c src/sc_dopsim.c src/sc_audio2.c src/doppler_cli.c tests/test_doppler.c
    src/sc_multi.c src/sc_msim.c src/sc_mrun.c src/dopmulti_cli.c tests/test_multi.c
    src/sc_mlive.c src/dopsim_cli.c tests/test_mlive.c
    PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
endif()

add_executable(doppler src/doppler_cli.c)
target_link_libraries(doppler PRIVATE dopdsp dopaudio)

# several phones synced by a clap + several speaker tones (offline, no audio hardware)
add_executable(dopmulti src/dopmulti_cli.c)
target_link_libraries(dopmulti PRIVATE dopdsp)

# live simulator on the scenario pack (same engine as web-sim/)
add_executable(dopsim src/dopsim_cli.c)
target_link_libraries(dopsim PRIVATE dopdsp)

enable_testing()
add_executable(test_doppler tests/test_doppler.c)
target_link_libraries(test_doppler PRIVATE dopdsp)
add_test(NAME doppler COMMAND test_doppler)
add_executable(test_multi tests/test_multi.c)
target_link_libraries(test_multi PRIVATE dopdsp)
add_test(NAME multi COMMAND test_multi)
add_executable(test_mlive tests/test_mlive.c)
target_link_libraries(test_mlive PRIVATE dopdsp)
add_test(NAME mlive COMMAND test_mlive)

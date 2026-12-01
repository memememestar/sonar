cmake_minimum_required(VERSION 3.21)
project(VitalScope VERSION 0.1.0 LANGUAGES C CXX)

# Approach #3: breathing / micro-motion detection by echo phase tracking.
# Self-contained: reuses the C core and miniaudio from ../../mac/core without changing them.

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(VITALS_BUILD_APP "Build the Qt/QML app (off = C core, CLI and tests only)" ON)

# portability: M_PI on MSVC, UTF-8 source (the UI uses a few symbols like · and ▲)
add_compile_definitions(_USE_MATH_DEFINES)
if(MSVC)
  add_compile_options(/utf-8)
  # the audio code uses C11 <stdatomic.h>, which MSVC only enables with this flag (VS 2022 17.5+)
  add_compile_options($<$<COMPILE_LANGUAGE:C>:/experimental:c11atomics>)
endif()
set(SC_CORE ${CMAKE_CURRENT_SOURCE_DIR}/../../mac/core)

add_library(vtcore STATIC
  ${SC_CORE}/sc_dsp.c ${SC_CORE}/sc_wav.c ${SC_CORE}/miniaudio_impl.c
  core/sc_vitals.c core/sc_vitals.h
  core/vt_audio.c core/vt_audio.h)
target_include_directories(vtcore PUBLIC core ${SC_CORE})
if(MSVC)
  # vt_audio.c uses C11 <stdatomic.h>; MSVC (VS 2022 17.5+) only enables it behind this flag
  target_compile_options(vtcore PRIVATE $<$<COMPILE_LANGUAGE:C>:/experimental:c11atomics>)
endif()
set_source_files_properties(${SC_CORE}/miniaudio_impl.c PROPERTIES COMPILE_OPTIONS "-w")
if(APPLE)
  target_link_libraries(vtcore PUBLIC "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
elseif(NOT WIN32)
  find_package(Threads REQUIRED)
  target_link_libraries(vtcore PUBLIC m Threads::Threads ${CMAKE_DL_LIBS})
endif()

# command-line tool: live, offline (WAV) and synthetic demo
add_executable(vitals cli/vitals.c)
target_link_libraries(vitals PRIVATE vtcore)

enable_testing()
add_executable(test_vitals tests/test_vitals.c)
target_link_libraries(test_vitals PRIVATE vtcore)
add_test(NAME vitals COMMAND test_vitals)

if(VITALS_BUILD_APP)
  find_package(Qt6 6.4 REQUIRED COMPONENTS Quick QuickControls2)
  set(CMAKE_AUTOMOC ON)
  qt_add_executable(VitalScope WIN32 MACOSX_BUNDLE
    app/main.cpp
    app/vitals_bridge.cpp app/vitals_bridge.h
    app/vitals_views.cpp app/vitals_views.h)
  qt_add_resources(VitalScope "qml" PREFIX "/" BASE app FILES app/qml/Main.qml)
  target_link_libraries(VitalScope PRIVATE vtcore Qt6::Quick Qt6::QuickControls2)
  set_target_properties(VitalScope PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/app/Info.plist.in"
    MACOSX_BUNDLE_GUI_IDENTIFIER "local.hackathon.vitalscope"
    MACOSX_BUNDLE_BUNDLE_NAME "VitalScope"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}")
  # Windows: copy the Qt DLLs and QML modules next to the .exe so it can be double-clicked
  if(WIN32)
    get_target_property(_qmake Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qtbin "${_qmake}" DIRECTORY)
    find_program(WINDEPLOYQT windeployqt HINTS "${_qtbin}")
    if(WINDEPLOYQT)
      add_custom_command(TARGET VitalScope POST_BUILD
        COMMAND "${WINDEPLOYQT}" --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/app/qml" --no-translations "$<TARGET_FILE:VitalScope>"
        COMMENT "windeployqt: copying Qt runtime next to VitalScope.exe")
    endif()
  endif()
endif()

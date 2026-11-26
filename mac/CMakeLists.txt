cmake_minimum_required(VERSION 3.21)
project(SoundScope VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(SOUNDSCOPE_BUILD_APP "Build the Qt/QML app (off = C core and tests only)" ON)

# ---------------- C core (portable, no Qt) ----------------
add_library(sccore STATIC
  core/sc_dsp.c core/sc_dsp.h
  core/sc_wav.c core/sc_wav.h
  core/sc_ping.c core/sc_ping.h
  core/sc_audio.c core/sc_audio.h
  core/miniaudio_impl.c)
target_include_directories(sccore PUBLIC core)
set_source_files_properties(core/miniaudio_impl.c PROPERTIES COMPILE_OPTIONS "-w")
if(APPLE)
  target_link_libraries(sccore PUBLIC "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
else()
  find_package(Threads REQUIRED)
  target_link_libraries(sccore PUBLIC m Threads::Threads ${CMAKE_DL_LIBS})
endif()

enable_testing()
add_executable(test_core tests/test_core.c)
target_link_libraries(test_core PRIVATE sccore)
add_test(NAME core COMMAND test_core)

# ---------------- Qt Quick app ----------------
if(SOUNDSCOPE_BUILD_APP)
  find_package(Qt6 6.4 REQUIRED COMPONENTS Quick QuickControls2)
  set(CMAKE_AUTOMOC ON)
  qt_add_executable(SoundScope MACOSX_BUNDLE
    app/main.cpp
    app/analyzer.cpp app/analyzer.h
    app/views.cpp app/views.h)
  qt_add_resources(SoundScope "qml" PREFIX "/" BASE app FILES app/qml/Main.qml)
  target_link_libraries(SoundScope PRIVATE sccore Qt6::Quick Qt6::QuickControls2)
  set_target_properties(SoundScope PROPERTIES
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/app/Info.plist.in"
    MACOSX_BUNDLE_GUI_IDENTIFIER "local.hackathon.soundscope"
    MACOSX_BUNDLE_BUNDLE_NAME "SoundScope"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}")
endif()

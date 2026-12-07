cmake_minimum_required(VERSION 3.21)
project(HeartScope VERSION 0.1.0 LANGUAGES C CXX)

# Heart-rate monitor by ultrasonic echo phase tracking (no wall). Reuses the approach #3 phase
# tracker (../approaches/03-vitals/core) and the shared C core (../mac/core) without changing them.
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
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

# Window app (Qt 6 + QML). Built when Qt 6 is found (macOS: brew install qt, then
# cmake -S . -B build -DCMAKE_PREFIX_PATH="$(brew --prefix qt)").
option(HEART_BUILD_APP "Build the HeartScope Qt/QML app" ON)
if(HEART_BUILD_APP)
  find_package(Qt6 6.4 QUIET COMPONENTS Quick QuickControls2)
  if(NOT Qt6_FOUND)
    message(STATUS "Qt 6 not found: building only the terminal program and tests")
  else()
    set(CMAKE_AUTOMOC ON)
    qt_add_executable(HeartScope WIN32 MACOSX_BUNDLE
      app/main.cpp
      app/heart_bridge.cpp app/heart_bridge.h
      app/heart_views.cpp app/heart_views.h)
    qt_add_resources(HeartScope "qml" PREFIX "/" BASE app FILES app/qml/Main.qml)
    target_link_libraries(HeartScope PRIVATE hbcore Qt6::Quick Qt6::QuickControls2)
    set_target_properties(HeartScope PROPERTIES
      MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/app/Info.plist.in"
      MACOSX_BUNDLE_GUI_IDENTIFIER "local.hackathon.heartscope"
      MACOSX_BUNDLE_BUNDLE_NAME "HeartScope"
      MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
      MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}")
  endif()
endif()

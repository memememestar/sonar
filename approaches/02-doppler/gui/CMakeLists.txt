# DopplerScope: windowed (Qt/QML) front end for approach 2, in the style of SoundScope.
# Builds on its own from this folder; reuses ../src (Doppler DSP) and ../../../mac/core (audio, FFT).
cmake_minimum_required(VERSION 3.21)
project(DopplerScope VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
# portability: M_PI on MSVC, UTF-8 source (the UI uses a few symbols like · and ▲)
add_compile_definitions(_USE_MATH_DEFINES)
if(MSVC)
  add_compile_options(/utf-8)
  # the audio code uses C11 <stdatomic.h>, which MSVC only enables with this flag (VS 2022 17.5+)
  add_compile_options($<$<COMPILE_LANGUAGE:C>:/experimental:c11atomics>)
endif()
set(APPR ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(SC_CORE ${APPR}/../../mac/core)

add_library(dopcore STATIC ${APPR}/src/sc_doppler.c ${SC_CORE}/sc_dsp.c ${SC_CORE}/sc_audio.c ${SC_CORE}/miniaudio_impl.c)
target_include_directories(dopcore PUBLIC ${APPR}/src ${SC_CORE})
set_source_files_properties(${SC_CORE}/miniaudio_impl.c PROPERTIES COMPILE_OPTIONS "-w")
if(APPLE)
  target_link_libraries(dopcore PUBLIC "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
elseif(NOT WIN32)
  find_package(Threads REQUIRED)
  target_link_libraries(dopcore PUBLIC m Threads::Threads ${CMAKE_DL_LIBS})
endif()

find_package(Qt6 6.4 REQUIRED COMPONENTS Quick QuickControls2)
set(CMAKE_AUTOMOC ON)
qt_add_executable(DopplerScope WIN32 MACOSX_BUNDLE main.cpp doppler_bridge.cpp doppler_bridge.h doppler_views.cpp doppler_views.h scope_style.h)
qt_add_resources(DopplerScope "qml" PREFIX "/" FILES qml/Main.qml)
target_link_libraries(DopplerScope PRIVATE dopcore Qt6::Quick Qt6::QuickControls2)
set_target_properties(DopplerScope PROPERTIES
  MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
  MACOSX_BUNDLE_GUI_IDENTIFIER "local.hackathon.dopplerscope"
  MACOSX_BUNDLE_BUNDLE_NAME "DopplerScope"
  MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
  MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}")

# DopplerScope Simple: the judges' view (big direction + speed, plain status, same settings, no graphs).
# Same bridge and detector; only the QML differs.
qt_add_executable(DopplerScopeSimple WIN32 MACOSX_BUNDLE main.cpp doppler_bridge.cpp doppler_bridge.h doppler_views.cpp doppler_views.h scope_style.h)
qt_add_resources(DopplerScopeSimple "qml_simple" PREFIX "/" FILES qml/Simple.qml)
target_compile_definitions(DopplerScopeSimple PRIVATE DOPPLER_QML="qrc:/qml/Simple.qml")
target_link_libraries(DopplerScopeSimple PRIVATE dopcore Qt6::Quick Qt6::QuickControls2)
set_target_properties(DopplerScopeSimple PROPERTIES
  OUTPUT_NAME "DopplerScope Simple"
  MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
  MACOSX_BUNDLE_GUI_IDENTIFIER "local.hackathon.dopplerscope.simple"
  MACOSX_BUNDLE_BUNDLE_NAME "DopplerScope Simple"
  MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
  MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}")

# DopplerScope Switch: both views in one app, a button switches between full and simple (same run, same settings).
qt_add_executable(DopplerScopeSwitch WIN32 MACOSX_BUNDLE main.cpp view_switcher.h doppler_bridge.cpp doppler_bridge.h doppler_views.cpp doppler_views.h scope_style.h)
qt_add_resources(DopplerScopeSwitch "qml_switch" PREFIX "/" FILES qml/Main.qml qml/Simple.qml)
target_compile_definitions(DopplerScopeSwitch PRIVATE DOPPLER_SWITCH)
target_link_libraries(DopplerScopeSwitch PRIVATE dopcore Qt6::Quick Qt6::QuickControls2)
set_target_properties(DopplerScopeSwitch PROPERTIES
  OUTPUT_NAME "DopplerScope Switch"
  MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
  MACOSX_BUNDLE_GUI_IDENTIFIER "local.hackathon.dopplerscope.switch"
  MACOSX_BUNDLE_BUNDLE_NAME "DopplerScope Switch"
  MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
  MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}")

# DopplerScope Dual: full and simple windows open at the same time, one shared detector and settings.
qt_add_executable(DopplerScopeDual WIN32 MACOSX_BUNDLE main.cpp doppler_bridge.cpp doppler_bridge.h doppler_views.cpp doppler_views.h scope_style.h)
qt_add_resources(DopplerScopeDual "qml_dual" PREFIX "/" FILES qml/Main.qml qml/Simple.qml)
target_compile_definitions(DopplerScopeDual PRIVATE DOPPLER_DUAL)
target_link_libraries(DopplerScopeDual PRIVATE dopcore Qt6::Quick Qt6::QuickControls2)
set_target_properties(DopplerScopeDual PROPERTIES
  OUTPUT_NAME "DopplerScope Dual"
  MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
  MACOSX_BUNDLE_GUI_IDENTIFIER "local.hackathon.dopplerscope.dual"
  MACOSX_BUNDLE_BUNDLE_NAME "DopplerScope Dual"
  MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
  MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}")

# Windows: copy the Qt DLLs and QML modules next to the .exe so it can be double-clicked
if(WIN32)
  get_target_property(_qmake Qt6::qmake IMPORTED_LOCATION)
  get_filename_component(_qtbin "${_qmake}" DIRECTORY)
  find_program(WINDEPLOYQT windeployqt HINTS "${_qtbin}")
  if(WINDEPLOYQT)
    add_custom_command(TARGET DopplerScope POST_BUILD
      COMMAND "${WINDEPLOYQT}" --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/qml" --no-translations "$<TARGET_FILE:DopplerScope>"
      COMMENT "windeployqt: copying Qt runtime next to DopplerScope.exe")
  endif()
endif()

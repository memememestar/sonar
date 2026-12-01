# ResonanceScope: windowed (Qt/QML) front end for approach 1, in the style of SoundScope.
# Builds on its own from this folder; reuses ../res_core.c, ../res_audio.c and ../../../mac/core.
cmake_minimum_required(VERSION 3.21)
project(ResonanceScope VERSION 0.1.0 LANGUAGES C CXX)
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

add_library(rescore STATIC ${APPR}/res_core.c ${APPR}/res_audio.c ${SC_CORE}/sc_dsp.c ${SC_CORE}/sc_wav.c ${SC_CORE}/miniaudio_impl.c)
target_include_directories(rescore PUBLIC ${APPR} ${SC_CORE})
set_source_files_properties(${SC_CORE}/miniaudio_impl.c PROPERTIES COMPILE_OPTIONS "-w")
if(APPLE)
  target_link_libraries(rescore PUBLIC "-framework CoreFoundation" "-framework CoreAudio" "-framework AudioToolbox")
elseif(NOT WIN32)
  find_package(Threads REQUIRED)
  target_link_libraries(rescore PUBLIC m Threads::Threads ${CMAKE_DL_LIBS})
endif()

find_package(Qt6 6.4 REQUIRED COMPONENTS Quick QuickControls2)
set(CMAKE_AUTOMOC ON)
qt_add_executable(ResonanceScope WIN32 MACOSX_BUNDLE main.cpp res_bridge.cpp res_bridge.h res_views.cpp res_views.h scope_style.h)
qt_add_resources(ResonanceScope "qml" PREFIX "/" FILES qml/Main.qml)
target_link_libraries(ResonanceScope PRIVATE rescore Qt6::Quick Qt6::QuickControls2)
set_target_properties(ResonanceScope PROPERTIES
  MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
  MACOSX_BUNDLE_GUI_IDENTIFIER "local.hackathon.resonancescope"
  MACOSX_BUNDLE_BUNDLE_NAME "ResonanceScope"
  MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
  MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}")

# Windows: copy the Qt DLLs and QML modules next to the .exe so it can be double-clicked
if(WIN32)
  get_target_property(_qmake Qt6::qmake IMPORTED_LOCATION)
  get_filename_component(_qtbin "${_qmake}" DIRECTORY)
  find_program(WINDEPLOYQT windeployqt HINTS "${_qtbin}")
  if(WINDEPLOYQT)
    add_custom_command(TARGET ResonanceScope POST_BUILD
      COMMAND "${WINDEPLOYQT}" --qmldir "${CMAKE_CURRENT_SOURCE_DIR}/qml" --no-translations "$<TARGET_FILE:ResonanceScope>"
      COMMENT "windeployqt: copying Qt runtime next to ResonanceScope.exe")
  endif()
endif()

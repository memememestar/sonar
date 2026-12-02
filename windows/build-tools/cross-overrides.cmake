# Loaded right after project() when cross-compiling from a Mac (see build-on-mac.sh).
# Qt's prebuilt MinGW kit uses the old msvcrt C runtime, while Homebrew's mingw-w64 uses UCRT.
# Qt's tiny WinMain wrapper (Qt6::EntryPoint) only links against msvcrt, so skip it:
# MinGW then calls the app's normal main() directly, which is all these apps need.
function(_sonar_skip_qt_entrypoint dir)
  get_property(_targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
  foreach(t IN LISTS _targets)
    get_target_property(_type ${t} TYPE)
    if(_type STREQUAL "EXECUTABLE")
      set_target_properties(${t} PROPERTIES QT_NO_ENTRYPOINT ON)
    endif()
  endforeach()
  get_property(_subdirs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
  foreach(d IN LISTS _subdirs)
    _sonar_skip_qt_entrypoint("${d}")
  endforeach()
endfunction()
cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _sonar_skip_qt_entrypoint "${CMAKE_SOURCE_DIR}")

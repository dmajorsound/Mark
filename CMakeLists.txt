cmake_minimum_required(VERSION 3.22)
# macOS: must be set before project(); ignored on other systems. Universal (Apple Silicon + Intel).
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
project(MARK VERSION 0.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---- the core: plain C++, no JUCE (the same code on macOS and Windows) ----
add_library(mark_core STATIC src/core/Analysis.cpp src/core/Preset.cpp src/core/Markers.cpp src/core/Grading.cpp src/core/Moodle.cpp src/core/DolbyE.cpp)
target_include_directories(mark_core PUBLIC src/core)
set_target_properties(mark_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_executable(mark_core_tests tests/core_tests.cpp)
target_link_libraries(mark_core_tests PRIVATE mark_core)
enable_testing()
add_test(NAME core COMMAND mark_core_tests)

# ---- media: FFmpeg (LGPL) for Dolby E and the picture reference ----
# -DFFMPEG_DIR=<prefix with include/ and lib/> (built by tools/ffmpeg_configure.sh). Without it MARK builds,
# but cannot decode Dolby E or show video.
set(FFMPEG_DIR "" CACHE PATH "FFmpeg install prefix (optional)")
add_library(mark_media STATIC src/media/Media.cpp)
target_include_directories(mark_media PUBLIC src/media)
target_link_libraries(mark_media PUBLIC mark_core)
set_target_properties(mark_media PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(FFMPEG_DIR)
  set(_ff "")
  foreach(lib avformat avcodec swscale swresample avutil)
    find_library(FF_${lib} NAMES ${lib} PATHS "${FFMPEG_DIR}/lib" NO_DEFAULT_PATH REQUIRED)
    list(APPEND _ff ${FF_${lib}})
  endforeach()
  target_include_directories(mark_media PRIVATE "${FFMPEG_DIR}/include")
  target_compile_definitions(mark_media PRIVATE MARK_HAS_FFMPEG=1)
  target_link_libraries(mark_media PUBLIC ${_ff})
  if(APPLE)
    target_link_libraries(mark_media PUBLIC "-framework CoreFoundation" "-framework CoreVideo" "-framework CoreMedia" "-framework VideoToolbox" "-framework Security" iconv)
  else()
    find_package(Threads REQUIRED)
    target_link_libraries(mark_media PUBLIC Threads::Threads m atomic)
  endif()
  message(STATUS "MARK: FFmpeg from ${FFMPEG_DIR}")
else()
  message(STATUS "MARK: no FFMPEG_DIR - Dolby E decoding and video are off")
endif()

add_executable(mark_media_tests tests/media_tests.cpp)
target_link_libraries(mark_media_tests PRIVATE mark_media)

option(MARK_CORE_ONLY "Only the core and its tests (no JUCE)" OFF)
if(MARK_CORE_ONLY)
  return()
endif()

# ---- JUCE: -DJUCE_DIR=/path/to/JUCE (default: ../juce next to this folder) ----
set(JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../juce" CACHE PATH "JUCE source folder")
add_subdirectory(${JUCE_DIR} juce EXCLUDE_FROM_ALL)

# fonts (SIL Open Font License, resources/fonts/OFL-*.txt), icon and logos are built in
juce_add_binary_data(MarkData NAMESPACE MarkData HEADER_NAME MarkData.h
  SOURCES resources/fonts/Mulish-400.ttf resources/fonts/Mulish-600.ttf
          resources/fonts/RedHatMono-400.ttf resources/fonts/RedHatMono-500.ttf
          resources/MARK_icon.svg resources/MARK_icon.png resources/dm_logo.png resources/dm_logo_white.png)
set_target_properties(MarkData PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(MARK_APP_SOURCES
  src/app/Theme.cpp src/app/Library.cpp src/app/Player.cpp src/app/Viewer.cpp src/app/Panels.cpp
  src/app/MainComponent.cpp src/app/Export.cpp src/app/Feedback.cpp src/app/GradePanel.cpp src/app/Settings.cpp src/app/Picture.cpp src/app/UpdateCheck.cpp)

# the spell check: the system's checker on the Mac (AppKit), a stub elsewhere for now
if(APPLE)
  list(APPEND MARK_APP_SOURCES src/app/SpellCheck_mac.mm)
else()
  list(APPEND MARK_APP_SOURCES src/app/SpellCheck_other.cpp)
endif()

set(MARK_DEFS
  MARK_VERSION_STRING="${PROJECT_VERSION}"
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1
  JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_APPLICATION_NAME_STRING="MARK" JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}")
if(UNIX AND NOT APPLE)
  # (Linux is only the build check: no ALSA/JACK headers needed, minimal X11)
  list(APPEND MARK_DEFS JUCE_ALSA=0 JUCE_JACK=0 JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0 JUCE_USE_XINPUT=0 JUCE_USE_XRENDER=0 JUCE_USE_XSHM=0)
endif()

set(MARK_MODULES juce::juce_gui_extra juce::juce_audio_utils juce::juce_audio_formats juce::juce_audio_devices juce::juce_dsp)

juce_add_gui_app(MARK
  PRODUCT_NAME "MARK"
  COMPANY_NAME "dmajorsound"
  COMPANY_WEBSITE "https://dmajorsound.com"
  BUNDLE_ID com.dmajorsound.mark
  VERSION ${PROJECT_VERSION}
  ICON_BIG resources/MARK_icon.png
  MICROPHONE_PERMISSION_ENABLED FALSE
  DOCUMENT_EXTENSIONS wav aif aiff flac mp3 m4a
  HARDENED_RUNTIME_ENABLED FALSE)
target_sources(MARK PRIVATE src/app/Main.cpp ${MARK_APP_SOURCES})
target_compile_definitions(MARK PRIVATE ${MARK_DEFS})
target_link_libraries(MARK PRIVATE mark_core mark_media MarkData ${MARK_MODULES}
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
if(APPLE AND FFMPEG_DIR)
  # FFmpeg's libraries travel inside the app (Contents/Frameworks), see .github/workflows/build.yml
  set_property(TARGET MARK APPEND PROPERTY BUILD_RPATH "@executable_path/../Frameworks")
endif()

# the visual check: renders every page into PNG files (runs under a virtual display on Linux)
juce_add_console_app(mark_snapshot PRODUCT_NAME "mark_snapshot")
target_sources(mark_snapshot PRIVATE tests/snapshot.cpp ${MARK_APP_SOURCES})
target_compile_definitions(mark_snapshot PRIVATE ${MARK_DEFS} JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(mark_snapshot PRIVATE mark_core mark_media MarkData ${MARK_MODULES} PUBLIC juce::juce_recommended_config_flags)

# the build's self-test of the update download (tests/update_download.cpp): the same code as in the app
juce_add_console_app(mark_update_test PRODUCT_NAME "mark_update_test")
target_sources(mark_update_test PRIVATE tests/update_download.cpp src/app/UpdateCheck.cpp)
target_compile_definitions(mark_update_test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 MARK_VERSION_STRING="0.0.0")
target_link_libraries(mark_update_test PRIVATE juce::juce_core juce::juce_data_structures PUBLIC juce::juce_recommended_config_flags)

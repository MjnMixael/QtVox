# QtVox - a voice line processor and generator for FreeSpace Open.

cmake_minimum_required(VERSION 3.21)

project(QtVox
    VERSION 0.1.0
    DESCRIPTION "Voice line processor and generator for FreeSpace Open"
    LANGUAGES C CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets)

qt_standard_project_setup()

# qt_standard_project_setup() enables AUTOMOC/AUTOUIC but not AUTORCC; this app
# embeds its icon via a .qrc, so compile resources too.
set(CMAKE_AUTORCC ON)

# Ogg and Vorbis, fetched from Xiph at pinned releases and compiled here. Their own
# CMake scripts are too old for current CMake, so SOURCE_SUBDIR points past them.
include(FetchContent)
FetchContent_Declare(ogg
    GIT_REPOSITORY https://github.com/xiph/ogg.git
    GIT_TAG v1.3.5
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR not-used)
FetchContent_Declare(vorbis
    GIT_REPOSITORY https://github.com/xiph/vorbis.git
    GIT_TAG v1.3.7
    GIT_SHALLOW TRUE
    SOURCE_SUBDIR not-used)
FetchContent_MakeAvailable(ogg vorbis)

# Normally written by Ogg's configure script; Windows and macOS do not use it
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ogg-config/ogg/config_types.h" CONTENT
"#ifndef __CONFIG_TYPES_H__
#define __CONFIG_TYPES_H__
#include <stdint.h>
typedef int16_t ogg_int16_t;
typedef uint16_t ogg_uint16_t;
typedef int32_t ogg_int32_t;
typedef uint32_t ogg_uint32_t;
typedef int64_t ogg_int64_t;
typedef uint64_t ogg_uint64_t;
#endif
")

set(_vorbis_sources
    analysis bitrate block codebook envelope floor0 floor1 info lookup lpc lsp
    mapping0 mdct psy registry res0 sharedbook smallft synthesis vorbisenc
    vorbisfile window)
list(TRANSFORM _vorbis_sources PREPEND "${vorbis_SOURCE_DIR}/lib/")
list(TRANSFORM _vorbis_sources APPEND ".c")

add_library(QtVoxVorbis STATIC
    "${ogg_SOURCE_DIR}/src/bitwise.c"
    "${ogg_SOURCE_DIR}/src/framing.c"
    ${_vorbis_sources})
set_target_properties(QtVoxVorbis PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
target_include_directories(QtVoxVorbis SYSTEM PUBLIC
    "${ogg_SOURCE_DIR}/include"
    "${vorbis_SOURCE_DIR}/include"
    "${CMAKE_CURRENT_BINARY_DIR}/ogg-config")
target_include_directories(QtVoxVorbis PRIVATE "${vorbis_SOURCE_DIR}/lib")
if(MSVC)
    target_compile_options(QtVoxVorbis PRIVATE /W0)
    target_compile_definitions(QtVoxVorbis PRIVATE _CRT_SECURE_NO_WARNINGS _USE_MATH_DEFINES)
else()
    target_compile_options(QtVoxVorbis PRIVATE -w)
    target_link_libraries(QtVoxVorbis PUBLIC m)
endif()

# Audio processing, with no widgets, shared by the app and the check tool.
qt_add_library(QtVoxAudio STATIC
    QtVox/Audio/AudioBuffer.h
    QtVox/Audio/AudioFile.cpp
    QtVox/Audio/AudioFile.h
    QtVox/Audio/Dsp.cpp
    QtVox/Audio/Dsp.h
    QtVox/Audio/Preset.cpp
    QtVox/Audio/Preset.h
    QtVox/Dependencies/dr_libs/dr_libs.cpp
)
qt_add_resources(QtVoxAudio "clips"
    PREFIX "/"
    BASE QtVox
    FILES
        QtVox/Clips/MsgIntro.wav
        QtVox/Clips/MsgOutro.wav
)
target_compile_features(QtVoxAudio PUBLIC cxx_std_17)
target_include_directories(QtVoxAudio PUBLIC QtVox)
target_link_libraries(QtVoxAudio PUBLIC Qt6::Core PRIVATE QtVoxVorbis)

# Compares processed raw takes with finished lines. Not shipped.
option(QTVOX_BUILD_CHECK "Build the QtVoxCheck developer tool" ON)
if(QTVOX_BUILD_CHECK)
    qt_add_executable(QtVoxCheck QtVoxCheck/main.cpp)
    set_target_properties(QtVoxCheck PROPERTIES WIN32_EXECUTABLE OFF)
    target_link_libraries(QtVoxCheck PRIVATE QtVoxAudio)
endif()

qt_add_executable(QtVox WIN32
    QtVox/main.cpp
    QtVox/Theme.cpp
    QtVox/Theme.h
    QtVox/Windows/MainWindow.cpp
    QtVox/Windows/OptionsDialog.cpp
    # Q_OBJECT headers (AUTOMOC)
    QtVox/Windows/MainWindow.h
    QtVox/Windows/OptionsDialog.h
    # Designer forms (AUTOUIC)
    QtVox/Forms/MainWindow.ui
    QtVox/Forms/OptionsDialog.ui
    # Embedded resources (AUTORCC) - app/window icon
    QtVox/Resources.qrc
)

target_compile_features(QtVox PRIVATE cxx_std_17)
target_compile_definitions(QtVox PRIVATE QTVOX_VERSION="${PROJECT_VERSION}")

# Sources include each other by path relative to QtVox/.
target_include_directories(QtVox PRIVATE QtVox)

# The .ui files live in Forms/, but the headers that include ui_*.h are in Windows/.
set_target_properties(QtVox PROPERTIES
    AUTOUIC_SEARCH_PATHS "${CMAKE_CURRENT_SOURCE_DIR}/QtVox/Forms")

target_link_libraries(QtVox PRIVATE
    QtVoxAudio
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
)

if(MSVC)
    target_compile_definitions(QtVox PRIVATE _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
endif()

# Windows application icon (embedded in the .exe via the resource compiler).
if(WIN32)
    target_sources(QtVox PRIVATE QtVox/app_icon.rc)
endif()

# F5 in the generated VS solution launches the app, not the ALL_BUILD target.
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT QtVox)

# Developer convenience: deploy the Qt runtime next to the exe (F5 in VS).
if(WIN32)
    get_target_property(_qmake_exe Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qt_bin_dir "${_qmake_exe}" DIRECTORY)
    find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${_qt_bin_dir}")
    if(WINDEPLOYQT_EXECUTABLE)
        add_custom_command(TARGET QtVox POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}" --no-translations "$<TARGET_FILE:QtVox>"
            COMMENT "Deploying Qt runtime with windeployqt"
            VERBATIM)
    endif()
endif()

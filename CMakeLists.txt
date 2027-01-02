# QtVox - a voice line processor and generator for FreeSpace Open.

cmake_minimum_required(VERSION 3.21)

project(QtVox
    VERSION 0.1.0
    DESCRIPTION "Voice line processor and generator for FreeSpace Open"
    LANGUAGES C CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Multimedia Concurrent Network)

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

# Audio processing and projects, with no widgets, shared by the app and the developer tools.
qt_add_library(QtVoxCore STATIC
    QtVox/Audio/AudioBuffer.h
    QtVox/Audio/AudioFile.cpp
    QtVox/Audio/AudioFile.h
    QtVox/Audio/Dsp.cpp
    QtVox/Audio/Dsp.h
    QtVox/Audio/Preset.cpp
    QtVox/Audio/Preset.h
    QtVox/Alien/AutoPlace.cpp
    QtVox/Alien/AutoPlace.h
    QtVox/Alien/SnippetPack.cpp
    QtVox/Alien/SnippetPack.h
    QtVox/Project/LineExport.cpp
    QtVox/Project/LineExport.h
    QtVox/Project/LineRender.cpp
    QtVox/Project/LineRender.h
    QtVox/Project/Project.cpp
    QtVox/Project/Project.h
    QtVox/Speech/LineSpeech.cpp
    QtVox/Speech/LineSpeech.h
    QtVox/Speech/PiperEngine.cpp
    QtVox/Speech/PiperEngine.h
    QtVox/Speech/SpeechEngine.h
    QtVox/Speech/SpeechSettings.cpp
    QtVox/Speech/SpeechSettings.h
    QtVox/Speech/SpokenText.cpp
    QtVox/Speech/SpokenText.h
    QtVox/Speech/VoiceLibrary.cpp
    QtVox/Speech/VoiceLibrary.h
    QtVox/Dependencies/piper/piper.h
    QtVox/Project/SoundBundle.cpp
    QtVox/Project/SoundBundle.h
    QtVox/Project/SoundLibrary.cpp
    QtVox/Project/SoundLibrary.h
    QtVox/Project/SoundSetup.cpp
    QtVox/Project/SoundSetup.h
    QtVox/Script/ScriptFile.cpp
    QtVox/Script/ScriptFile.h
    QtVox/Script/ScriptImport.cpp
    QtVox/Script/ScriptImport.h
    QtVox/Dependencies/dr_libs/dr_libs.cpp
)
qt_add_resources(QtVoxCore "clips"
    PREFIX "/"
    BASE QtVox
    FILES
        QtVox/Clips/MsgIntro.wav
        QtVox/Clips/MsgOutro.wav
        QtVox/Voices/recommended.json
)
file(GLOB QTVOX_SNIPPETS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/QtVox/Snippets/Vasudan/*.wav")
qt_add_resources(QtVoxCore "snippets"
    PREFIX "/"
    BASE QtVox
    FILES ${QTVOX_SNIPPETS}
)
target_compile_features(QtVoxCore PUBLIC cxx_std_17)
# Sources include each other by path relative to QtVox/.
target_include_directories(QtVoxCore PUBLIC QtVox)
target_link_libraries(QtVoxCore PUBLIC Qt6::Core PRIVATE QtVoxVorbis)

# Not shipped. QtVoxCheck compares processed raw takes with finished lines; QtVoxTests
# covers projects, export, and the window.
option(QTVOX_BUILD_TOOLS "Build the developer tools" ON)
if(QTVOX_BUILD_TOOLS)
    qt_add_executable(QtVoxCheck QtVoxCheck/main.cpp $<$<BOOL:${WIN32}>:QtVox/QtVox.manifest>)
    set_target_properties(QtVoxCheck PROPERTIES WIN32_EXECUTABLE OFF)
    target_link_libraries(QtVoxCheck PRIVATE QtVoxCore)
endif()

# Everything with a user interface, shared by the app and its tests.
qt_add_library(QtVoxGui STATIC
    QtVox/Theme.cpp
    QtVox/Theme.h
    QtVox/Models/ImportModel.cpp
    QtVox/Models/LineListModel.cpp
    QtVox/Widgets/ChoiceDelegate.cpp
    QtVox/Widgets/SnippetEditor.cpp
    QtVox/Widgets/StageEditor.cpp
    QtVox/Widgets/TimelineView.cpp
    QtVox/Widgets/VoiceSettingsWidget.cpp
    QtVox/Widgets/WaveformView.cpp
    QtVox/Windows/ImportDialog.cpp
    QtVox/Windows/MainWindow.cpp
    QtVox/Windows/OptionsDialog.cpp
    QtVox/Windows/PresetsDialog.cpp
    QtVox/Windows/ProjectSettingsDialog.cpp
    QtVox/Windows/SpeciesDialog.cpp
    QtVox/Windows/SpeechSettingsDialog.cpp
    QtVox/Windows/SpokenTextDialog.cpp
    QtVox/Windows/VoicesDialog.cpp
    # Q_OBJECT headers (AUTOMOC)
    QtVox/Models/ImportModel.h
    QtVox/Models/LineListModel.h
    QtVox/Widgets/ChoiceDelegate.h
    QtVox/Widgets/SnippetEditor.h
    QtVox/Widgets/StageEditor.h
    QtVox/Widgets/TimelineView.h
    QtVox/Widgets/VoiceSettingsWidget.h
    QtVox/Widgets/WaveformView.h
    QtVox/Windows/ImportDialog.h
    QtVox/Windows/MainWindow.h
    QtVox/Windows/OptionsDialog.h
    QtVox/Windows/PresetsDialog.h
    QtVox/Windows/ProjectSettingsDialog.h
    QtVox/Windows/SpeciesDialog.h
    QtVox/Windows/SpeechSettingsDialog.h
    QtVox/Windows/SpokenTextDialog.h
    QtVox/Windows/VoicesDialog.h
    # Designer forms (AUTOUIC)
    QtVox/Forms/ImportDialog.ui
    QtVox/Forms/MainWindow.ui
    QtVox/Forms/OptionsDialog.ui
    QtVox/Forms/ProjectSettingsDialog.ui
    QtVox/Forms/PresetsDialog.ui
    QtVox/Forms/SnippetEditor.ui
    QtVox/Forms/SpeciesDialog.ui
    QtVox/Forms/StageEditor.ui
    QtVox/Forms/SpeechSettingsDialog.ui
    QtVox/Forms/SpokenTextDialog.ui
    QtVox/Forms/VoiceSettingsWidget.ui
    QtVox/Forms/VoicesDialog.ui
)
# The .ui files live in Forms/, but the headers that include ui_*.h are in Windows/.
set_target_properties(QtVoxGui PROPERTIES
    AUTOUIC_SEARCH_PATHS "${CMAKE_CURRENT_SOURCE_DIR}/QtVox/Forms")
target_link_libraries(QtVoxGui PUBLIC
    QtVoxCore
    Qt6::Gui
    Qt6::Widgets
    Qt6::Multimedia
    Qt6::Concurrent
    Qt6::Network
)

if(QTVOX_BUILD_TOOLS)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
    enable_testing()
    qt_add_executable(QtVoxTests QtVoxTests/main.cpp $<$<BOOL:${WIN32}>:QtVox/QtVox.manifest>)
    set_target_properties(QtVoxTests PROPERTIES WIN32_EXECUTABLE OFF)
    target_link_libraries(QtVoxTests PRIVATE QtVoxGui Qt6::Test)
    add_test(NAME QtVoxTests COMMAND QtVoxTests)
endif()

qt_add_executable(QtVox WIN32
    QtVox/main.cpp
    # Embedded resources (AUTORCC) - app/window icon
    QtVox/Resources.qrc
)

# Releases take it from their tag.
set(QTVOX_VERSION "${PROJECT_VERSION}" CACHE STRING "Version shown in the app")
target_compile_definitions(QtVox PRIVATE QTVOX_VERSION="${QTVOX_VERSION}")

target_link_libraries(QtVox PRIVATE QtVoxGui)

if(MSVC)
    target_compile_definitions(QtVox PRIVATE _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
endif()

# Windows application icon (embedded in the .exe via the resource compiler).
if(WIN32)
    target_sources(QtVox PRIVATE QtVox/app_icon.rc QtVox/QtVox.manifest)
endif()

# F5 in the generated VS solution launches the app, not the ALL_BUILD target.
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT QtVox)

# Piper, which reads text aloud. QtVox loads it from a "piper" folder next to the program
# when it is first needed, so this can be turned off. Its own script expects to be the top
# level project, and it also downloads eSpeak NG, Open JTalk, and ONNX Runtime.
option(QTVOX_PIPER "Build Piper for text-to-speech (large download)" ON)
if(QTVOX_PIPER)
    include(ExternalProject)
    set(_piper_install "${CMAKE_BINARY_DIR}/piper-build/install")
    ExternalProject_Add(QtVoxPiper
        GIT_REPOSITORY https://github.com/OHF-Voice/piper1-gpl.git
        GIT_TAG v1.9.2
        GIT_SHALLOW TRUE
        PREFIX "${CMAKE_BINARY_DIR}/piper-build"
        SOURCE_SUBDIR libpiper
        # Release always: a debug build is slow, and needs nothing from QtVox
        CMAKE_ARGS -DCMAKE_BUILD_TYPE=Release "-DCMAKE_INSTALL_PREFIX=${_piper_install}" "-DCMAKE_INSTALL_RPATH=$ORIGIN"
        BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --config Release
        INSTALL_COMMAND ${CMAKE_COMMAND} --install <BINARY_DIR> --config Release
        UPDATE_DISCONNECTED TRUE)
    add_dependencies(QtVox QtVoxPiper)
    if(WIN32)
        set(_piper_files "${_piper_install}/bin/piper.dll" "${_piper_install}/bin/onnxruntime.dll")
    else()
        set(_piper_files "${_piper_install}/lib/libpiper.so" "${_piper_install}/lib/libonnxruntime.so.1")
    endif()
    add_custom_command(TARGET QtVox POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:QtVox>/piper"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_piper_files} "$<TARGET_FILE_DIR:QtVox>/piper"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${_piper_install}/share/espeak-ng-data" "$<TARGET_FILE_DIR:QtVox>/piper/espeak-ng-data"
        COMMENT "Copying Piper"
        VERBATIM)
endif()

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

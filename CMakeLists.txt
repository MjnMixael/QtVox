# QtVox - a voice line processor and generator for FreeSpace Open.

cmake_minimum_required(VERSION 3.21)

project(QtVox
    VERSION 0.1.0
    DESCRIPTION "Voice line processor and generator for FreeSpace Open"
    LANGUAGES CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets)

qt_standard_project_setup()

# qt_standard_project_setup() enables AUTOMOC/AUTOUIC but not AUTORCC; this app
# embeds its icon via a .qrc, so compile resources too.
set(CMAKE_AUTORCC ON)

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

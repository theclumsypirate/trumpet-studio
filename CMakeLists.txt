cmake_minimum_required(VERSION 3.16)
project(trumpet-studio LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets)
find_path(PORTAUDIO_INCLUDE_DIR portaudio.h)
find_library(PORTAUDIO_LIBRARY NAMES portaudio)
if(NOT PORTAUDIO_INCLUDE_DIR OR NOT PORTAUDIO_LIBRARY)
    message(FATAL_ERROR "PortAudio development files not found")
endif()

add_executable(trumpet-studio
    src/main.cpp
    src/mainwindow.cpp
    src/mainwindow.h
    src/glview.cpp
    src/glview.h
    src/audio.cpp
    src/audio.h
    src/midiplayer.cpp
    src/midiplayer.h
    src/settingsdialog.cpp
    src/settingsdialog.h
    src/backgroundeditor.cpp
    src/backgroundeditor.h
    src/sheetmusiceditor.cpp
    src/sheetmusiceditor.h
    src/pianokeyboard.cpp
    src/pianokeyboard.h
    src/videoexport.cpp
    src/videoexport.h
    src/sheetmusic.cpp
    src/sheetmusic.h
    src/gminstruments.h
    src/fingering.h
    src/fluent/fluent.cpp
    src/fluent/fluent.h
)
target_include_directories(trumpet-studio PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR} ${PORTAUDIO_INCLUDE_DIR}
)
target_compile_definitions(trumpet-studio PRIVATE
    ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets"
    SF2_PATH="${CMAKE_CURRENT_SOURCE_DIR}/trumpet_collection.sf2"
)
target_link_libraries(trumpet-studio PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets
    ${PORTAUDIO_LIBRARY}
)

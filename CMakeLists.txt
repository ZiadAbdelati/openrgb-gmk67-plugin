cmake_minimum_required(VERSION 3.21)
project(OpenRGBGMK67Plugin VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(OPENRGB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/OpenRGB" CACHE PATH "Path to OpenRGB source tree (headers)")

execute_process(
    COMMAND git rev-parse --short HEAD
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE GMK67_GIT_COMMIT
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)
find_package(Threads REQUIRED)

add_library(OpenRGBGMK67Plugin SHARED
    src/GMK67Plugin.h
    src/GMK67Plugin.cpp
    src/GMK67Plugin.json
    src/GMK67Device.h
    src/GMK67Device.cpp
    resources.qrc
    ${OPENRGB_DIR}/OpenRGBPluginInterface.h
)

target_compile_definitions(OpenRGBGMK67Plugin PRIVATE
    GMK67_PLUGIN_VERSION="${PROJECT_VERSION}"
    GMK67_PLUGIN_COMMIT="${GMK67_GIT_COMMIT}"
)

target_include_directories(OpenRGBGMK67Plugin PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${OPENRGB_DIR}
    ${OPENRGB_DIR}/RGBController
    ${OPENRGB_DIR}/dependencies/json
)

target_link_libraries(OpenRGBGMK67Plugin PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Threads::Threads
)

set_target_properties(OpenRGBGMK67Plugin PROPERTIES
    PREFIX "lib"
    OUTPUT_NAME "OpenRGBGMK67Plugin"
)

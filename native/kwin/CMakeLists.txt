cmake_minimum_required(VERSION 3.20)
project(Gikey LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_AUTOMOC ON)
find_package(ECM REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
find_package(KWin REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Core DBus Qml Widgets Quick)
find_path(KDECORATION_INCLUDE_DIR kdecoration3/decoration.h PATH_SUFFIXES KDecoration3 REQUIRED)
find_library(KDECORATION_LIBRARY NAMES kdecorations3 libkdecorations3.so.6 REQUIRED)
find_library(XKBCOMMON_LIBRARY NAMES xkbcommon REQUIRED)
add_library(gikey-kwin MODULE hints.cpp ../../src/platform/web_input_session.cpp)
target_include_directories(gikey-kwin PRIVATE ${KDECORATION_INCLUDE_DIR} ../../src)
# A missing symbol here terminates the compositor when lazy binding resolves it.
# Reject such modules at build time rather than discovering it inside KWin.
target_link_options(gikey-kwin PRIVATE "LINKER:-z,defs")
# KWin keeps QML plugin libraries mapped across app restarts. Hide internal
# symbols so a new hashed module cannot bind to an older adapter implementation.
set_target_properties(gikey-kwin PROPERTIES OUTPUT_NAME gikey CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
target_link_libraries(gikey-kwin PRIVATE KWin::kwin Qt6::DBus Qt6::Qml ${KDECORATION_LIBRARY} ${XKBCOMMON_LIBRARY})

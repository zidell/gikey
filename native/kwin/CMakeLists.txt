cmake_minimum_required(VERSION 3.20)
project(Gikey LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_AUTOMOC ON)
find_package(ECM REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
find_package(KWin REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Core DBus Qml Widgets Quick)
add_library(gikey-kwin MODULE hints.cpp)
# KWin keeps QML plugin libraries mapped across app restarts. Hide internal
# symbols so a new hashed module cannot bind to an older adapter implementation.
set_target_properties(gikey-kwin PROPERTIES OUTPUT_NAME gikey CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
target_link_libraries(gikey-kwin PRIVATE KWin::kwin Qt6::DBus Qt6::Qml)

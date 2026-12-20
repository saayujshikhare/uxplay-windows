cmake_minimum_required(VERSION 3.16)
project(AirPlayGUI VERSION 2.1.0.1736 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 COMPONENTS Core Network Widgets REQUIRED)

# build uxplay as a static library
add_subdirectory(libuxplay)

# the WIN32 flag here tells Windows this is a GUI app, not a Console app
add_executable(uxplay-windows WIN32
    src/main.cpp
    src/mainwindow.cpp
    src/airplayworker.cpp
    src/sessionlog.cpp
    src/logviewer.cpp
    src/mdns_responder.cpp
    src/updatechecker.cpp
    src/theme.cpp
    src/neumorphic.cpp
    src/spotifyclient.cpp
    src/dacpclient.cpp
    src/airplaymonitor.cpp
    src/artworkloader.cpp
    src/audiodevices.cpp
    src/dashboardpage.cpp
    src/settingspage.cpp
    src/resources.rc
    src/resources.qrc
)

target_link_libraries(uxplay-windows PRIVATE
    Qt6::Core
    Qt6::Network
    Qt6::Widgets
    uxplay
)

if(WIN32)
    target_link_libraries(uxplay-windows PRIVATE ole32 oleaut32)
endif()

target_compile_definitions(uxplay-windows PRIVATE
    UXPLAY_WINDOWS_VERSION="${PROJECT_VERSION}"
)

target_include_directories(uxplay-windows PRIVATE
    ${CMAKE_SOURCE_DIR}/libuxplay
)

# Console UxPlay engine, included in release bundles for debugging purposes.
add_executable(uxplay-console src/uxplay_main.cpp)
set_target_properties(uxplay-console PROPERTIES OUTPUT_NAME "uxplay")
target_link_libraries(uxplay-console PRIVATE uxplay)
target_include_directories(uxplay-console PRIVATE
    ${CMAKE_SOURCE_DIR}/libuxplay
)

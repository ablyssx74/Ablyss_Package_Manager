# The Linux build. (Haiku gets a Makefile of its own with its window.)
cmake_minimum_required(VERSION 3.20)
project(lhpm LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(CURL 7.85 REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)
include(GNUInstallDirs)

add_executable(lhpm
    src/core/json.cpp
    src/core/version.cpp
    src/core/platform.cpp
    src/core/net.cpp
    src/core/manager.cpp
    src/linux/main.cpp)
target_include_directories(lhpm PRIVATE src/core)
target_compile_options(lhpm PRIVATE -Wall -Wextra)
target_compile_definitions(lhpm PRIVATE LHPM_DATA_DIR="${CMAKE_INSTALL_FULL_DATADIR}/lhpm")
target_link_libraries(lhpm PRIVATE Qt6::Widgets CURL::libcurl OpenSSL::Crypto Threads::Threads)

# beside the program too, so that it runs from the build folder
configure_file(catalog.json ${CMAKE_CURRENT_BINARY_DIR}/catalog.json COPYONLY)
configure_file(art/lhpm.svg ${CMAKE_CURRENT_BINARY_DIR}/lhpm.svg COPYONLY)

install(TARGETS lhpm DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES catalog.json DESTINATION ${CMAKE_INSTALL_DATADIR}/lhpm)
install(FILES linux/lhpm.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES art/lhpm.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

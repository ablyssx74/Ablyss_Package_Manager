# The Linux build. (Haiku gets a Makefile of its own with its window.)
cmake_minimum_required(VERSION 3.20)
project(ablyss_package_manager LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(CURL 7.85 REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)
include(GNUInstallDirs)

add_executable(ablyss_package_manager
    src/core/json.cpp
    src/core/version.cpp
    src/core/platform.cpp
    src/core/net.cpp
    src/core/manager.cpp
    src/linux/main.cpp)
target_include_directories(ablyss_package_manager PRIVATE src/core)
target_compile_options(ablyss_package_manager PRIVATE -Wall -Wextra)
target_compile_definitions(ablyss_package_manager PRIVATE ABLYSS_PACKAGE_MANAGER_DATA_DIR="${CMAKE_INSTALL_FULL_DATADIR}/ablyss_package_manager")
target_link_libraries(ablyss_package_manager PRIVATE Qt6::Widgets CURL::libcurl OpenSSL::Crypto Threads::Threads)

# beside the program too, so that it runs from the build folder
configure_file(catalog.json ${CMAKE_CURRENT_BINARY_DIR}/catalog.json COPYONLY)
configure_file(art/ablyss_package_manager.svg ${CMAKE_CURRENT_BINARY_DIR}/ablyss_package_manager.svg COPYONLY)

install(TARGETS ablyss_package_manager DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES catalog.json DESTINATION ${CMAKE_INSTALL_DATADIR}/ablyss_package_manager)
install(FILES linux/ablyss_package_manager.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES art/ablyss_package_manager.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

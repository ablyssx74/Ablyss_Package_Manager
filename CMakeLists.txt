# The Linux build. (Haiku gets a Makefile of its own with its window.)
cmake_minimum_required(VERSION 3.20)
project(ablyss-package-manager LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(CURL 7.85 REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(Threads REQUIRED)
include(GNUInstallDirs)

add_executable(ablyss-package-manager
    src/core/json.cpp
    src/core/version.cpp
    src/core/platform.cpp
    src/core/net.cpp
    src/core/manager.cpp
    src/linux/main.cpp)
target_include_directories(ablyss-package-manager PRIVATE src/core)
target_compile_options(ablyss-package-manager PRIVATE -Wall -Wextra)
target_compile_definitions(ablyss-package-manager PRIVATE LHPM_DATA_DIR="${CMAKE_INSTALL_FULL_DATADIR}/ablyss-package-manager")
target_link_libraries(ablyss-package-manager PRIVATE Qt6::Widgets CURL::libcurl OpenSSL::Crypto Threads::Threads)

# beside the program too, so that it runs from the build folder
configure_file(catalog.json ${CMAKE_CURRENT_BINARY_DIR}/catalog.json COPYONLY)
configure_file(art/ablyss-package-manager.svg ${CMAKE_CURRENT_BINARY_DIR}/ablyss-package-manager.svg COPYONLY)

install(TARGETS ablyss-package-manager DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES catalog.json DESTINATION ${CMAKE_INSTALL_DATADIR}/ablyss-package-manager)
install(FILES linux/ablyss-package-manager.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES art/ablyss-package-manager.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

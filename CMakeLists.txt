cmake_minimum_required(VERSION 3.21)
project(filmdial LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test)
# libudev tells us when the camera is plugged in or changes USB mode.
find_package(PkgConfig REQUIRED)
pkg_check_modules(UDEV REQUIRED IMPORTED_TARGET libudev)
# libusb carries PTP: the X-S10 serves its card and its settings over it.
pkg_check_modules(USB REQUIRED IMPORTED_TARGET libusb-1.0)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB filmdial_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM filmdial_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(filmdial_core STATIC ${filmdial_sources})
target_include_directories(filmdial_core PUBLIC src)
target_link_libraries(filmdial_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus PkgConfig::UDEV PkgConfig::USB)
target_compile_options(filmdial_core PUBLIC -Wall -Wextra)

# Main.qml goes in as bytecode, still at qrc:/Main.qml. From source, the first
# start after each update spends 140 ms compiling it. Compiling it on to C++ as
# well made no start faster, and the program three times the size.
set_source_files_properties(src/Main.qml PROPERTIES QT_RESOURCE_ALIAS Main.qml)
function(filmdial_add_window target)
  qt_add_qml_module(${target} URI ${target}_window RESOURCE_PREFIX / NO_RESOURCE_TARGET_PATH
    OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${target}_window QML_FILES src/Main.qml)
  set_target_properties(${target} PROPERTIES QT_QMLCACHEGEN_ARGUMENTS --only-bytecode)
endfunction()

add_executable(filmdial src/main.cpp src/resources.qrc)
target_link_libraries(filmdial PRIVATE filmdial_core)
filmdial_add_window(filmdial)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(filmdial_tests tests/filmdial_tests.cpp src/resources.qrc)
target_link_libraries(filmdial_tests PRIVATE filmdial_core Qt6::Test)
filmdial_add_window(filmdial_tests)
add_test(NAME filmdial_tests COMMAND filmdial_tests)
set_tests_properties(filmdial_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS filmdial RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/filmdial.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/filmdial.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE LICENSE.recipes DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/filmdial)
# The font compiled into the app has a license of its own (OFL).
install(FILES share/departure_mono/LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/filmdial RENAME LICENSE.departure_mono)

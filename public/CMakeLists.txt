cmake_minimum_required(VERSION 3.25)
project(GDMacrosPublic VERSION 0.1.7 LANGUAGES CXX)

if(NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Set GEODE_SDK to the Geode 6.1.0 SDK directory.")
endif()
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(GEODE_DONT_INSTALL_MODS ON)
add_subdirectory("$ENV{GEODE_SDK}" ${CMAKE_CURRENT_BINARY_DIR}/geode)

add_library(${PROJECT_NAME} SHARED src/Catalog.cpp src/Public.cpp src/ReplayFiles.cpp src/UpdateCore.cpp src/Updater.cpp)
setup_geode_mod(${PROJECT_NAME})
target_link_libraries(${PROJECT_NAME} shell32 bcrypt)

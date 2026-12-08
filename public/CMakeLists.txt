cmake_minimum_required(VERSION 3.25)
project(GDMacrosPublic VERSION 0.1.13 LANGUAGES CXX)

if(NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Set GEODE_SDK to the Geode 6.1.0 SDK directory.")
endif()
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(GEODE_DONT_INSTALL_MODS ON)
add_subdirectory("$ENV{GEODE_SDK}" ${CMAKE_CURRENT_BINARY_DIR}/geode)

add_library(${PROJECT_NAME} SHARED src/Catalog.cpp src/Public.cpp src/ReplayFiles.cpp src/UpdateCore.cpp src/Updater.cpp src/Upload.cpp src/UploadCredential.cpp)
setup_geode_mod(${PROJECT_NAME})
if(WIN32)
    target_link_libraries(${PROJECT_NAME} shell32 bcrypt crypt32)
elseif(ANDROID OR CMAKE_SYSTEM_NAME STREQUAL "iOS")
    target_sources(${PROJECT_NAME} PRIVATE src/UpdateMobile.cpp)
    target_include_directories(${PROJECT_NAME} PRIVATE src)
    if(ANDROID)
        target_sources(${PROJECT_NAME} PRIVATE src/android/UpdateCrypto.cpp)
    else()
        target_sources(${PROJECT_NAME} PRIVATE src/ios/UpdateCrypto.cpp)
        target_link_libraries(${PROJECT_NAME} "-framework Security")
        set_target_properties(${PROJECT_NAME} PROPERTIES
            NO_SONAME TRUE
            BUILD_WITH_INSTALL_RPATH TRUE
            INSTALL_RPATH "@loader_path"
        )
        target_link_options(${PROJECT_NAME} PRIVATE
            "LINKER:-install_name,@rpath/$<TARGET_FILE_NAME:${PROJECT_NAME}>"
            "LINKER:-adhoc_codesign"
        )
    endif()
endif()

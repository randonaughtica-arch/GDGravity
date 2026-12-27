cmake_minimum_required(VERSION 3.21)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if ("${CMAKE_SYSTEM_NAME}" STREQUAL "iOS" OR IOS)
    set(CMAKE_OSX_ARCHITECTURES "arm64")
else()
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64")
endif()
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

project(GDGravity VERSION 1.0.0)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS src/*.cpp)
add_library(${PROJECT_NAME} SHARED ${SOURCES})

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Unable to find Geode SDK! Please define GEODE_SDK environment variable to point to Geode")
else()
    message(STATUS "Found Geode: $ENV{GEODE_SDK}")
endif()

add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)

# Box2D (MIT). Its own CMakeLists is too old for current CMake, so only the sources are used.
CPMAddPackage(NAME box2d GITHUB_REPOSITORY erincatto/box2d GIT_TAG v2.4.1 DOWNLOAD_ONLY YES)
file(GLOB_RECURSE BOX2D_SOURCES ${box2d_SOURCE_DIR}/src/*.cpp)
add_library(gravity_box2d STATIC ${BOX2D_SOURCES})
target_include_directories(gravity_box2d SYSTEM PUBLIC ${box2d_SOURCE_DIR}/include PRIVATE ${box2d_SOURCE_DIR}/src)
set_target_properties(gravity_box2d PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(${PROJECT_NAME} gravity_box2d)

setup_geode_mod(${PROJECT_NAME})

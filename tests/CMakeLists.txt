# Builds the physics core on its own, no Geode or Geometry Dash needed:
#   cmake -S tests -B build-tests && cmake --build build-tests && ctest --test-dir build-tests
cmake_minimum_required(VERSION 3.21)
project(GDGravityTests CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if (NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

include(FetchContent)
FetchContent_Declare(box2d GIT_REPOSITORY https://github.com/erincatto/box2d GIT_TAG v2.4.1 GIT_SHALLOW ON SOURCE_SUBDIR none)
FetchContent_MakeAvailable(box2d)
file(GLOB_RECURSE BOX2D_SOURCES ${box2d_SOURCE_DIR}/src/*.cpp)
file(GLOB CORE_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/../src/core/*.cpp)

add_library(core STATIC ${CORE_SOURCES} ${BOX2D_SOURCES})
target_include_directories(core PUBLIC ../src/core ${box2d_SOURCE_DIR}/include PRIVATE ${box2d_SOURCE_DIR}/src)

add_executable(tests tests.cpp)
target_link_libraries(tests core)
add_executable(demo demo.cpp)
target_link_libraries(demo core)

enable_testing()
add_test(NAME tests COMMAND tests)

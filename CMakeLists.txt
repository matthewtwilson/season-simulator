cmake_minimum_required(VERSION 3.16)
project(season-simulator LANGUAGES CXX)

# Set C++ standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Testing support
include(CTest)

# Add the libraries
add_subdirectory(libs)

# Add the projects
add_subdirectory(projects/base)
add_subdirectory(projects/nfl)
add_subdirectory(projects/clubsoccer)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

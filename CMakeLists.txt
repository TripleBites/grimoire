cmake_minimum_required(VERSION 3.20)
project(grimoire VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(GRIMOIRE_BUILD_EXAMPLES "Build examples" ON)

add_subdirectory(src)

if(GRIMOIRE_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
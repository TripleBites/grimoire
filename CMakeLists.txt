cmake_minimum_required(VERSION 3.20)
project(grimoire VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(GRIM_BUILD_TESTS "Build grimoire unit tests" ON)
option(GRIM_BUILD_EXAMPLES "Build grimoire examples" ON)
option(GRIM_SANITIZE "Build with AddressSanitizer + UBSan" OFF)
option(GRIM_NATIVE "Optimize for the build machine (-march=native)" OFF)

# ---------------------------------------------------------------- warnings / flags
add_library(grimoire_flags INTERFACE)
if(MSVC)
  target_compile_options(grimoire_flags INTERFACE /W4 /permissive-)
else()
  target_compile_options(grimoire_flags INTERFACE -Wall -Wextra -Wpedantic -Wshadow)
  if(GRIM_NATIVE)
    target_compile_options(grimoire_flags INTERFACE -march=native)
  endif()
  if(GRIM_SANITIZE)
    target_compile_options(grimoire_flags INTERFACE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(grimoire_flags INTERFACE -fsanitize=address,undefined)
  endif()
endif()

# ---------------------------------------------------------------- library
add_library(grimoire
  src/ops/matmul.cpp
  src/ops/quantize.cpp
)
add_library(grimoire::grimoire ALIAS grimoire)
target_include_directories(grimoire PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(grimoire PUBLIC cxx_std_20)
target_link_libraries(grimoire PRIVATE grimoire_flags)

# ---------------------------------------------------------------- tests
if(GRIM_BUILD_TESTS)
  enable_testing()
  add_executable(grimoire_tests
    tests/main.cpp
    tests/test_core.cpp
    tests/test_tensor_dense.cpp
    tests/test_tensor_packed.cpp
    tests/test_quantize.cpp
    tests/test_matmul.cpp
    tests/test_any_tensor.cpp
  )
  target_link_libraries(grimoire_tests PRIVATE grimoire grimoire_flags)
  add_test(NAME grimoire_tests COMMAND grimoire_tests)
endif()

# ---------------------------------------------------------------- examples
if(GRIMOIRE_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

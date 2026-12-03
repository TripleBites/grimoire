add_library(grimoire
    grimoire.cpp
)

# Lets consumers write grimoire::grimoire (same name as if installed/fetched)
add_library(grimoire::grimoire ALIAS grimoire)

target_include_directories(grimoire
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}   # private headers living in src/
)

target_compile_options(grimoire PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic>
    $<$<CXX_COMPILER_ID:MSVC>:/W4>
)
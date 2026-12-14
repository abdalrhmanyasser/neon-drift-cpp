cmake_minimum_required(VERSION 3.20)
project(NeonDrift VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

# --- Dependencies ---
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    SDL2
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG        release-2.30.11
    GIT_SHALLOW    TRUE
)

FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.11.3
    GIT_SHALLOW    TRUE
)

FetchContent_Declare(
    stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG        master
    GIT_SHALLOW    TRUE
)

FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.7.1
    GIT_SHALLOW    TRUE
)

FetchContent_MakeAvailable(SDL2 nlohmann_json stb Catch2)

add_library(stb_headers INTERFACE)
target_include_directories(stb_headers INTERFACE "${stb_SOURCE_DIR}")

# --- Core Library ---
file(GLOB_RECURSE CORE_SRCS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/gfx/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/audio/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/input/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/game/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/net/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ui/*.cpp"
)

add_library(neon_drift_core STATIC ${CORE_SRCS})
target_include_directories(neon_drift_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(neon_drift_core PUBLIC
    SDL2::SDL2
    nlohmann_json::nlohmann_json
    stb_headers
    opengl32
    ws2_32
)

if(MSVC)
    target_compile_options(neon_drift_core PUBLIC
        /W4
        /utf-8
        $<$<CONFIG:Release>:/O2>
    )
    target_compile_definitions(neon_drift_core PUBLIC
        WIN32_LEAN_AND_MEAN
        NOMINMAX
    )
endif()

# --- Main Application ---
add_executable(NeonDrift src/app/main.cpp)
set_target_properties(NeonDrift PROPERTIES
    WIN32_EXECUTABLE $<CONFIG:Release>
)
target_link_libraries(NeonDrift PRIVATE neon_drift_core SDL2::SDL2main)

add_custom_command(TARGET NeonDrift POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:NeonDrift>/assets"
    COMMENT "Copying assets to output directory"
)

# --- Optional Tools ---
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/balance_sim.cpp")
    add_executable(balance_sim tools/balance_sim.cpp)
    target_link_libraries(balance_sim PRIVATE neon_drift_core)
endif()

# --- Tests ---
file(GLOB_RECURSE TEST_SRCS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp"
)

add_executable(neon_drift_tests ${TEST_SRCS})
target_link_libraries(neon_drift_tests PRIVATE neon_drift_core Catch2::Catch2WithMain)

enable_testing()
list(APPEND CMAKE_MODULE_PATH "${Catch2_SOURCE_DIR}/extras")
include(Catch)
catch_discover_tests(neon_drift_tests)

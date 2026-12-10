cmake_minimum_required (VERSION 3.22)

# Must be set BEFORE project(), or CMake builds for the SDK's own macOS
# version and the app refuses to start on older systems.
if (APPLE)
    set (CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Minimum macOS version")
    set (CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary")
endif()

project (F13LD_S4MPL3R VERSION 0.1.0 LANGUAGES C CXX)

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (CMAKE_CXX_EXTENSIONS OFF)

option (F13LD_BUILD_APP   "Build the JUCE application" ON)
option (F13LD_BUILD_TESTS "Build the engine tests and tools" ON)
option (F13LD_WITH_LINK   "Build with Ableton Link (GPLv2+ or Ableton's proprietary license)" ON)

# --- Engine: plain C++20, no JUCE, testable anywhere ---------------------------
add_library (f13ld_engine STATIC
    engine/src/Analysis.cpp
    engine/src/Clock.cpp
    engine/src/Effects.cpp
    engine/src/Engine.cpp
    engine/src/FieldModel.cpp
    engine/src/Player.cpp
    engine/src/Recorder.cpp
    engine/src/Sweep.cpp
    engine/src/SampleData.cpp
    engine/src/StemRecorder.cpp
    engine/src/WavWriter.cpp)

target_include_directories (f13ld_engine PUBLIC engine/include)

find_package (Threads REQUIRED)
target_link_libraries (f13ld_engine PUBLIC Threads::Threads)

if (MSVC)
    target_compile_options (f13ld_engine PRIVATE /W4)
else()
    target_compile_options (f13ld_engine PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)
endif()

# --- Tests and tools ------------------------------------------------------------
if (F13LD_BUILD_TESTS)
    enable_testing()

    add_executable (f13ld_tests tests/EngineTests.cpp)
    target_link_libraries (f13ld_tests PRIVATE f13ld_engine)
    add_test (NAME engine COMMAND f13ld_tests)

    add_executable (f13ld_render tools/RenderDemo.cpp)
    target_link_libraries (f13ld_render PRIVATE f13ld_engine)
endif()

# --- App ------------------------------------------------------------------------
if (F13LD_BUILD_APP)
    include (FetchContent)
    set (FETCHCONTENT_QUIET OFF)

    FetchContent_Declare (JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.4
        GIT_SHALLOW    ON)

    FetchContent_MakeAvailable (JUCE)

    if (F13LD_WITH_LINK)
        FetchContent_Declare (AbletonLink
            GIT_REPOSITORY https://github.com/Ableton/link.git
            GIT_TAG        Link-4.1.1
            GIT_SHALLOW    ON
            GIT_SUBMODULES modules/asio-standalone)
        FetchContent_Populate (AbletonLink)
        include (${abletonlink_SOURCE_DIR}/AbletonLinkConfig.cmake)
        set (CMAKE_CXX_STANDARD 20) # Link's config sets 17 for everything after it
    endif()

    add_subdirectory (app)
endif()

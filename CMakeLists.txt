cmake_minimum_required(VERSION 3.21)

project(SaaPatcher LANGUAGES CXX RC)

if(NOT WIN32)
    message(FATAL_ERROR "SaaPatcher is a Windows ASI plugin and must be built for Windows.")
endif()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR
        "SaaPatcher must be built as 32-bit code for GTA:SA. "
        "For the Visual Studio generator, configure with: cmake -S . -B build -A Win32")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(SaaPatcher SHARED
    src/diagnostics.cpp
    src/file_filter.cpp
    src/policy.cpp
    src/saa_patcher.cpp
    src/target.cpp
    src/saa_patcher.rc
)

set_target_properties(SaaPatcher PROPERTIES
    PREFIX ""
    OUTPUT_NAME "SaaPatcher"
    SUFFIX ".asi"
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
)

target_include_directories(SaaPatcher PRIVATE src)
target_compile_definitions(SaaPatcher PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
)

if(MSVC)
    target_compile_options(SaaPatcher PRIVATE /W4 /permissive- /EHsc)
endif()

include(CTest)

if(BUILD_TESTING)
    add_executable(saa_patcher_unit
        tests/unit_tests.cpp
        src/target.cpp
    )
    set_target_properties(saa_patcher_unit PROPERTIES
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    )
    target_include_directories(saa_patcher_unit PRIVATE src)
    target_compile_definitions(saa_patcher_unit PRIVATE
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
    )
    if(MSVC)
        target_compile_options(saa_patcher_unit PRIVATE /W4 /permissive- /EHsc)
    endif()
    add_test(NAME saa_patcher_unit COMMAND saa_patcher_unit)

endif()

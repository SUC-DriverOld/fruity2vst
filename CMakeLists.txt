cmake_minimum_required(VERSION 3.20)
project(fruity2vst LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Only x64 is supported (the native plugins are 64-bit)")
endif()

# Name of the produced <name>.vst3 bundle member. Keep it in sync with the
# profile in src/config.h.
set(FRUITY2VST_TARGET_NAME "fruity2vst" CACHE STRING "File name of the VST3 module")

add_library(fruity2vst SHARED
    src/dllmain.cpp
    src/hostimpl.cpp
    src/processor.cpp
)

target_include_directories(fruity2vst PRIVATE src)

set_target_properties(fruity2vst PROPERTIES
    OUTPUT_NAME "${FRUITY2VST_TARGET_NAME}"
    PREFIX ""
    SUFFIX ".vst3"
)

if(MSVC)
    target_compile_options(fruity2vst PRIVATE /W4 /GR- /permissive- /utf-8)
    target_compile_definitions(fruity2vst PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(fruity2vst PRIVATE -Wall -fno-rtti)
endif()

target_link_libraries(fruity2vst PRIVATE ole32 user32)

# Optional: install as a VST3 bundle
#   cmake --install build --prefix "<VST3 folder>"
install(TARGETS fruity2vst
        DESTINATION "${FRUITY2VST_TARGET_NAME}.vst3/Contents/x86_64-win")

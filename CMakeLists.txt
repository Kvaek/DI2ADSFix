cmake_minimum_required(VERSION 3.21)

project(ADSSens LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(ADSSens SHARED
    src/dllmain.cpp
)

target_compile_definitions(ADSSens PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
)

set_target_properties(ADSSens PROPERTIES
    PREFIX ""
    SUFFIX ".asi"
)

if(MSVC)
    target_compile_options(ADSSens PRIVATE /W4)
endif()

cmake_minimum_required(VERSION 3.21)
project(DI2AimScale LANGUAGES C CXX)

if(NOT MSVC OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "DI2AimScale requires the MSVC x64 toolchain.")
endif()

set(SDK_ROOT "" CACHE PATH "Path to a Dumper-7 CppSDK matching the game executable")
if(NOT SDK_ROOT)
    file(GLOB sdk_candidates LIST_DIRECTORIES true
        "${CMAKE_CURRENT_SOURCE_DIR}/_SDK/*/CppSDK"
        "${CMAKE_CURRENT_SOURCE_DIR}/../_SDK/*/CppSDK"
    )
    list(FILTER sdk_candidates INCLUDE REGEX "/CppSDK$")
    set(usable_sdks "")
    foreach(candidate IN LISTS sdk_candidates)
        if(EXISTS "${candidate}/SDK/DeadIsland_parameters.hpp")
            list(APPEND usable_sdks "${candidate}")
        endif()
    endforeach()
    list(LENGTH usable_sdks sdk_count)
    if(sdk_count EQUAL 1)
        list(GET usable_sdks 0 SDK_ROOT)
    else()
        message(FATAL_ERROR
            "Found ${sdk_count} candidate SDKs. Set SDK_ROOT to the matching CppSDK directory.")
    endif()
endif()
foreach(sdk_file IN ITEMS Basic.hpp Basic.cpp CoreUObject_functions.cpp
                          Engine_functions.cpp DeadIsland_classes.hpp DeadIsland_parameters.hpp)
    if(NOT EXISTS "${SDK_ROOT}/SDK/${sdk_file}")
        message(FATAL_ERROR "SDK_ROOT is missing SDK/${sdk_file}: ${SDK_ROOT}")
    endif()
endforeach()
message(STATUS "Dumper-7 SDK: ${SDK_ROOT}")
include(FetchContent)
set(BUILD_SHARED_LIBS OFF)
FetchContent_Declare(minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG v1.3.4
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(minhook)

add_library(DI2AimScale SHARED
    src/ADSSensitivity.cpp
    src/AdsCamera.cpp
    src/Config.cpp
    src/ConfigReload.cpp
    src/Hooks.cpp
    src/Logger.cpp
    src/Menu.cpp
    src/Offsets.cpp
    src/dllmain.cpp
    "${SDK_ROOT}/SDK/Basic.cpp"
    "${SDK_ROOT}/SDK/CoreUObject_functions.cpp"
    "${SDK_ROOT}/SDK/Engine_functions.cpp"
)
set_target_properties(DI2AimScale PROPERTIES
    CXX_STANDARD 23
    CXX_STANDARD_REQUIRED YES
    PREFIX ""
    SUFFIX ".asi"
)
target_include_directories(DI2AimScale PRIVATE include "${SDK_ROOT}")
target_compile_definitions(DI2AimScale PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(DI2AimScale PRIVATE /bigobj)
target_link_libraries(DI2AimScale PRIVATE minhook)

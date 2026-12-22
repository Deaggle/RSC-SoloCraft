# Build this Win32 extension separately from the native 64-bit server.
cmake_minimum_required(VERSION 3.25)
project(RSCClient LANGUAGES CXX)
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "WarcraftXL requires a 32-bit Windows toolchain")
endif()

set(WXL_INCLUDE_DIR "" CACHE PATH "Directory containing wxl/PluginApi.h")
if(NOT WXL_INCLUDE_DIR)
  set(WXL_INCLUDE_DIR "${CMAKE_CURRENT_BINARY_DIR}/include")
  file(MAKE_DIRECTORY "${WXL_INCLUDE_DIR}/wxl")
  file(DOWNLOAD
    "https://raw.githubusercontent.com/WarcraftXL/core/f39aa1c9f2020d0968def3de895283cf0412e7cd/include/wxl/PluginApi.h"
    "${WXL_INCLUDE_DIR}/wxl/PluginApi.h"
    EXPECTED_HASH SHA256=c667a776eb38abbe72f34fe3140d9186ecb0366ed45f8838f3931642059d6276
    TLS_VERIFY ON)
endif()

add_library(RSCClient SHARED RSCClient.cpp)
target_compile_features(RSCClient PRIVATE cxx_std_17)
target_compile_definitions(RSCClient PRIVATE WXL_EXTENSION WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_include_directories(RSCClient PRIVATE "${WXL_INCLUDE_DIR}")
set_target_properties(RSCClient PROPERTIES PREFIX "" MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
install(TARGETS RSCClient RUNTIME DESTINATION Extensions/RSCClient)

add_executable(RSCClientTest EXCLUDE_FROM_ALL RSCClientTest.cpp)
target_compile_features(RSCClientTest PRIVATE cxx_std_17)
target_compile_definitions(RSCClientTest PRIVATE WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_include_directories(RSCClientTest PRIVATE "${WXL_INCLUDE_DIR}")
add_dependencies(RSCClientTest RSCClient)

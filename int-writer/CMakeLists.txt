# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Nihilai Collective Corp
# https://github.com/nihilai-collective/benchmarksuite
# int-writer/CMakeLists.txt

include(FetchContent)
include(CheckCXXSourceCompiles)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_REQUIRED_FLAGS "-freflection")
check_cxx_source_compiles([=[
#include <meta>
#if !defined(__cpp_impl_reflection) || !defined(__cpp_lib_reflection) || !defined(__cpp_expansion_statements) || !defined(__cpp_lib_define_static)
#error static reflection unavailable
#endif
int main() { return 0; }
]=] INT_WRITER_HAS_STATIC_REFLECTION)
unset(CMAKE_REQUIRED_FLAGS)

if(NOT INT_WRITER_HAS_STATIC_REFLECTION)
  message(FATAL_ERROR "int-writer needs C++26 static reflection (GCC with -freflection) for simdjson::to_json")
endif()

add_compile_options(-freflection)

FetchContent_Declare(
  jsonifier_data
  GIT_REPOSITORY https://github.com/nihilai-collective/Jsonifier-Data.git
  GIT_TAG 9286496f65efe7fd9347e0672ea3b59f9287cc3c
)
FetchContent_MakeAvailable(jsonifier_data)

set(SIMDJSON_DEVELOPMENT_CHECKS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
  simdjson
  GIT_REPOSITORY https://github.com/simdjson/simdjson.git
  GIT_TAG master
  GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(simdjson)

FetchContent_Declare(
  Jsonifier
  GIT_REPOSITORY https://github.com/nihilai-collective/jsonifier.git
  GIT_TAG main
  GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(Jsonifier)

add_executable(int-writer-benchmark main.cpp)

target_include_directories(int-writer-benchmark PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)

target_compile_definitions(int-writer-benchmark PRIVATE
  "INT_WRITER_CORPUS_PATH=\"${jsonifier_data_SOURCE_DIR}/corpus-files/\""
  "INT_WRITER_CI_RUN=$<BOOL:${INT_WRITER_CI_RUN}>"
)

set(INT_WRITER_MARCH "native" CACHE STRING "Value passed to -march for int-writer-benchmark on x86")

if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  target_compile_options(int-writer-benchmark PRIVATE -march=${INT_WRITER_MARCH})
endif()

target_link_libraries(int-writer-benchmark PRIVATE
  benchmarksuite::benchmarksuite
  Jsonifier::Jsonifier
  simdjson
)

install(
  FILES
    $<TARGET_FILE:int-writer-benchmark>
  DESTINATION bin
  OPTIONAL
)

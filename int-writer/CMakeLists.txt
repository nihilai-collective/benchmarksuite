# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Nihilai Collective Corp
# https://github.com/nihilai-collective/benchmarksuite
# int-writer/CMakeLists.txt

include(FetchContent)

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

add_executable(int-writer-benchmark main.cpp)

target_include_directories(int-writer-benchmark PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)

target_compile_definitions(int-writer-benchmark PRIVATE
  "INT_WRITER_CORPUS_PATH=\"${jsonifier_data_SOURCE_DIR}/corpus-files/\""
  "INT_WRITER_CI_RUN=$<BOOL:${INT_WRITER_CI_RUN}>"
)

if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  target_compile_options(int-writer-benchmark PRIVATE -march=native)
endif()

target_link_libraries(int-writer-benchmark PRIVATE
  benchmarksuite::benchmarksuite
  simdjson
)

install(
  FILES
    $<TARGET_FILE:int-writer-benchmark>
  DESTINATION bin
  OPTIONAL
)

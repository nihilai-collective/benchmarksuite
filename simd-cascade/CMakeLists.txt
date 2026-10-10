cmake_minimum_required(VERSION 3.28)

project(simd-cascade LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(BNCH_SWT_BENCHMARKS OFF CACHE BOOL "" FORCE)
set(BNCH_SWT_UNIT_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/.. benchmarksuite-build)

add_executable(simd-cascade main.cpp)
target_link_libraries(simd-cascade PRIVATE benchmarksuite::benchmarksuite)

target_compile_options(simd-cascade PRIVATE
    $<$<CXX_COMPILER_ID:MSVC>:/arch:AVX512 /O2>
    $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-mavx512f -mavx512bw -mavx512vl -mavx2 -mbmi -mbmi2 -mlzcnt -mpopcnt -O3>
)

# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Nihilai Collective Corp
# https://github.com/nihilai-collective/benchmarksuite
# src/CMakeLists.txt

set(MAIN_SOURCE main${BNCH_SWT_MAIN_FILE_EXTENSION})

add_executable(benchmarksuite-main ${MAIN_SOURCE})

if (NOT BNCH_SWT_CUDA)

    if (PRINT_ASSEMBLY)
        if (CMAKE_CXX_COMPILER_ID MATCHES "Clang" OR CMAKE_CXX_COMPILER_ID MATCHES "GNU")
            message(STATUS "Assembly printing enabled. Using Post-Build step to generate assembly file.")
        
            if(CMAKE_SYSTEM_NAME MATCHES "Darwin")
                add_custom_command(
                    TARGET benchmarksuite-main POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:benchmarksuite-main>"
                    COMMAND ${CMAKE_COMMAND} -E echo "Assembly file location: $<TARGET_FILE_DIR:benchmarksuite-main>/benchmarksuite-main.asm"
                    COMMAND sh -c "otool -tV '$<TARGET_FILE:benchmarksuite-main>' > '$<TARGET_FILE_DIR:benchmarksuite-main>/benchmarksuite-main.asm'"
                    COMMENT "Generating final assembly for benchmarksuite-main"
                    VERBATIM
                )
            else()
                add_custom_command(
                    TARGET benchmarksuite-main POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:benchmarksuite-main>"
                    COMMAND ${CMAKE_COMMAND} -E echo "Assembly file location: $<TARGET_FILE_DIR:benchmarksuite-main>/benchmarksuite-main.asm"
                    COMMAND sh -c "objdump -d '$<TARGET_FILE:benchmarksuite-main>' > '$<TARGET_FILE_DIR:benchmarksuite-main>/benchmarksuite-main.asm'"
                    COMMENT "Generating final assembly for benchmarksuite-main"
                    VERBATIM
                )
            endif()
        elseif (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
            set(ASM_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/asm_output")
            file(MAKE_DIRECTORY ${ASM_OUTPUT_DIR})
            file(TO_NATIVE_PATH "${ASM_OUTPUT_DIR}/" ASM_OUTPUT_DIR_NATIVE)

            add_custom_target(benchmarksuite-main-asm-dir
                COMMAND ${CMAKE_COMMAND} -E make_directory "${ASM_OUTPUT_DIR}"
            )
            add_dependencies(benchmarksuite-main benchmarksuite-main-asm-dir)

            target_compile_options(benchmarksuite-main PRIVATE
                "/FAcs"
                "/Fa${ASM_OUTPUT_DIR_NATIVE}"
            )
    
            message(STATUS "Assembly printing enabled for MSVC. Assembly files will be generated in: ${ASM_OUTPUT_DIR}")

            add_custom_command(
                TARGET benchmarksuite-main POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E echo "Copying MSVC assembly files from ${ASM_OUTPUT_DIR}..."
                COMMAND ${CMAKE_COMMAND} -E copy_directory "${ASM_OUTPUT_DIR}" "$<TARGET_FILE_DIR:benchmarksuite-main>"
                COMMAND ${CMAKE_COMMAND} -E echo "Assembly files location: $<TARGET_FILE_DIR:benchmarksuite-main>"
                COMMENT "Copying MSVC assembly output"
            )
        endif()
    endif()

endif()

target_link_libraries(benchmarksuite-main PRIVATE benchmarksuite::benchmarksuite)

set(BNCH_SWT_MSVC_COMPILER_OPTIONS
    /wd4820
    /wd5039
    /wd4710
    /wd4711
    /wd5045
    /Wall
    /W4
    /WX
)

set(BNCH_SWT_CLANG_COMPILER_OPTIONS
    $<$<AND:$<OR:$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>>,$<NOT:$<VERSION_LESS:$<CXX_COMPILER_VERSION>,23>>>:-Wno-lifetime-safety-lifetimebound-violation;-Wno-lifetime-safety-intra-tu-suggestions>
    $<$<AND:$<OR:$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>>,$<NOT:$<VERSION_LESS:$<CXX_COMPILER_VERSION>,23>>,$<VERSION_LESS:$<CXX_COMPILER_VERSION>,24>>:-Wno-lifetime-safety-invalidation>
    -Weverything
    -Wpedantic
    -Werror
    -Wno-unsafe-buffer-usage
    -Wno-c++20-extensions
    -Wextra
    -Wall
    -Wno-c++98-compat-pedantic
    -Wno-c++98-compat
    -Wno-c++20-compat
    -Wno-padded
)

set(BNCH_SWT_GNU_COMPILER_OPTIONS
    -Wpedantic
    -Werror
    -Wextra
    -Wall
)

set(BNCH_SWT_COMPILER_OPTIONS
    $<$<OR:$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>>:${BNCH_SWT_CLANG_COMPILER_OPTIONS}>
    $<$<CXX_COMPILER_ID:GNU>:${BNCH_SWT_GNU_COMPILER_OPTIONS}>
    $<$<CXX_COMPILER_ID:MSVC>:${BNCH_SWT_MSVC_COMPILER_OPTIONS}>
)

target_compile_options(
    benchmarksuite-main PUBLIC
    ${BNCH_SWT_COMPILER_OPTIONS}
)

install(
    FILES
        $<TARGET_FILE:benchmarksuite-main>
    DESTINATION bin
    OPTIONAL
)

if (NOT BNCH_SWT_CUDA)
    option(BNCH_SWT_CI_RUN "Use the looser CI convergence thresholds for the string array benchmark." OFF)

    set(BNCH_SWT_JSONIFIER_TAG "cascade-vs-masked" CACHE STRING "Jsonifier branch or tag for the string array benchmark.")

    include(FetchContent)
    FetchContent_Declare(
        Jsonifier
        GIT_REPOSITORY https://github.com/nihilai-collective/jsonifier.git
        GIT_TAG ${BNCH_SWT_JSONIFIER_TAG}
        GIT_SHALLOW TRUE
        SYSTEM
    )
    FetchContent_MakeAvailable(Jsonifier)

    add_executable(benchmarksuite-string-arrays string_arrays.cpp)

    target_link_libraries(benchmarksuite-string-arrays PRIVATE benchmarksuite::benchmarksuite Jsonifier::Jsonifier)

    target_compile_features(benchmarksuite-string-arrays PRIVATE cxx_std_23)

    target_compile_definitions(benchmarksuite-string-arrays PRIVATE "BNCH_SWT_STRING_ARRAYS_DIR=\"${PROJECT_SOURCE_DIR}/data/string_arrays\"" "BNCH_SWT_CI_RUN=$<BOOL:${BNCH_SWT_CI_RUN}>")

    target_compile_options(
        benchmarksuite-string-arrays PUBLIC
        ${BNCH_SWT_COMPILER_OPTIONS}
    )

    install(
        FILES
            $<TARGET_FILE:benchmarksuite-string-arrays>
        DESTINATION bin
        PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE
        OPTIONAL
    )
endif()

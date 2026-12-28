# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Nihilai Collective Corp
# https://github.com/nihilai-collective/benchmarksuite
# vs-lemire-serialize/CMakeLists.txt

include(FetchContent)

set(BNCH_SWT_JSONIFIER_TAG 2160825329a88b5e6a2a4c2ccb363d493b35dc84 CACHE STRING "Jsonifier git tag")
FetchContent_Declare(
    jsonifier_remote
    GIT_REPOSITORY https://github.com/nihilai-collective/Jsonifier.git
    GIT_TAG ${BNCH_SWT_JSONIFIER_TAG}
)

set(BNCH_SWT_JSONIFIER_DATA_TAG 4545db7e7ced297a7cda0099f77e79cd06620820 CACHE STRING "Jsonifier-Data git tag")
FetchContent_Declare(
    jsonifier_data_remote
    GIT_REPOSITORY https://github.com/nihilai-collective/Jsonifier-Data.git
    GIT_TAG ${BNCH_SWT_JSONIFIER_DATA_TAG}
)
FetchContent_MakeAvailable(jsonifier_remote jsonifier_data_remote)

set(BNCH_SWT_CHAMPAGNE_LEMIRE_TAG 384925fdecc23fb737ab276f41ad02cba284a176)
set(BNCH_SWT_CHAMPAGNE_LEMIRE_DIR "${CMAKE_CURRENT_BINARY_DIR}/champagne-lemire")
set(BNCH_SWT_CHAMPAGNE_LEMIRE_HEADERS
    champagne_lemire.h=a0619fe23dd5eece9b20ac0304ffeae8388ba996685aa7953df00dcb62207a97
    digitcount.h=5f224e46fb3cab8f730648626af9f769f2ba1e08bc1937a124bd5b86df79c0f7
    digits.h=737c1f667278d8696718288acd865f4e8c2fc48ab5b75a72ccd4bbd781ade2f2
    fullmultiplier.h=8720e593bad2b9860a6b7ba0fee33070604afd9178d2240861b08fa4ef9d2141
    ifma_avx512.h=54ab02769480e407dc3b48a0732a5dcba2bda3c38535348eaeaa7c85094a6836
    portabilityutils.h=688244d33049eba6f7eed149028f216edd601ae38249b98a62408b1e99b43031
)
foreach(header_and_hash IN LISTS BNCH_SWT_CHAMPAGNE_LEMIRE_HEADERS)
    string(REPLACE "=" ";" header_and_hash "${header_and_hash}")
    list(GET header_and_hash 0 header)
    list(GET header_and_hash 1 hash)
    file(DOWNLOAD
        "https://raw.githubusercontent.com/fastfloat/int_serialization_benchmark/${BNCH_SWT_CHAMPAGNE_LEMIRE_TAG}/src/${header}"
        "${BNCH_SWT_CHAMPAGNE_LEMIRE_DIR}/${header}"
        EXPECTED_HASH SHA256=${hash}
        TLS_VERIFY ON
    )
endforeach()

add_executable(vs-lemire-serialize main.cpp)
target_compile_features(vs-lemire-serialize PRIVATE cxx_std_23)
target_compile_definitions(vs-lemire-serialize PRIVATE
    BNCH_SWT_FLOAT_CORPUS_DIR="${jsonifier_data_remote_SOURCE_DIR}/unit-tests/fast_float_corpus"
)
set(BNCH_SWT_LEMIRE_ARCH native CACHE STRING "Value passed to -march")
target_compile_options(vs-lemire-serialize PRIVATE $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-march=${BNCH_SWT_LEMIRE_ARCH}>)
target_include_directories(vs-lemire-serialize SYSTEM PRIVATE "${BNCH_SWT_CHAMPAGNE_LEMIRE_DIR}")
target_link_libraries(vs-lemire-serialize PRIVATE
    benchmarksuite::benchmarksuite
    Jsonifier::Jsonifier
)

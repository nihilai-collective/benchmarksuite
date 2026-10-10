/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * src/main.cpp
 */

#include <benchmarksuite>
#include <immintrin.h>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <random>
#include <string>
#include <vector>

#if defined(_MSC_VER) && !defined(__clang__)
	#define CASCADE_INLINE __forceinline
#else
	#define CASCADE_INLINE inline __attribute__((always_inline))
#endif

struct string_span {
	uint64_t offset;
	uint64_t length;
};

struct string_dataset {
	std::vector<string_span> spans;
	std::vector<char> bytes;
	uint64_t total_bytes;
};

template<uint64_t min_length, uint64_t max_length> struct dataset_holder {
	static constexpr uint64_t string_count{ 8192 };
	static constexpr uint64_t padding{ 128 };

	static string_dataset build() {
		std::mt19937_64 engine{ 0xC0FFEEull ^ (min_length << 32) ^ max_length };
		std::uniform_int_distribution<uint64_t> length_dist{ min_length, max_length };
		std::uniform_int_distribution<uint32_t> byte_dist{ 32, 126 };
		std::uniform_int_distribution<uint32_t> special_dist{ 0, 15 };
		string_dataset result{};
		result.spans.reserve(string_count);
		uint64_t offset{};
		for (uint64_t x = 0; x < string_count; ++x) {
			const uint64_t length = length_dist(engine);
			result.spans.push_back({ offset, length });
			for (uint64_t y = 0; y < length; ++y) {
				const uint32_t roll = special_dist(engine);
				result.bytes.push_back(roll == 0 ? '"' : roll == 1 ? '\\' : static_cast<char>(byte_dist(engine)));
			}
			offset += length;
		}
		result.total_bytes = offset;
		result.bytes.resize(result.bytes.size() + padding, ' ');
		return result;
	}
};

CASCADE_INLINE uint64_t count_scalar(const char* ptr, uint64_t length) {
	uint64_t count{};
	for (uint64_t x = 0; x < length; ++x) {
		count += static_cast<uint64_t>((ptr[x] == '"') | (ptr[x] == '\\'));
	}
	return count;
}

CASCADE_INLINE uint64_t mask_128(const char* ptr) {
	const __m128i chunk = _mm_loadu_si128(reinterpret_cast<const __m128i*>(ptr));
	const __m128i hits	= _mm_or_si128(_mm_cmpeq_epi8(chunk, _mm_set1_epi8('"')), _mm_cmpeq_epi8(chunk, _mm_set1_epi8('\\')));
	return static_cast<uint64_t>(static_cast<uint32_t>(_mm_movemask_epi8(hits)));
}

CASCADE_INLINE uint64_t mask_256_vector(__m256i chunk) {
	const __m256i hits = _mm256_or_si256(_mm256_cmpeq_epi8(chunk, _mm256_set1_epi8('"')), _mm256_cmpeq_epi8(chunk, _mm256_set1_epi8('\\')));
	return static_cast<uint64_t>(static_cast<uint32_t>(_mm256_movemask_epi8(hits)));
}

CASCADE_INLINE uint64_t mask_256(const char* ptr) {
	return mask_256_vector(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(ptr)));
}

template<uint64_t byte_count> struct simd_loader;

template<> struct simd_loader<1> {
	template<typename char_type>
		requires(sizeof(char_type) == 1)
	BNCH_SWT_HOST static __m256i impl(const char_type* str) {
		return _mm256_zextsi128_si256(_mm_cvtsi32_si128(static_cast<uint8_t>(str[0])));
	}
};

template<> struct simd_loader<2> {
	template<typename char_type>
		requires(sizeof(char_type) == 1)
	BNCH_SWT_HOST static __m256i impl(const char_type* str) {
		uint16_t v;
		std::memcpy(&v, str, 2);
		return _mm256_zextsi128_si256(_mm_cvtsi32_si128(v));
	}
};

template<> struct simd_loader<3> {
	template<typename char_type>
		requires(sizeof(char_type) == 1)
	BNCH_SWT_HOST static __m256i impl(const char_type* str) {
		uint16_t a, b;
		std::memcpy(&a, str, 2);
		std::memcpy(&b, str + 1, 2);
		return _mm256_zextsi128_si256(_mm_cvtsi32_si128(static_cast<int32_t>(a | (static_cast<uint32_t>(b) << 8))));
	}
};

template<> struct simd_loader<4> {
	template<typename char_type>
		requires(sizeof(char_type) == 1)
	BNCH_SWT_HOST static __m256i impl(const char_type* str) {
		int32_t v;
		std::memcpy(&v, str, 4);
		return _mm256_zextsi128_si256(_mm_cvtsi32_si128(v));
	}
};

template<uint64_t n>
	requires(n >= 5 && n <= 7)
struct simd_loader<n> {
	template<typename char_type>
		requires(sizeof(char_type) == 1)
	BNCH_SWT_HOST static __m256i impl(const char_type* str, uint64_t length) {
		uint32_t a, b;
		std::memcpy(&a, str, 4);
		std::memcpy(&b, str + length - 4, 4);
		return _mm256_zextsi128_si256(_mm_cvtsi64_si128(static_cast<int64_t>(a | (static_cast<uint64_t>(b) << ((length - 4) * 8)))));
	}
};

template<> struct simd_loader<8> {
	template<typename char_type>
		requires(sizeof(char_type) == 1)
	BNCH_SWT_HOST static __m256i impl(const char_type* str) {
		return _mm256_zextsi128_si256(_mm_loadl_epi64(std::bit_cast<const __m128i*>(str)));
	}
};

template<uint64_t n>
	requires(n >= 9 && n <= 15)
struct simd_loader<n> {
	template<typename char_type>
		requires(sizeof(char_type) == 1)
	BNCH_SWT_HOST static __m256i impl(const char_type* str, uint64_t length) {
		uint64_t a, b;
		std::memcpy(&a, str, 8);
		std::memcpy(&b, str + length - 8, 8);
		b >>= (16 - length) * 8;
		return _mm256_zextsi128_si256(_mm_unpacklo_epi64(_mm_cvtsi64_si128(static_cast<int64_t>(a)), _mm_cvtsi64_si128(static_cast<int64_t>(b))));
	}
};

template<> struct simd_loader<16> {
	template<typename char_type>
		requires(sizeof(char_type) == 1)
	BNCH_SWT_HOST static __m256i impl(const char_type* str) {
		return _mm256_zextsi128_si256(_mm_loadu_si128(std::bit_cast<const __m128i*>(str)));
	}
};

alignas(32) inline constexpr uint8_t shift_right_table[32]{ 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80,
	0x80, 0x80, 0x80, 0x80, 0x80 };

template<uint64_t n>
	requires(n >= 17 && n <= 31)
struct simd_loader<n> {
	template<typename char_type>
		requires(sizeof(char_type) == 1)
	BNCH_SWT_HOST static __m256i impl(const char_type* str, uint64_t length) {
		const __m128i lo   = _mm_loadu_si128(std::bit_cast<const __m128i*>(str));
		const __m128i tail = _mm_loadu_si128(std::bit_cast<const __m128i*>(str + length - 16));
		const __m128i mask = _mm_loadu_si128(std::bit_cast<const __m128i*>(shift_right_table + (32 - length)));
		return _mm256_inserti128_si256(_mm256_castsi128_si256(lo), _mm_shuffle_epi8(tail, mask), 1);
	}
};

template<> struct simd_loader<32> {
	template<typename char_type>
		requires(sizeof(char_type) == 1)
	BNCH_SWT_HOST static __m256i impl(const char_type* str) {
		return _mm256_loadu_si256(std::bit_cast<const __m256i*>(str));
	}
};

enum class load_length_types {
	zero,
	one,
	two,
	three,
	four,
	five_to_seven,
	eight,
	nine_to_fifteen,
	sixteen,
	seventeen_to_thirtyone,
	thirtytwo,
};

[[maybe_unused]] inline constexpr load_length_types load_lengths[33]{ load_length_types::zero, load_length_types::one, load_length_types::two, load_length_types::three,
	load_length_types::four, load_length_types::five_to_seven, load_length_types::five_to_seven, load_length_types::five_to_seven, load_length_types::eight,
	load_length_types::nine_to_fifteen, load_length_types::nine_to_fifteen, load_length_types::nine_to_fifteen, load_length_types::nine_to_fifteen,
	load_length_types::nine_to_fifteen, load_length_types::nine_to_fifteen, load_length_types::nine_to_fifteen, load_length_types::sixteen,
	load_length_types::seventeen_to_thirtyone, load_length_types::seventeen_to_thirtyone, load_length_types::seventeen_to_thirtyone, load_length_types::seventeen_to_thirtyone,
	load_length_types::seventeen_to_thirtyone, load_length_types::seventeen_to_thirtyone, load_length_types::seventeen_to_thirtyone, load_length_types::seventeen_to_thirtyone,
	load_length_types::seventeen_to_thirtyone, load_length_types::seventeen_to_thirtyone, load_length_types::seventeen_to_thirtyone, load_length_types::seventeen_to_thirtyone,
	load_length_types::seventeen_to_thirtyone, load_length_types::seventeen_to_thirtyone, load_length_types::seventeen_to_thirtyone, load_length_types::thirtytwo };

template<typename char_type>
	requires(sizeof(char_type) == 1)
BNCH_SWT_HOST __m256i load_register(const char_type* str, uint64_t length) {
	switch (static_cast<uint64_t>(load_lengths[length])) {
		case static_cast<uint64_t>(load_length_types::one): {
			return simd_loader<1>::impl(str);
		}
		case static_cast<uint64_t>(load_length_types::two): {
			return simd_loader<2>::impl(str);
		}
		case static_cast<uint64_t>(load_length_types::three): {
			return simd_loader<3>::impl(str);
		}
		case static_cast<uint64_t>(load_length_types::four): {
			return simd_loader<4>::impl(str);
		}
		case static_cast<uint64_t>(load_length_types::five_to_seven): {
			return simd_loader<5>::impl(str, length);
		}
		case static_cast<uint64_t>(load_length_types::eight): {
			return simd_loader<8>::impl(str);
		}
		case static_cast<uint64_t>(load_length_types::nine_to_fifteen): {
			return simd_loader<9>::impl(str, length);
		}
		case static_cast<uint64_t>(load_length_types::sixteen): {
			return simd_loader<16>::impl(str);
		}
		case static_cast<uint64_t>(load_length_types::seventeen_to_thirtyone): {
			return simd_loader<17>::impl(str, length);
		}
		case static_cast<uint64_t>(load_length_types::thirtytwo): {
			return simd_loader<32>::impl(str);
		}
		default: {
			return _mm256_setzero_si256();
		}
	}
}

#if defined(__AVX512BW__)
	#define CASCADE_HAS_AVX512 1

CASCADE_INLINE uint64_t mask_512_vector(__m512i chunk) {
	return _mm512_cmpeq_epi8_mask(chunk, _mm512_set1_epi8('"')) | _mm512_cmpeq_epi8_mask(chunk, _mm512_set1_epi8('\\'));
}

CASCADE_INLINE uint64_t mask_512(const char* ptr) {
	return mask_512_vector(_mm512_loadu_si512(ptr));
}

template<uint64_t n> struct simd_loader_256_call {
	template<typename char_type>
		requires(sizeof(char_type) == 1)
	BNCH_SWT_HOST static __m256i impl(const char_type* str, uint64_t length) {
		if constexpr (requires { simd_loader<n>::impl(str); }) {
			return simd_loader<n>::impl(str);
		} else {
			return simd_loader<n>::impl(str, length);
		}
	}
};

template<uint64_t n>
	requires(n >= 1 && n <= 64)
struct simd_loader_512 {
	template<typename char_type>
		requires(sizeof(char_type) == 1)
	BNCH_SWT_HOST static __m512i impl(const char_type* str, uint64_t length) {
		if constexpr (n <= 32) {
			return _mm512_zextsi256_si512(simd_loader_256_call<n>::impl(str, length));
		} else {
			const __m256i lo = _mm256_loadu_si256(std::bit_cast<const __m256i*>(str));
			return _mm512_inserti64x4(_mm512_castsi256_si512(lo), simd_loader_256_call<n - 32>::impl(str + 32, length - 32), 1);
		}
	}
};

inline constexpr std::array<uint8_t, 65> make_load_lengths_512() {
	std::array<uint8_t, 65> result{};
	for (uint64_t x = 0; x <= 64; ++x) {
		result[x] = x <= 32 ? static_cast<uint8_t>(load_lengths[x]) : static_cast<uint8_t>(10 + static_cast<uint8_t>(load_lengths[x - 32]));
	}
	return result;
}

alignas(64) inline constexpr std::array<uint8_t, 65> load_lengths_512{ make_load_lengths_512() };

template<typename char_type>
	requires(sizeof(char_type) == 1)
BNCH_SWT_HOST __m512i load_register_512(const char_type* str, uint64_t length) {
	switch (load_lengths_512[length]) {
		case 1: {
			return simd_loader_512<1>::impl(str, length);
		}
		case 2: {
			return simd_loader_512<2>::impl(str, length);
		}
		case 3: {
			return simd_loader_512<3>::impl(str, length);
		}
		case 4: {
			return simd_loader_512<4>::impl(str, length);
		}
		case 5: {
			return simd_loader_512<5>::impl(str, length);
		}
		case 6: {
			return simd_loader_512<8>::impl(str, length);
		}
		case 7: {
			return simd_loader_512<9>::impl(str, length);
		}
		case 8: {
			return simd_loader_512<16>::impl(str, length);
		}
		case 9: {
			return simd_loader_512<17>::impl(str, length);
		}
		case 10: {
			return simd_loader_512<32>::impl(str, length);
		}
		case 11: {
			return simd_loader_512<33>::impl(str, length);
		}
		case 12: {
			return simd_loader_512<34>::impl(str, length);
		}
		case 13: {
			return simd_loader_512<35>::impl(str, length);
		}
		case 14: {
			return simd_loader_512<36>::impl(str, length);
		}
		case 15: {
			return simd_loader_512<37>::impl(str, length);
		}
		case 16: {
			return simd_loader_512<40>::impl(str, length);
		}
		case 17: {
			return simd_loader_512<41>::impl(str, length);
		}
		case 18: {
			return simd_loader_512<48>::impl(str, length);
		}
		case 19: {
			return simd_loader_512<49>::impl(str, length);
		}
		case 20: {
			return simd_loader_512<64>::impl(str, length);
		}
		default: {
			return _mm512_setzero_si512();
		}
	}
}

struct top_vector {
	static constexpr uint64_t width{ 64 };
	CASCADE_INLINE static uint64_t mask(const char* ptr) {
		return mask_512(ptr);
	}
	CASCADE_INLINE static uint64_t tail_mask(const char* ptr, uint64_t length) {
		return mask_512_vector(load_register_512(ptr, length));
	}
};
#else
	#define CASCADE_HAS_AVX512 0

struct top_vector {
	static constexpr uint64_t width{ 32 };
	CASCADE_INLINE static uint64_t mask(const char* ptr) {
		return mask_256(ptr);
	}
	CASCADE_INLINE static uint64_t tail_mask(const char* ptr, uint64_t length) {
		return mask_256_vector(load_register(ptr, length));
	}
};
#endif

CASCADE_INLINE uint64_t popcount(uint64_t value) {
	return static_cast<uint64_t>(std::popcount(value));
}

CASCADE_INLINE uint64_t count_top_loop(const char*& ptr, uint64_t& length) {
	uint64_t count{};
	while (length >= top_vector::width) {
		count += popcount(top_vector::mask(ptr));
		ptr += top_vector::width;
		length -= top_vector::width;
	}
	return count;
}

struct single_width_scalar_tail {
	CASCADE_INLINE static uint64_t count(const char* ptr, uint64_t length) {
		const uint64_t count = count_top_loop(ptr, length);
		return count + count_scalar(ptr, length);
	}
};

struct width_cascade {
	CASCADE_INLINE static uint64_t count(const char* ptr, uint64_t length) {
		uint64_t count = count_top_loop(ptr, length);
		if constexpr (top_vector::width > 32) {
			if (length >= 32) {
				count += popcount(mask_256(ptr));
				ptr += 32;
				length -= 32;
			}
		}
		if (length >= 16) {
			count += popcount(mask_128(ptr));
			ptr += 16;
			length -= 16;
		}
		return count + count_scalar(ptr, length);
	}
};

struct single_width_size_class_tail {
	CASCADE_INLINE static uint64_t count(const char* ptr, uint64_t length) {
		const uint64_t count = count_top_loop(ptr, length);
		return count + popcount(top_vector::tail_mask(ptr, length));
	}
};

#if CASCADE_HAS_AVX512
struct single_width_masked_tail {
	CASCADE_INLINE static uint64_t count(const char* ptr, uint64_t length) {
		const uint64_t count	  = count_top_loop(ptr, length);
		const __mmask64 load_mask = _bzhi_u64(~0ull, static_cast<uint32_t>(length));
		return count + popcount(mask_512_vector(_mm512_maskz_loadu_epi8(load_mask, ptr)) & load_mask);
	}
};
#endif

struct overlapping_short {
	CASCADE_INLINE static uint64_t count(const char* ptr, uint64_t length) {
		if constexpr (top_vector::width > 32) {
			if (length >= 32) {
				return popcount(mask_256(ptr) | (mask_256(ptr + length - 32) << (length - 32)));
			}
		}
		if (length >= 16) {
			return popcount(mask_128(ptr) | (mask_128(ptr + length - 16) << (length - 16)));
		}
		return count_scalar(ptr, length);
	}
};

struct single_width_overlapping_tail {
	CASCADE_INLINE static uint64_t count(const char* ptr, uint64_t length) {
		if (length < top_vector::width) {
			return overlapping_short::count(ptr, length);
		}
		const char* end		 = ptr + length;
		const uint64_t count = count_top_loop(ptr, length);
		const uint64_t fresh_mask = length ? (~0ull << (top_vector::width - length)) : 0ull;
		return count + popcount(top_vector::mask(end - top_vector::width) & fresh_mask);
	}
};

template<typename strategy_type> struct run_strategy {
	BNCH_SWT_HOST static uint64_t impl(const string_dataset& data) {
		const char* base = data.bytes.data();
		uint64_t total{};
		for (const auto& span: data.spans) {
			total += strategy_type::count(base + span.offset, span.length);
		}
		benchmarksuite::do_not_optimize_away(total);
		return data.total_bytes;
	}
};

template<typename strategy_type> bool validate(const string_dataset& data) {
	const char* base = data.bytes.data();
	for (const auto& span: data.spans) {
		if (strategy_type::count(base + span.offset, span.length) != count_scalar(base + span.offset, span.length)) {
			return false;
		}
	}
	return true;
}

using stage_type = benchmarksuite::benchmark_stage<"simd_cascade",
	benchmarksuite::stage_config_data{ .max_time_in_s = 10, .clear_cpu_caches_before_iterations = true, .include_non_converged_results = true }>;

template<benchmarksuite::string_literal test_name, uint64_t min_length, uint64_t max_length> struct length_class_runner {
	static bool impl() {
		const string_dataset data = dataset_holder<min_length, max_length>::build();
		bool valid =
			validate<single_width_scalar_tail>(data) && validate<width_cascade>(data) && validate<single_width_overlapping_tail>(data) && validate<single_width_size_class_tail>(data);
#if CASCADE_HAS_AVX512
		valid = valid && validate<single_width_masked_tail>(data);
#endif
		if (!valid) {
			std::cerr << "validation failed for " << test_name.operator std::string_view() << std::endl;
			return false;
		}
		stage_type::run_benchmark<test_name, "single-width-scalar-tail", run_strategy<single_width_scalar_tail>>(data);
		stage_type::run_benchmark<test_name, "width-cascade", run_strategy<width_cascade>>(data);
#if CASCADE_HAS_AVX512
		stage_type::run_benchmark<test_name, "single-width-masked-tail", run_strategy<single_width_masked_tail>>(data);
#endif
		stage_type::run_benchmark<test_name, "single-width-overlapping-tail", run_strategy<single_width_overlapping_tail>>(data);
		stage_type::run_benchmark<test_name, "single-width-size-class-tail", run_strategy<single_width_size_class_tail>>(data);
		std::cout << stage_type::get_test_results(test_name.operator std::string_view()).to_markdown() << std::endl;
		return true;
	}
};

int32_t main() {
	benchmarksuite::pin_for_benchmark();
	const bool valid = length_class_runner<"exactly-119-bytes", 119, 119>::impl() && length_class_runner<"random-0-to-63-bytes", 0, 63>::impl() &&
		length_class_runner<"random-64-to-127-bytes", 64, 127>::impl() && length_class_runner<"random-0-to-255-bytes", 0, 255>::impl() &&
		length_class_runner<"random-256-to-1023-bytes", 256, 1023>::impl();
	return valid ? 0 : 1;
}

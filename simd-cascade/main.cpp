#include <benchmarksuite>
#include <immintrin.h>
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

CASCADE_INLINE uint64_t mask_256(const char* ptr) {
	const __m256i chunk = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(ptr));
	const __m256i hits	= _mm256_or_si256(_mm256_cmpeq_epi8(chunk, _mm256_set1_epi8('"')), _mm256_cmpeq_epi8(chunk, _mm256_set1_epi8('\\')));
	return static_cast<uint64_t>(static_cast<uint32_t>(_mm256_movemask_epi8(hits)));
}

#if defined(__AVX512BW__)
	#define CASCADE_HAS_AVX512 1

CASCADE_INLINE uint64_t mask_512_vector(__m512i chunk) {
	return _mm512_cmpeq_epi8_mask(chunk, _mm512_set1_epi8('"')) | _mm512_cmpeq_epi8_mask(chunk, _mm512_set1_epi8('\\'));
}

CASCADE_INLINE uint64_t mask_512(const char* ptr) {
	return mask_512_vector(_mm512_loadu_si512(ptr));
}

struct top_vector {
	static constexpr uint64_t width{ 64 };
	CASCADE_INLINE static uint64_t mask(const char* ptr) {
		return mask_512(ptr);
	}
};
#else
	#define CASCADE_HAS_AVX512 0

struct top_vector {
	static constexpr uint64_t width{ 32 };
	CASCADE_INLINE static uint64_t mask(const char* ptr) {
		return mask_256(ptr);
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
			validate<single_width_scalar_tail>(data) && validate<width_cascade>(data) && validate<single_width_overlapping_tail>(data);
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

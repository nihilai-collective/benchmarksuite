/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * src/main.cpp
 */

#include <algorithm>
#include <bit>
#include <cstring>
#include <iostream>
#include <random>
#include <string_view>
#include <vector>
#include <jsonifier>
#include <benchmarksuite>
#include "per-isa/stage_config.hpp"
#include "per-isa/avx.hpp"
#include "per-isa/neon.hpp"
#include "per-isa/key_lookups.hpp"
#include "per-isa/key_compares.hpp"

static constexpr uint8_t needle{ '"' };

struct std_comparison {
	JSONIFIER_INLINE static bool impl(const uint8_t* lhs, const uint8_t* rhs, const uint64_t length) noexcept {
		return std::memcmp(lhs, rhs, length) == 0;
	}
};

struct current_comparison {
	JSONIFIER_INLINE static bool impl(const uint8_t* lhs, const uint8_t* rhs, const uint64_t length) noexcept {
		return jsonifier::internal::comparison::compare(lhs, rhs, length);
	}
};

using per_isa_comparison = per_isa::cascading_comparison<per_isa::native_comparison>;

using branchy_comparison = per_isa::cascading_comparison<per_isa::branchy_comparison<per_isa::native_comparison>>;

struct std_memchar {
	JSONIFIER_INLINE static const uint8_t* impl(const uint8_t* data, const uint64_t length) noexcept {
		return static_cast<const uint8_t*>(std::memchr(data, needle, length));
	}
};

struct current_memchar {
	JSONIFIER_INLINE static const uint8_t* impl(const uint8_t* data, const uint64_t length) noexcept {
		return jsonifier::internal::memchar<static_cast<char>(needle), uint8_t>::impl(data, length);
	}
};

using per_isa_memchar = per_isa::cascading_memchar<per_isa::native_memchar<needle>>;

using branchy_memchar = per_isa::cascading_memchar<per_isa::branchy_memchar<per_isa::native_memchar<needle>, needle>>;

#if JSONIFIER_AVX512

using masked32_comparison = per_isa::cascading_comparison<per_isa::avx512_comparison<32>>;

using masked32_memchar = per_isa::cascading_memchar<per_isa::avx512_memchar<needle, 32>>;

#endif

struct span_case {
	uint64_t offset{};
	uint64_t length{};
};

struct span_data {
	std::mt19937_64 engine{ 0x5EEDull };
	std::vector<span_case> cases{};
	std::vector<uint8_t> lhs{};
	std::vector<uint8_t> rhs{};
	uint64_t byte_count{};

	BNCH_SWT_NOINLINE uint64_t between(const uint64_t low, const uint64_t high) {
		return low + engine() % (high - low + 1);
	}

	BNCH_SWT_NOINLINE void append_gap(const uint64_t count) {
		lhs.insert(lhs.end(), count, needle);
		rhs.insert(rhs.end(), count, static_cast<uint8_t>('#'));
	}

	BNCH_SWT_NOINLINE void append_span(const uint64_t length) {
		append_gap(between(1, 16));
		cases.emplace_back(span_case{ lhs.size(), length });
		for (uint64_t x = 0; x < length; ++x) {
			const uint8_t letter{ static_cast<uint8_t>('a' + engine() % 26) };
			lhs.emplace_back(letter);
			rhs.emplace_back(letter);
		}
	}
};

enum class event_kind : uint8_t {
	never,
	random_position,
};

template<uint64_t min_length, uint64_t max_length, event_kind kind> struct span_builder {
	static constexpr uint64_t target_bytes{ 131072 };

	BNCH_SWT_NOINLINE static span_data impl() {
		const uint64_t case_count{ std::clamp<uint64_t>(target_bytes / ((min_length + max_length) / 2), 64, 16384) };
		span_data data{};
		for (uint64_t x = 0; x < case_count; ++x) {
			const uint64_t length{ data.between(min_length, max_length) };
			data.append_span(length);
			uint64_t visited{ length };
			if constexpr (kind == event_kind::random_position) {
				const uint64_t position{ data.between(0, length - 1) };
				data.lhs[data.cases.back().offset + position] = needle;
				visited										  = position + 1;
			}
			data.byte_count += visited;
		}
		data.append_gap(64);
		return data;
	}
};

struct case_shuffler {
	BNCH_SWT_NOINLINE static void impl(span_data& data) {
		std::shuffle(data.cases.begin(), data.cases.end(), data.engine);
	}
};

template<typename kernel_type> struct comparison_runner {
	BNCH_SWT_HOST static void before(span_data& data) {
		case_shuffler::impl(data);
	}

	BNCH_SWT_HOST static uint64_t impl(span_data& data) {
		const uint8_t* const lhs{ data.lhs.data() };
		const uint8_t* const rhs{ data.rhs.data() };
		uint64_t matches{};
		for (const span_case& entry: data.cases) {
			matches += kernel_type::impl(lhs + entry.offset, rhs + entry.offset, entry.length) ? 1u : 0u;
		}
		benchmarksuite::do_not_optimize_away(matches);
		return data.byte_count;
	}
};

template<typename kernel_type> struct memchar_runner {
	BNCH_SWT_HOST static void before(span_data& data) {
		case_shuffler::impl(data);
	}

	BNCH_SWT_HOST static uint64_t impl(span_data& data) {
		const uint8_t* const lhs{ data.lhs.data() };
		uint64_t positions{};
		for (const span_case& entry: data.cases) {
			const uint8_t* const found{ kernel_type::impl(lhs + entry.offset, entry.length) };
			positions += found != nullptr ? static_cast<uint64_t>(found - lhs) : 1u;
		}
		benchmarksuite::do_not_optimize_away(positions);
		return data.byte_count;
	}
};

struct kernel_verifier {
	static constexpr uint64_t max_length{ 300 };
	static constexpr uint64_t guard{ 64 };

	template<typename kernel_type> BNCH_SWT_NOINLINE static uint64_t comparison_failures() {
		uint64_t failures{};
		for (uint64_t length = 0; length <= max_length; ++length) {
			std::vector<uint8_t> lhs(length + guard * 2, static_cast<uint8_t>('l'));
			std::vector<uint8_t> rhs(length + guard * 2, static_cast<uint8_t>('r'));
			for (uint64_t x = 0; x < length; ++x) {
				lhs[guard + x] = static_cast<uint8_t>('a' + x % 26);
				rhs[guard + x] = lhs[guard + x];
			}
			failures += kernel_type::impl(lhs.data() + guard, rhs.data() + guard, length) ? 0u : 1u;
			for (uint64_t x = 0; x < length; ++x) {
				rhs[guard + x] ^= 0x80u;
				failures += kernel_type::impl(lhs.data() + guard, rhs.data() + guard, length) ? 1u : 0u;
				rhs[guard + x] ^= 0x80u;
			}
		}
		return failures;
	}

	static constexpr uint64_t page_size{ 4096 };
	static constexpr uint64_t edge_length{ 32 };
	static constexpr uint64_t edge_reach{ 40 };

	struct page_buffer {
		std::vector<uint8_t> storage;
		uint8_t* edge{};

		BNCH_SWT_NOINLINE explicit page_buffer(const uint8_t fill) : storage(page_size * 3, fill) {
			edge = storage.data() + page_size * 2 - (std::bit_cast<uint64_t>(storage.data()) & (page_size - 1));
		}
	};

	template<typename kernel_type> BNCH_SWT_NOINLINE static uint64_t comparison_edge_failures() {
		uint64_t failures{};
		for (uint64_t reach = 0; reach <= edge_reach; ++reach) {
			for (uint64_t length = 0; length <= edge_length; ++length) {
				page_buffer lhs{ 'l' };
				page_buffer rhs{ 'r' };
				uint8_t* const lhs_start{ lhs.edge - reach };
				uint8_t* const rhs_start{ rhs.edge - (edge_reach - reach) };
				std::fill_n(lhs_start, length, static_cast<uint8_t>('a'));
				std::fill_n(rhs_start, length, static_cast<uint8_t>('a'));
				failures += kernel_type::impl(lhs_start, rhs_start, length) ? 0u : 1u;
				for (uint64_t x = 0; x < length; ++x) {
					rhs_start[x] ^= 0x01u;
					failures += kernel_type::impl(lhs_start, rhs_start, length) ? 1u : 0u;
					rhs_start[x] ^= 0x01u;
				}
			}
		}
		return failures;
	}

	template<typename kernel_type> BNCH_SWT_NOINLINE static uint64_t memchar_edge_failures() {
		uint64_t failures{};
		for (uint64_t reach = 0; reach <= edge_reach; ++reach) {
			for (uint64_t length = 0; length <= edge_length; ++length) {
				page_buffer data{ needle };
				uint8_t* const start{ data.edge - reach };
				std::fill_n(start, length, static_cast<uint8_t>('a'));
				failures += kernel_type::impl(start, length) == nullptr ? 0u : 1u;
				for (uint64_t x = length; x > 0; --x) {
					start[x - 1] = needle;
					failures += kernel_type::impl(start, length) == start + x - 1 ? 0u : 1u;
				}
			}
		}
		return failures;
	}

	template<typename kernel_type> BNCH_SWT_NOINLINE static uint64_t memchar_failures() {
		uint64_t failures{};
		for (uint64_t length = 0; length <= max_length; ++length) {
			std::vector<uint8_t> data(length + guard * 2, needle);
			const uint8_t* const start{ data.data() + guard };
			for (uint64_t x = 0; x < length; ++x) {
				data[guard + x] = static_cast<uint8_t>(needle + 1 + x % 2 * 0x7Fu);
			}
			failures += kernel_type::impl(start, length) == nullptr ? 0u : 1u;
			for (uint64_t x = length; x > 0; --x) {
				data[guard + x - 1] = needle;
				failures += kernel_type::impl(start, length) == start + x - 1 ? 0u : 1u;
			}
		}
		return failures;
	}

	BNCH_SWT_NOINLINE static bool report(std::string_view name, const uint64_t failures) {
		std::cout << "verify " << name << ": " << (failures == 0 ? "ok" : "MISMATCH") << " (failures " << failures << ")" << std::endl;
		return failures == 0;
	}

	BNCH_SWT_NOINLINE static bool impl() {
		bool valid{ true };
		valid = report("comparison jsonifier-current", comparison_failures<current_comparison>()) && valid;
		valid = report("comparison jsonifier-per-isa", comparison_failures<per_isa_comparison>()) && valid;
		valid = report("comparison jsonifier-per-isa at page edges", comparison_edge_failures<per_isa_comparison>()) && valid;
		valid = report("comparison jsonifier-branchy", comparison_failures<branchy_comparison>()) && valid;
		valid = report("memchar jsonifier-current", memchar_failures<current_memchar>()) && valid;
		valid = report("memchar jsonifier-per-isa", memchar_failures<per_isa_memchar>()) && valid;
		valid = report("memchar jsonifier-per-isa at page edges", memchar_edge_failures<per_isa_memchar>()) && valid;
		valid = report("memchar jsonifier-branchy", memchar_failures<branchy_memchar>()) && valid;
#if JSONIFIER_AVX512
		valid = report("comparison jsonifier-masked32", comparison_failures<masked32_comparison>()) && valid;
		valid = report("comparison jsonifier-masked32 at page edges", comparison_edge_failures<masked32_comparison>()) && valid;
		valid = report("memchar jsonifier-masked32", memchar_failures<masked32_memchar>()) && valid;
		valid = report("memchar jsonifier-masked32 at page edges", memchar_edge_failures<masked32_memchar>()) && valid;
#endif
		return valid;
	}
};

using stage_type = benchmarksuite::benchmark_stage<"memchar-comparison", config>;

template<uint64_t min_length, uint64_t max_length> struct length_class {
	template<benchmarksuite::string_literal test_name, event_kind kind> BNCH_SWT_NOINLINE static void run_comparison() {
		span_data data{ span_builder<min_length, max_length, kind>::impl() };
		stage_type::run_benchmark<test_name, "std::memcmp", comparison_runner<std_comparison>>(data);
		stage_type::run_benchmark<test_name, "jsonifier-current", comparison_runner<current_comparison>>(data);
		stage_type::run_benchmark<test_name, "jsonifier-per-isa", comparison_runner<per_isa_comparison>>(data);
		stage_type::run_benchmark<test_name, "jsonifier-branchy", comparison_runner<branchy_comparison>>(data);
#if JSONIFIER_AVX512
		stage_type::run_benchmark<test_name, "jsonifier-masked32", comparison_runner<masked32_comparison>>(data);
#endif
		std::cout << stage_type::get_test_results(test_name.operator std::string_view()).to_markdown() << std::endl;
	}

	template<benchmarksuite::string_literal test_name, event_kind kind> BNCH_SWT_NOINLINE static void run_memchar() {
		span_data data{ span_builder<min_length, max_length, kind>::impl() };
		stage_type::run_benchmark<test_name, "std::memchr", memchar_runner<std_memchar>>(data);
		stage_type::run_benchmark<test_name, "jsonifier-current", memchar_runner<current_memchar>>(data);
		stage_type::run_benchmark<test_name, "jsonifier-per-isa", memchar_runner<per_isa_memchar>>(data);
		stage_type::run_benchmark<test_name, "jsonifier-branchy", memchar_runner<branchy_memchar>>(data);
#if JSONIFIER_AVX512
		stage_type::run_benchmark<test_name, "jsonifier-masked32", memchar_runner<masked32_memchar>>(data);
#endif
		std::cout << stage_type::get_test_results(test_name.operator std::string_view()).to_markdown() << std::endl;
	}
};

int32_t main() {
	benchmarksuite::pin_for_benchmark();
	std::cout << "jsonifier: " << jsonifier::cpuArchName << std::endl;
	if (!key_compares::run_all()) {
		return 1;
	}
	std::cout << key_compares::stage_type::get_all_results().to_csv() << std::endl;
	if (!kernel_verifier::impl() || !key_lookups::run_all()) {
		return 1;
	}
	std::cout << key_lookups::stage_type::get_all_results().to_csv() << std::endl;
	length_class<1, 7>::run_comparison<"comparison-equal-1-7", event_kind::never>();
	length_class<8, 15>::run_comparison<"comparison-equal-8-15", event_kind::never>();
	length_class<16, 31>::run_comparison<"comparison-equal-16-31", event_kind::never>();
	length_class<32, 63>::run_comparison<"comparison-equal-32-63", event_kind::never>();
	length_class<64, 255>::run_comparison<"comparison-equal-64-255", event_kind::never>();
	length_class<256, 4096>::run_comparison<"comparison-equal-256-4096", event_kind::never>();
	length_class<1, 64>::run_comparison<"comparison-equal-1-64", event_kind::never>();
	length_class<1, 7>::run_comparison<"comparison-mismatch-1-7", event_kind::random_position>();
	length_class<8, 15>::run_comparison<"comparison-mismatch-8-15", event_kind::random_position>();
	length_class<16, 31>::run_comparison<"comparison-mismatch-16-31", event_kind::random_position>();
	length_class<32, 63>::run_comparison<"comparison-mismatch-32-63", event_kind::random_position>();
	length_class<64, 255>::run_comparison<"comparison-mismatch-64-255", event_kind::random_position>();
	length_class<256, 4096>::run_comparison<"comparison-mismatch-256-4096", event_kind::random_position>();
	length_class<1, 64>::run_comparison<"comparison-mismatch-1-64", event_kind::random_position>();
	length_class<1, 7>::run_memchar<"memchar-absent-1-7", event_kind::never>();
	length_class<8, 15>::run_memchar<"memchar-absent-8-15", event_kind::never>();
	length_class<16, 31>::run_memchar<"memchar-absent-16-31", event_kind::never>();
	length_class<32, 63>::run_memchar<"memchar-absent-32-63", event_kind::never>();
	length_class<64, 255>::run_memchar<"memchar-absent-64-255", event_kind::never>();
	length_class<256, 4096>::run_memchar<"memchar-absent-256-4096", event_kind::never>();
	length_class<1, 64>::run_memchar<"memchar-absent-1-64", event_kind::never>();
	length_class<1, 7>::run_memchar<"memchar-found-1-7", event_kind::random_position>();
	length_class<8, 15>::run_memchar<"memchar-found-8-15", event_kind::random_position>();
	length_class<16, 31>::run_memchar<"memchar-found-16-31", event_kind::random_position>();
	length_class<32, 63>::run_memchar<"memchar-found-32-63", event_kind::random_position>();
	length_class<64, 255>::run_memchar<"memchar-found-64-255", event_kind::random_position>();
	length_class<256, 4096>::run_memchar<"memchar-found-256-4096", event_kind::random_position>();
	length_class<1, 64>::run_memchar<"memchar-found-1-64", event_kind::random_position>();
	std::cout << stage_type::get_all_results().to_csv() << std::endl;
	return 0;
}

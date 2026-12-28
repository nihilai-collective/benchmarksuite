/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * vs-lemire-serialize/main.cpp
 */

#include <benchmarksuite>
#include <jsonifier>
#include <champagne_lemire.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

inline constexpr uint64_t max_chars_per_value{ 32 };
inline constexpr uint64_t uint_test_count{ 200 };
inline constexpr uint64_t shuffled_copies{ 500 };

inline std::vector<char> json_buffer{};
inline std::vector<std::string> value_strings{};

struct jsonifier_writer {
	BNCH_SWT_HOST static char* write(char* out, const uint64_t value) noexcept {
		uint8_t* const start{ reinterpret_cast<uint8_t*>(out) };
		return out + (jsonifier::internal::to_chars<uint64_t>::impl(start, value) - start);
	}
};

struct std_writer {
	BNCH_SWT_HOST static char* write(char* out, const uint64_t value) noexcept {
		return std::to_chars(out, out + max_chars_per_value, value).ptr;
	}
};

template<typename writer_type> struct json_array_layout {
	BNCH_SWT_HOST static uint64_t impl(const std::vector<uint64_t>& values) {
		char* const start{ json_buffer.data() };
		char* out{ start };
		for (const uint64_t value: values) {
			out	 = writer_type::write(out, value);
			*out = ',';
			++out;
		}
		benchmarksuite::do_not_optimize_away(json_buffer);
		return static_cast<uint64_t>(out - start);
	}
};

template<typename writer_type> struct string_layout {
	BNCH_SWT_HOST static uint64_t impl(const std::vector<uint64_t>& values) {
		uint64_t bytes{};
		for (uint64_t x = 0; x < values.size(); x += uint_test_count) {
			for (uint64_t y = 0; y < uint_test_count; ++y) {
				char* const start{ value_strings[y].data() };
				bytes += static_cast<uint64_t>(writer_type::write(start, values[x + y]) - start);
				benchmarksuite::do_not_optimize_away(value_strings[y]);
			}
		}
		return bytes;
	}
};

#if defined(CHAMPAGNE_LEMIRE_AVX512) && CHAMPAGNE_LEMIRE_AVX512

template<Variant variant> struct champagne_lemire_writer {
	BNCH_SWT_HOST static char* write(char* out, const uint64_t value) noexcept {
		return out + avx512_to_chars<variant>(value, out);
	}
};

using homogeneous_writer   = champagne_lemire_writer<Variant::Homogeneous>;
using heterogeneous_writer = champagne_lemire_writer<Variant::Heterogeneous>;

struct variant_detector {
	BNCH_SWT_HOST static bool is_homogeneous(const std::vector<uint64_t>& values) noexcept {
		std::array<uint64_t, 21> lengths{};
		const uint64_t sample_size{ values.size() / 100 };
		for (uint64_t x = 0; x < sample_size; ++x) {
			++lengths[static_cast<uint64_t>(fast_digit_count(values[x]))];
		}
		return static_cast<double>(*std::max_element(lengths.begin(), lengths.end())) >= 0.95 * static_cast<double>(sample_size);
	}
};

template<template<typename> typename layout_type> struct champagne_lemire_auto {
	BNCH_SWT_HOST static uint64_t impl(const std::vector<uint64_t>& values) {
		return variant_detector::is_homogeneous(values) ? layout_type<homogeneous_writer>::impl(values) : layout_type<heterogeneous_writer>::impl(values);
	}
};

#endif

struct dataset_loader {
	static std::vector<uint64_t> impl() {
		static constexpr std::string_view start_tag{ "[START]" };
		static constexpr std::string_view end_tag{ "[END]" };
		std::ifstream stream{ BNCH_SWT_UINT_TEST_PATH, std::ios::binary };
		const std::string text{ std::istreambuf_iterator<char>{ stream }, std::istreambuf_iterator<char>{} };
		std::vector<uint64_t> values{};
		for (uint64_t start{ text.find(start_tag) }; start != std::string::npos; start = text.find(start_tag, start)) {
			start += start_tag.size();
			const uint64_t end{ text.find(end_tag, start) };
			uint64_t value{};
			if (end == std::string::npos || std::from_chars(text.data() + start, text.data() + end, value).ptr != text.data() + end) {
				std::cerr << "Malformed value in " << BNCH_SWT_UINT_TEST_PATH << std::endl;
				std::exit(1);
			}
			values.emplace_back(value);
		}
		if (values.size() != uint_test_count) {
			std::cerr << "Expected " << uint_test_count << " values, found " << values.size() << std::endl;
			std::exit(1);
		}
		return values;
	}
};

struct shuffled_dataset {
	static uint64_t random_with_digits(std::mt19937_64& engine, const uint64_t digits) {
		uint64_t lowest{ 1 };
		for (uint64_t x = 1; x < digits; ++x) {
			lowest *= 10;
		}
		const uint64_t highest{ digits == 20 ? std::numeric_limits<uint64_t>::max() : lowest * 9 + (lowest - 1) };
		const uint64_t first{ digits == 1 ? 0 : lowest };
		return first + engine() % (highest - first + 1);
	}

	static std::vector<uint64_t> impl(const std::vector<uint64_t>& source) {
		std::mt19937_64 engine{ 0x5eedULL };
		std::vector<uint64_t> values{};
		values.reserve(source.size() * shuffled_copies);
		for (uint64_t x = 0; x < shuffled_copies; ++x) {
			for (const uint64_t value: source) {
				values.emplace_back(random_with_digits(engine, std::to_string(value).size()));
			}
		}
		for (uint64_t x = values.size() - 1; x > 0; --x) {
			std::swap(values[x], values[engine() % (x + 1)]);
		}
		return values;
	}
};

struct digit_histogram {
	static void print(const std::string_view name, const std::vector<uint64_t>& values) {
		std::array<uint64_t, 21> lengths{};
		for (const uint64_t value: values) {
			++lengths[std::to_string(value).size()];
		}
		std::cout << name << ": " << values.size() << " values, digit counts:";
		for (uint64_t x = 1; x < lengths.size(); ++x) {
			if (lengths[x] != 0) {
				std::cout << ' ' << x << '=' << lengths[x];
			}
		}
		std::cout << std::endl;
	}
};

template<typename writer_type> struct correctness_checker {
	static void check(const std::string_view name, const uint64_t value) {
		std::array<char, 128> buffer{};
		char* const start{ buffer.data() + 32 };
		const char* const end{ writer_type::write(start, value) };
		if (std::string_view{ start, static_cast<uint64_t>(end - start) } != std::to_string(value)) {
			std::cerr << name << " wrote the wrong digits for " << value << std::endl;
			std::exit(1);
		}
	}

	static void impl(const std::string_view name, const std::vector<uint64_t>& values, const std::vector<uint64_t>& shuffled) {
		uint64_t checked{};
		for (const auto* dataset: { &values, &shuffled }) {
			for (const uint64_t value: *dataset) {
				check(name, value);
				++checked;
			}
		}
		for (uint64_t power{ 1 };; power *= 10) {
			check(name, power - 1);
			check(name, power);
			check(name, power + 1);
			if (power == 10000000000000000000ULL) {
				break;
			}
		}
		check(name, std::numeric_limits<uint64_t>::max());
		std::mt19937_64 engine{ 0x5eedULL };
		for (uint64_t x = 0; x < 2000000; ++x) {
			check(name, engine() >> (engine() % 64));
			++checked;
		}
		std::cout << name << ": " << checked << " values correct" << std::endl;
	}
};

using stage_type = benchmarksuite::benchmark_stage<"vs-lemire-serialize", benchmarksuite::stage_config_data{ .max_iteration_count = 100000, .max_time_in_s = 5, .include_non_converged_results = true }>;

template<benchmarksuite::string_literal test_name, template<typename> typename layout_type> struct test_runner {
	static void impl(const std::vector<uint64_t>& values) {
		stage_type::run_benchmark<test_name, "jsonifier", layout_type<jsonifier_writer>>(values);
#if defined(CHAMPAGNE_LEMIRE_AVX512) && CHAMPAGNE_LEMIRE_AVX512
		stage_type::run_benchmark<test_name, "champagne-lemire (homogeneous)", layout_type<homogeneous_writer>>(values);
		stage_type::run_benchmark<test_name, "champagne-lemire (heterogeneous)", layout_type<heterogeneous_writer>>(values);
		stage_type::run_benchmark<test_name, "champagne-lemire (auto)", champagne_lemire_auto<layout_type>>(values);
#endif
		stage_type::run_benchmark<test_name, "std::to_chars", layout_type<std_writer>>(values);
		std::cout << "### " << test_name.operator std::string_view() << "\n" << stage_type::get_test_results(test_name.operator std::string_view()).to_markdown() << std::endl;
	}
};

int32_t main() {
	const std::vector<uint64_t> values{ dataset_loader::impl() };
	const std::vector<uint64_t> shuffled{ shuffled_dataset::impl(values) };
	digit_histogram::print("Uint64 Test", values);
	digit_histogram::print("Uint64 Test Shuffled", shuffled);
	json_buffer.resize((shuffled.size() + 2) * max_chars_per_value);
	value_strings.assign(uint_test_count, std::string(max_chars_per_value, '\0'));

	correctness_checker<jsonifier_writer>::impl("jsonifier", values, shuffled);
#if defined(CHAMPAGNE_LEMIRE_AVX512) && CHAMPAGNE_LEMIRE_AVX512
	correctness_checker<homogeneous_writer>::impl("champagne-lemire (homogeneous)", values, shuffled);
	correctness_checker<heterogeneous_writer>::impl("champagne-lemire (heterogeneous)", values, shuffled);
#else
	std::cout << "champagne-lemire: skipped, this build has no AVX-512 IFMA and VBMI" << std::endl;
#endif

	benchmarksuite::pin_for_benchmark();
	test_runner<"Uint64 Test (JSON Array)", json_array_layout>::impl(values);
	test_runner<"Uint64 Test (Pre-Sized Strings)", string_layout>::impl(values);
	test_runner<"Uint64 Test Shuffled (JSON Array)", json_array_layout>::impl(shuffled);
	test_runner<"Uint64 Test Shuffled (Pre-Sized Strings)", string_layout>::impl(shuffled);
	std::cout << stage_type::get_all_results().to_csv() << std::endl;
	return 0;
}

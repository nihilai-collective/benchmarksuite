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
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <string>
#include <string_view>
#include <vector>

inline constexpr uint64_t max_chars_per_value{ 32 };

inline std::vector<char> json_buffer{};
alignas(64) inline char value_buffer[128]{};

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

template<typename writer_type> struct single_buffer_layout {
	BNCH_SWT_HOST static uint64_t impl(const std::vector<uint64_t>& values) {
		uint64_t bytes{};
		for (const uint64_t value: values) {
			bytes += static_cast<uint64_t>(writer_type::write(value_buffer, value) - value_buffer);
			benchmarksuite::do_not_optimize_away(value_buffer);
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
	static uint64_t shortest_digits(const double value) {
		std::array<char, 64> text{};
		const char* const end{ std::to_chars(text.data(), text.data() + text.size(), std::abs(value), std::chars_format::scientific).ptr };
		uint64_t digits{};
		for (const char* current{ text.data() }; current != end && *current != 'e'; ++current) {
			if (*current != '.') {
				digits = digits * 10 + static_cast<uint64_t>(*current - '0');
			}
		}
		return digits;
	}

	static std::vector<uint64_t> impl(const std::string_view file_name) {
		std::ifstream stream{ std::filesystem::path{ BNCH_SWT_FLOAT_CORPUS_DIR } / file_name };
		std::vector<uint64_t> values{};
		std::string line{};
		while (std::getline(stream, line)) {
			double value{};
			if (std::from_chars(line.data(), line.data() + line.size(), value).ec == std::errc{} && std::isfinite(value)) {
				values.emplace_back(shortest_digits(value));
			}
		}
		if (values.empty()) {
			std::cerr << "No values loaded from " << file_name << std::endl;
			std::exit(1);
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

	static void impl(const std::string_view name, const std::vector<std::vector<uint64_t>>& datasets) {
		uint64_t checked{};
		for (const auto& values: datasets) {
			for (const uint64_t value: values) {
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

using stage_type = benchmarksuite::benchmark_stage<"vs-lemire-serialize", benchmarksuite::stage_config_data{ .max_time_in_s = 3, .include_non_converged_results = true }>;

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

template<benchmarksuite::string_literal name> struct dataset_runner {
	static void impl(const std::vector<uint64_t>& values) {
		test_runner<name + " (JSON Array)", json_array_layout>::impl(values);
		test_runner<name + " (Single Buffer)", single_buffer_layout>::impl(values);
	}
};

int32_t main() {
	static constexpr std::array<std::string_view, 4> file_names{ "canada.txt", "canada_short.txt", "mesh.txt", "marine_ik.txt" };
	std::vector<std::vector<uint64_t>> datasets{};
	uint64_t largest{};
	for (const std::string_view file_name: file_names) {
		datasets.emplace_back(dataset_loader::impl(file_name));
		digit_histogram::print(file_name, datasets.back());
		largest = std::max<uint64_t>(largest, datasets.back().size());
	}
	json_buffer.resize((largest + 2) * max_chars_per_value);

	correctness_checker<jsonifier_writer>::impl("jsonifier", datasets);
#if defined(CHAMPAGNE_LEMIRE_AVX512) && CHAMPAGNE_LEMIRE_AVX512
	correctness_checker<homogeneous_writer>::impl("champagne-lemire (homogeneous)", datasets);
	correctness_checker<heterogeneous_writer>::impl("champagne-lemire (heterogeneous)", datasets);
#else
	std::cout << "champagne-lemire: skipped, this build has no AVX-512 IFMA and VBMI" << std::endl;
#endif

	benchmarksuite::pin_for_benchmark();
	dataset_runner<"Canada">::impl(datasets[0]);
	dataset_runner<"Canada Short">::impl(datasets[1]);
	dataset_runner<"Mesh">::impl(datasets[2]);
	dataset_runner<"Marine IK">::impl(datasets[3]);
	std::cout << stage_type::get_all_results().to_csv() << std::endl;
	return 0;
}

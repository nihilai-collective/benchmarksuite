/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * src/main.cpp
 */

#include <benchmarksuite>
#include <glaze/util/atoi.hpp>
#include <simdjson.h>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

struct number_dataset {
	std::vector<uint64_t> expected;
	std::vector<uint64_t> offsets;
	std::string buffer;
	uint64_t count{};
};

static constexpr uint64_t number_count{ 1ull << 20 };
static constexpr uint64_t padding_size{ 64 };

inline uint64_t random_with_digits(std::mt19937_64& engine, uint64_t digits) {
	static constexpr uint64_t pow10[]{ 1ull, 10ull, 100ull, 1000ull, 10000ull, 100000ull, 1000000ull, 10000000ull, 100000000ull, 1000000000ull, 10000000000ull,
		100000000000ull, 1000000000000ull, 10000000000000ull, 100000000000000ull, 1000000000000000ull, 10000000000000000ull, 100000000000000000ull,
		1000000000000000000ull, 10000000000000000000ull };
	if (digits == 1) {
		return engine() % 10;
	}
	const uint64_t low  = pow10[digits - 1];
	const uint64_t span = digits == 20 ? std::numeric_limits<uint64_t>::max() - low : pow10[digits] - low;
	return low + engine() % span;
}

inline number_dataset make_dataset(uint64_t min_digits, uint64_t max_digits, uint64_t seed) {
	number_dataset data{};
	std::mt19937_64 engine{ seed };
	std::uniform_int_distribution<uint64_t> digit_dist{ min_digits, max_digits };
	data.expected.reserve(number_count);
	data.offsets.reserve(number_count);
	for (uint64_t x = 0; x < number_count; ++x) {
		const uint64_t value = random_with_digits(engine, digit_dist(engine));
		data.expected.emplace_back(value);
		data.offsets.emplace_back(data.buffer.size());
		data.buffer += std::to_string(value);
		data.buffer += ',';
	}
	data.count = number_count;
	data.buffer.append(padding_size, '\0');
	return data;
}

struct glaze_parse {
	BNCH_SWT_HOST static uint64_t impl(const number_dataset& data) {
		uint64_t sum{};
		for (uint64_t x = 0; x < data.count; ++x) {
			const char* iter = data.buffer.data() + data.offsets[x];
			uint64_t value{};
			if (!glz::atoi(value, iter)) [[unlikely]] {
				std::abort();
			}
			sum += value;
		}
		benchmarksuite::do_not_optimize_away(sum);
		return data.buffer.size() - padding_size;
	}
};

struct simdjson_parse {
	BNCH_SWT_HOST static uint64_t impl(const number_dataset& data) {
		uint64_t sum{};
		for (uint64_t x = 0; x < data.count; ++x) {
			const uint8_t* iter = reinterpret_cast<const uint8_t*>(data.buffer.data()) + data.offsets[x];
			const auto result   = simdjson::SIMDJSON_BUILTIN_IMPLEMENTATION::numberparsing::parse_unsigned(iter);
			if (result.error()) [[unlikely]] {
				std::abort();
			}
			sum += result.value_unsafe();
		}
		benchmarksuite::do_not_optimize_away(sum);
		return data.buffer.size() - padding_size;
	}
};

inline bool validate(const number_dataset& data) {
	for (uint64_t x = 0; x < data.count; ++x) {
		const char* glaze_iter = data.buffer.data() + data.offsets[x];
		uint64_t glaze_value{};
		if (!glz::atoi(glaze_value, glaze_iter) || glaze_value != data.expected[x]) {
			return false;
		}
		const auto sj_result = simdjson::SIMDJSON_BUILTIN_IMPLEMENTATION::numberparsing::parse_unsigned(reinterpret_cast<const uint8_t*>(data.buffer.data()) + data.offsets[x]);
		if (sj_result.error() || sj_result.value_unsafe() != data.expected[x]) {
			return false;
		}
	}
	return true;
}

int32_t main() {
	using stage_type = benchmarksuite::benchmark_stage<"glaze-vs-simdjson-uint64", benchmarksuite::stage_config_data{ .max_time_in_s = 5 }>;
	benchmarksuite::pin_for_benchmark();
	const number_dataset short_data = make_dataset(1, 7, 0x5eed0001);
	const number_dataset long_data  = make_dataset(8, 20, 0x5eed0002);
	const number_dataset mixed_data = make_dataset(1, 20, 0x5eed0003);
	if (!validate(short_data) || !validate(long_data) || !validate(mixed_data)) {
		std::cerr << "validation failed" << std::endl;
		return 1;
	}
	stage_type::run_benchmark<"uint64-1-to-7-digits", "glaze", glaze_parse>(short_data);
	stage_type::run_benchmark<"uint64-1-to-7-digits", "simdjson", simdjson_parse>(short_data);
	stage_type::run_benchmark<"uint64-8-to-20-digits", "glaze", glaze_parse>(long_data);
	stage_type::run_benchmark<"uint64-8-to-20-digits", "simdjson", simdjson_parse>(long_data);
	stage_type::run_benchmark<"uint64-1-to-20-digits", "glaze", glaze_parse>(mixed_data);
	stage_type::run_benchmark<"uint64-1-to-20-digits", "simdjson", simdjson_parse>(mixed_data);
	for (const auto& test: stage_type::get_finished_tests()) {
		std::cout << test.to_markdown() << std::endl;
	}
	std::cout << stage_type::get_all_results().to_csv() << std::endl;
	return 0;
}

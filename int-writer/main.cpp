/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * int-writer/main.cpp
 */

#include <benchmarksuite>
#include <int_writer>
#include <simdjson.h>
#include <charconv>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#if INT_WRITER_CI_RUN
inline constexpr double convergence_threshold{ 5.0 };
inline constexpr double rse_threshold{ 10.0 };
#else
inline constexpr double convergence_threshold{ 2.5 };
inline constexpr double rse_threshold{ 5.0 };
#endif

#if defined(NDEBUG)
inline constexpr uint64_t measured_iteration_count{ 100 };
inline constexpr uint64_t max_iteration_count{ 100000 };
#else
inline constexpr uint64_t measured_iteration_count{ 20 };
inline constexpr uint64_t max_iteration_count{ 100 };
#endif

inline constexpr benchmarksuite::stage_config_data config{ .measured_iteration_count = measured_iteration_count,
	.max_iteration_count															 = max_iteration_count,
	.convergence_threshold															 = convergence_threshold,
	.max_time_in_s																	 = 5,
	.rse_threshold																	 = rse_threshold,
	.clear_cpu_caches_before_iterations												 = true,
	.include_non_converged_results													 = true };

template<typename value_type> struct corpus_loader {
	static std::vector<value_type> impl(const std::string& file_name) {
		std::ifstream file{ std::string{ INT_WRITER_CORPUS_PATH } + file_name, std::ios::binary };
		std::stringstream stream{};
		stream << file.rdbuf();
		const std::string contents{ stream.str() };
		static constexpr std::string_view start_tag{ "[START]" };
		static constexpr std::string_view end_tag{ "[END]" };
		std::vector<value_type> values{};
		size_t position{};
		while ((position = contents.find(start_tag, position)) != std::string::npos) {
			position += start_tag.size();
			const size_t end_position = contents.find(end_tag, position);
			value_type value{};
			std::from_chars(contents.data() + position, contents.data() + end_position, value);
			values.emplace_back(value);
			position = end_position;
		}
		return values;
	}
};

template<typename value_type> struct random_length_generator {
	static std::vector<value_type> impl(size_t count) {
		std::mt19937_64 engine{ 0x5eed5eed5eed5eedull };
		std::vector<value_type> values{};
		values.reserve(count);
		for (size_t x = 0; x < count; ++x) {
			const uint64_t digit_count = 1 + engine() % 20;
			uint64_t ceiling{ 1 };
			for (uint64_t y = 0; y < digit_count && ceiling <= std::numeric_limits<uint64_t>::max() / 10; ++y) {
				ceiling *= 10;
			}
			uint64_t magnitude = digit_count >= 20 ? engine() : engine() % ceiling;
			if constexpr (std::is_signed_v<value_type>) {
				magnitude &= 0x7FFFFFFFFFFFFFFFull;
				values.emplace_back((engine() & 1) ? -static_cast<value_type>(magnitude) : static_cast<value_type>(magnitude));
			} else {
				values.emplace_back(static_cast<value_type>(magnitude));
			}
		}
		return values;
	}
};

template<typename value_type> struct writer_state {
	std::vector<value_type> values{};
	std::vector<char> buffer{};

	explicit writer_state(std::vector<value_type> values_new) : values{ std::move(values_new) }, buffer(values.size() * 24 + 64) {
	}
};

struct rtc_u64 {
	BNCH_SWT_HOST static uint64_t impl(writer_state<uint64_t>& state) {
		char* out = state.buffer.data();
		for (const uint64_t value: state.values) {
			out = int_writer::write_u64::impl(out, value);
		}
		benchmarksuite::do_not_optimize_away(state.buffer.data());
		return static_cast<uint64_t>(out - state.buffer.data());
	}
};

struct simdjson_u64 {
	BNCH_SWT_HOST static uint64_t impl(writer_state<uint64_t>& state) {
		char* out = state.buffer.data();
		for (const uint64_t value: state.values) {
			out = simdjson::internal::write_uint(out, value);
		}
		benchmarksuite::do_not_optimize_away(state.buffer.data());
		return static_cast<uint64_t>(out - state.buffer.data());
	}
};

struct rtc_i64 {
	BNCH_SWT_HOST static uint64_t impl(writer_state<int64_t>& state) {
		char* out = state.buffer.data();
		for (const int64_t value: state.values) {
			out = int_writer::write_i64::impl(out, value);
		}
		benchmarksuite::do_not_optimize_away(state.buffer.data());
		return static_cast<uint64_t>(out - state.buffer.data());
	}
};

struct simdjson_i64 {
	BNCH_SWT_HOST static uint64_t impl(writer_state<int64_t>& state) {
		char* out = state.buffer.data();
		for (const int64_t value: state.values) {
			const bool negative	   = value < 0;
			const uint64_t magnitude = negative ? 0ull - static_cast<uint64_t>(value) : static_cast<uint64_t>(value);
			*out				   = '-';
			out += negative;
			out = simdjson::internal::write_uint(out, magnitude);
		}
		benchmarksuite::do_not_optimize_away(state.buffer.data());
		return static_cast<uint64_t>(out - state.buffer.data());
	}
};

template<typename value_type> struct output_verifier {
	static bool impl(const std::vector<value_type>& values) {
		char expected[32]{};
		char actual[64]{};
		for (const value_type value: values) {
			const char* expected_end = std::to_chars(expected, expected + sizeof(expected), value).ptr;
			const char* actual_end{};
			if constexpr (std::is_signed_v<value_type>) {
				actual_end = int_writer::write_i64::impl(actual, value);
			} else {
				actual_end = int_writer::write_u64::impl(actual, value);
			}
			const std::string_view expected_view{ expected, static_cast<size_t>(expected_end - expected) };
			const std::string_view actual_view{ actual, static_cast<size_t>(actual_end - actual) };
			if (expected_view != actual_view) {
				std::cerr << "Mismatch: expected " << expected_view << ", wrote " << actual_view << std::endl;
				return false;
			}
		}
		return true;
	}
};

template<typename value_type> struct edge_values {
	static std::vector<value_type> impl() {
		std::vector<value_type> values{ 0, 1, 9, 10, 99, 100, std::numeric_limits<value_type>::max(), std::numeric_limits<value_type>::min() };
		uint64_t power{ 1 };
		for (uint64_t x = 0; x < 19; ++x) {
			power *= 10;
			for (const uint64_t candidate: { power - 1, power, power + 1 }) {
				values.emplace_back(static_cast<value_type>(candidate));
				if constexpr (std::is_signed_v<value_type>) {
					values.emplace_back(-static_cast<value_type>(candidate));
				}
			}
		}
		return values;
	}
};

int32_t main() {
	const std::vector<uint64_t> uint_corpus{ corpus_loader<uint64_t>::impl("Uint64 Test.json") };
	const std::vector<int64_t> int_corpus{ corpus_loader<int64_t>::impl("Int64 Test.json") };
	const std::vector<uint64_t> uint_random{ random_length_generator<uint64_t>::impl(1ull << 16) };
	const std::vector<int64_t> int_random{ random_length_generator<int64_t>::impl(1ull << 16) };

	if (uint_corpus.empty() || int_corpus.empty()) {
		std::cerr << "Failed to load the int64/uint64 corpus from " << INT_WRITER_CORPUS_PATH << std::endl;
		return 1;
	}
	if (!output_verifier<uint64_t>::impl(uint_corpus) || !output_verifier<int64_t>::impl(int_corpus) || !output_verifier<uint64_t>::impl(uint_random) ||
		!output_verifier<int64_t>::impl(int_random) || !output_verifier<uint64_t>::impl(edge_values<uint64_t>::impl()) ||
		!output_verifier<int64_t>::impl(edge_values<int64_t>::impl())) {
		return 1;
	}

	using stage_type = benchmarksuite::benchmark_stage<"int-writer", config>;
	benchmarksuite::pin_for_benchmark();

	writer_state<uint64_t> uint_corpus_state{ uint_corpus };
	writer_state<int64_t> int_corpus_state{ int_corpus };
	writer_state<uint64_t> uint_random_state{ uint_random };
	writer_state<int64_t> int_random_state{ int_random };

	stage_type::run_benchmark<"Uint64 Corpus Write", "rtc-int-writer", rtc_u64>(uint_corpus_state);
	stage_type::run_benchmark<"Uint64 Corpus Write", "simdjson", simdjson_u64>(uint_corpus_state);
	stage_type::run_benchmark<"Int64 Corpus Write", "rtc-int-writer", rtc_i64>(int_corpus_state);
	stage_type::run_benchmark<"Int64 Corpus Write", "simdjson", simdjson_i64>(int_corpus_state);
	stage_type::run_benchmark<"Uint64 Random Length Write", "rtc-int-writer", rtc_u64>(uint_random_state);
	stage_type::run_benchmark<"Uint64 Random Length Write", "simdjson", simdjson_u64>(uint_random_state);
	stage_type::run_benchmark<"Int64 Random Length Write", "rtc-int-writer", rtc_i64>(int_random_state);
	stage_type::run_benchmark<"Int64 Random Length Write", "simdjson", simdjson_i64>(int_random_state);

	for (const std::string_view test_name: { "Uint64 Corpus Write", "Int64 Corpus Write", "Uint64 Random Length Write", "Int64 Random Length Write" }) {
		std::cout << stage_type::get_test_results(test_name).to_markdown() << std::endl;
	}
	std::cout << stage_type::get_all_results().to_csv() << std::endl;
	return 0;
}

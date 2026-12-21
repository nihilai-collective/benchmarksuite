/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * int-writer/main.cpp
 */

#include <benchmarksuite>
#include <int_writer>
#include <jsonifier>
#include <simdjson.h>
#include <array>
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

inline constexpr uint64_t pod_reused_capacity{ 200 };

template<typename value_type> using pod_reused_array = std::array<value_type, pod_reused_capacity>;

template<typename value_type> struct pod_loader {
	static pod_reused_array<value_type> impl(const std::vector<value_type>& values) {
		pod_reused_array<value_type> result{};
		for (size_t x = 0; x < values.size(); ++x) {
			result[x] = values[x];
		}
		return result;
	}
};

template<typename value_type, uint64_t tree_digits, int_writer::sign_modes sign_mode = int_writer::sign_modes::branchless> struct in_place_writer {
	value_type value;

	BNCH_SWT_HOST size_t operator()(char* __restrict data, size_t) const noexcept {
		if constexpr (std::is_signed_v<value_type>) {
			return static_cast<size_t>(int_writer::write_i64<tree_digits, sign_mode>::impl(data, value) - data);
		} else {
			return static_cast<size_t>(int_writer::write_u64<tree_digits>::impl(data, value) - data);
		}
	}
};

template<uint64_t tree_digits, uint64_t requested_size, int_writer::sign_modes sign_mode = int_writer::sign_modes::branchless> struct rtc_sized_serializer {
	template<typename value_type> [[gnu::flatten]] BNCH_SWT_HOST static void impl(const value_type value, std::string& json_data_out) {
		json_data_out.resize_and_overwrite(requested_size, in_place_writer<value_type, tree_digits, sign_mode>{ value });
	}
};

template<typename value_type> struct raw_buffer_state {
	pod_reused_array<value_type> values{};
	std::array<char, pod_reused_capacity * 24 + 64> buffer{};
	uint64_t count{};
};

template<uint64_t tree_digits, int_writer::sign_modes sign_mode = int_writer::sign_modes::branchless> struct rtc_raw_write {
	template<typename value_type> BNCH_SWT_HOST static uint64_t impl(raw_buffer_state<value_type>& state) {
		char* __restrict out = state.buffer.data();
		for (size_t x = 0; x < state.count; ++x) {
			if constexpr (std::is_signed_v<value_type>) {
				out = int_writer::write_i64<tree_digits, sign_mode>::impl(out, state.values[x]);
			} else {
				out = int_writer::write_u64<tree_digits>::impl(out, state.values[x]);
			}
		}
		benchmarksuite::do_not_optimize_away(state.buffer.data());
		return static_cast<uint64_t>(out - state.buffer.data());
	}
};

struct simdjson_digits_writer {
	int64_t value;

	BNCH_SWT_HOST size_t operator()(char* __restrict data, size_t) const noexcept {
		const bool negative		 = value < 0;
		const uint64_t magnitude = negative ? 0ull - static_cast<uint64_t>(value) : static_cast<uint64_t>(value);
		*data					 = '-';
		return static_cast<size_t>(simdjson::internal::write_uint(data + negative, magnitude) - data);
	}
};

struct rtc_glue_simdjson_digits_serializer {
	BNCH_SWT_HOST static void impl(const int64_t value, std::string& json_data_out) {
		json_data_out.resize_and_overwrite(84, simdjson_digits_writer{ value });
	}
};

struct simdjson_raw_write {
	template<typename value_type> BNCH_SWT_HOST static uint64_t impl(raw_buffer_state<value_type>& state) {
		char* out = state.buffer.data();
		for (size_t x = 0; x < state.count; ++x) {
			if constexpr (std::is_signed_v<value_type>) {
				const int64_t value		 = state.values[x];
				const bool negative		 = value < 0;
				const uint64_t magnitude = negative ? 0ull - static_cast<uint64_t>(value) : static_cast<uint64_t>(value);
				*out					 = '-';
				out += negative;
				out = simdjson::internal::write_uint(out, magnitude);
			} else {
				out = simdjson::internal::write_uint(out, state.values[x]);
			}
		}
		benchmarksuite::do_not_optimize_away(state.buffer.data());
		return static_cast<uint64_t>(out - state.buffer.data());
	}
};

template<uint64_t tree_digits, int_writer::sign_modes sign_mode = int_writer::sign_modes::branchless> struct rtc_serializer {
	template<typename value_type> [[gnu::flatten]] BNCH_SWT_HOST static void impl(const value_type value, std::string& json_data_out) {
		bool fits_inline{};
		if constexpr (std::is_signed_v<value_type>) {
			fits_inline = value > -100000000000000ll && value < 1000000000000000ll;
		} else {
			fits_inline = value < 1000000000000000ull;
		}
		json_data_out.resize_and_overwrite(fits_inline ? 15 : 24, in_place_writer<value_type, tree_digits, sign_mode>{ value });
	}
};

struct jsonifier_counted_exact {
	BNCH_SWT_HOST static void impl(char* __restrict out, uint64_t value, uint64_t count) noexcept {
		uint8_t* __restrict buf = reinterpret_cast<uint8_t*>(out);
		switch (count) {
			case 1:
				*buf = static_cast<uint8_t>(value + '0');
				return;
			case 2:
				std::memcpy(buf, jsonifier::internal::twoDigitData + value, 2);
				return;
			case 3:
				jsonifier::internal::copy3Digits(buf, value);
				return;
			case 4:
				std::memcpy(buf, jsonifier::internal::fourDigitData + value, 4);
				return;
			case 5:
				jsonifier::internal::to_chars_internal<uint64_t, 5ULL>::impl(buf, value);
				return;
			case 6:
				jsonifier::internal::to_chars_internal<uint64_t, 6ULL>::impl(buf, value);
				return;
			case 7:
				jsonifier::internal::to_chars_internal<uint64_t, 7ULL>::impl(buf, value);
				return;
			case 8:
				jsonifier::internal::to_chars_internal<uint64_t, 8ULL>::impl(buf, value);
				return;
			case 9:
				jsonifier::internal::to_chars_internal<uint64_t, 9ULL>::impl(buf, value);
				return;
			case 10:
				jsonifier::internal::to_chars_internal<uint64_t, 10ULL>::impl(buf, value);
				return;
			case 11:
				jsonifier::internal::to_chars_internal<uint64_t, 11ULL>::impl(buf, value);
				return;
			case 12:
				jsonifier::internal::to_chars_internal<uint64_t, 12ULL>::impl(buf, value);
				return;
			case 13:
				jsonifier::internal::to_chars_internal<uint64_t, 13ULL>::impl(buf, value);
				return;
			case 14:
				jsonifier::internal::to_chars_internal<uint64_t, 14ULL>::impl(buf, value);
				return;
			case 15:
				jsonifier::internal::to_chars_internal<uint64_t, 15ULL>::impl(buf, value);
				return;
			case 16:
				jsonifier::internal::to_chars_internal<uint64_t, 16ULL>::impl(buf, value);
				return;
			case 17:
				jsonifier::internal::to_chars_internal<uint64_t, 17ULL>::impl(buf, value);
				return;
			case 18:
				jsonifier::internal::to_chars_internal<uint64_t, 18ULL>::impl(buf, value);
				return;
			case 19:
				jsonifier::internal::to_chars_internal<uint64_t, 19ULL>::impl(buf, value);
				return;
			case 20:
				jsonifier::internal::to_chars_internal<uint64_t, 20ULL>::impl(buf, value);
				return;
			default:
				return;
		}
	}
};

template<uint64_t tree_digits> struct tree_counted_writer {
	BNCH_SWT_HOST static void impl(char* __restrict out, uint64_t value, uint64_t) noexcept {
		int_writer::write_u64<tree_digits>::impl(out, value);
	}
};

struct jsonifier_tree_counted_writer {
	BNCH_SWT_HOST static void impl(char* __restrict out, uint64_t value, uint64_t) noexcept {
		jsonifier::internal::to_chars<uint64_t>::impl(reinterpret_cast<uint8_t*>(out), value);
	}
};

template<typename value_type, typename digits_writer> struct counted_writer {
	uint64_t magnitude;
	uint64_t count;
	uint64_t negative;

	BNCH_SWT_HOST size_t operator()(char* __restrict data, size_t) const noexcept {
		if constexpr (std::is_signed_v<value_type>) {
			*data = '-';
		}
		digits_writer::impl(data + negative, magnitude, count);
		return count + negative;
	}
};

template<typename digits_writer> struct counted_serializer {
	template<typename value_type> [[gnu::flatten]] BNCH_SWT_HOST static void impl(const value_type value, std::string& json_data_out) {
		uint64_t magnitude{ static_cast<uint64_t>(value) };
		uint64_t negative{};
		if constexpr (std::is_signed_v<value_type>) {
			negative  = value < 0;
			magnitude = negative ? 0ull - magnitude : magnitude;
		}
		const uint64_t count{ int_writer::count_digits_u64::impl(magnitude) };
		json_data_out.resize_and_overwrite(count + negative, counted_writer<value_type, digits_writer>{ magnitude, count, negative });
	}
};

template<typename digits_writer> struct counted_raw_write {
	template<typename value_type> [[gnu::flatten]] BNCH_SWT_HOST static uint64_t impl(raw_buffer_state<value_type>& state) {
		char* __restrict out = state.buffer.data();
		for (size_t x = 0; x < state.count; ++x) {
			uint64_t magnitude{ static_cast<uint64_t>(state.values[x]) };
			uint64_t negative{};
			if constexpr (std::is_signed_v<value_type>) {
				negative  = state.values[x] < 0;
				magnitude = negative ? 0ull - magnitude : magnitude;
				*out	  = '-';
			}
			const uint64_t count{ int_writer::count_digits_u64::impl(magnitude) };
			digits_writer::impl(out + negative, magnitude, count);
			out += count + negative;
		}
		benchmarksuite::do_not_optimize_away(state.buffer.data());
		return static_cast<uint64_t>(out - state.buffer.data());
	}
};

template<typename value_type, typename digits_writer> struct counted_verifier {
	static bool impl(const std::vector<value_type>& values) {
		char expected[32]{};
		std::string actual{};
		for (const value_type value: values) {
			const char* expected_end = std::to_chars(expected, expected + sizeof(expected), value).ptr;
			counted_serializer<digits_writer>::impl(value, actual);
			const std::string_view expected_view{ expected, static_cast<size_t>(expected_end - expected) };
			if (expected_view != actual) {
				std::cerr << "counted mismatch: expected " << expected_view << ", wrote " << actual << std::endl;
				return false;
			}
		}
		return true;
	}
};

struct simdjson_serializer {
	template<typename value_type> BNCH_SWT_HOST static void impl(const value_type value, std::string& json_data_out) {
		if (auto error = simdjson::to_json(value, json_data_out); error) {
			std::cout << "simdjson Reflection Error: " << simdjson::error_message(error) << std::endl;
		}
	}
};

struct jsonifier_serializer {
	inline static jsonifier::jsonifier_core<> parser{};

	template<typename value_type> BNCH_SWT_HOST static void impl(const value_type value, std::string& json_data_out) {
		parser.serializeJson<jsonifier::serialize_options{ .prettify = false }>(value, json_data_out);
	}
};

template<typename value_type> struct jsonifier_agreement {
	static bool impl(const std::vector<value_type>& values) {
		std::string jsonifier_out{};
		std::string simdjson_out{};
		for (const value_type value: values) {
			jsonifier_serializer::impl(value, jsonifier_out);
			simdjson_serializer::impl(value, simdjson_out);
			if (jsonifier_out != simdjson_out) {
				std::cerr << "Serializer mismatch: jsonifier wrote " << jsonifier_out << ", simdjson wrote " << simdjson_out << std::endl;
				return false;
			}
		}
		return true;
	}
};

template<typename serializer_type, typename value_type> struct reused_serialize_test_struct {
	BNCH_SWT_HOST static void before(pod_reused_array<value_type>&, pod_reused_array<std::string>& json_data_out, uint64_t) {
		for (auto& value: json_data_out) {
			value.clear();
		}
	}

	BNCH_SWT_HOST static uint64_t impl(pod_reused_array<value_type>& test_datas, pod_reused_array<std::string>& json_data_out, uint64_t document_count) {
		uint64_t new_size{};
		for (size_t x = 0; x < document_count; ++x) {
			serializer_type::impl(test_datas[x], json_data_out[x]);
			benchmarksuite::do_not_optimize_away(json_data_out[x]);
			new_size += json_data_out[x].size();
		}
		return new_size;
	}
};

template<typename serializer_type, typename value_type> struct serialize_test_struct {
	BNCH_SWT_HOST static uint64_t impl(pod_reused_array<value_type>& test_datas, uint64_t document_count) {
		pod_reused_array<std::string> json_data_out{};
		return reused_serialize_test_struct<serializer_type, value_type>::impl(test_datas, json_data_out, document_count);
	}
};

template<typename value_type, uint64_t tree_digits> struct serializer_agreement {
	static bool impl(const std::vector<value_type>& values) {
		std::string rtc_out{};
		std::string simdjson_out{};
		for (const value_type value: values) {
			rtc_serializer<tree_digits>::impl(value, rtc_out);
			simdjson_serializer::impl(value, simdjson_out);
			if (rtc_out != simdjson_out) {
				std::cerr << "Serializer mismatch: rtc-tree-" << tree_digits << " wrote " << rtc_out << ", simdjson wrote " << simdjson_out << std::endl;
				return false;
			}
		}
		return true;
	}
};

template<typename value_type, uint64_t tree_digits, int_writer::sign_modes sign_mode = int_writer::sign_modes::branchless> struct output_verifier {
	static bool impl(const std::vector<value_type>& values) {
		char expected[32]{};
		char actual[64]{};
		for (const value_type value: values) {
			const char* expected_end = std::to_chars(expected, expected + sizeof(expected), value).ptr;
			const char* actual_end{};
			if constexpr (std::is_signed_v<value_type>) {
				actual_end = int_writer::write_i64<tree_digits, sign_mode>::impl(actual, value);
			} else {
				actual_end = int_writer::write_u64<tree_digits>::impl(actual, value);
			}
			const std::string_view expected_view{ expected, static_cast<size_t>(expected_end - expected) };
			const std::string_view actual_view{ actual, static_cast<size_t>(actual_end - actual) };
			if (expected_view != actual_view) {
				std::cerr << "rtc-tree-" << tree_digits << " mismatch: expected " << expected_view << ", wrote " << actual_view << std::endl;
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

inline constexpr uint64_t max_tree_digits{ 20 };

template<uint64_t tree_digits> struct cutoff_sweep {
	static bool verify(const std::vector<uint64_t>& uint_values, const std::vector<int64_t>& int_values) {
		if (!output_verifier<uint64_t, tree_digits>::impl(uint_values) || !output_verifier<int64_t, tree_digits>::impl(int_values) ||
			!output_verifier<int64_t, tree_digits, int_writer::sign_modes::branch>::impl(int_values) ||
			!output_verifier<int64_t, tree_digits, int_writer::sign_modes::signed_table>::impl(int_values) ||
			!output_verifier<int64_t, tree_digits, int_writer::sign_modes::select>::impl(int_values) ||
			!output_verifier<int64_t, tree_digits, int_writer::sign_modes::folded>::impl(int_values)) {
			return false;
		}
		if constexpr (tree_digits < max_tree_digits) {
			return cutoff_sweep<tree_digits + 1>::verify(uint_values, int_values);
		} else {
			return true;
		}
	}

	static bool agree(const std::vector<uint64_t>& uint_values, const std::vector<int64_t>& int_values) {
		if (!serializer_agreement<uint64_t, tree_digits>::impl(uint_values) || !serializer_agreement<int64_t, tree_digits>::impl(int_values)) {
			return false;
		}
		if constexpr (tree_digits < max_tree_digits) {
			return cutoff_sweep<tree_digits + 1>::agree(uint_values, int_values);
		} else {
			return true;
		}
	}

	template<typename stage_type> static void benchmark(pod_reused_array<uint64_t>& uint_datas, pod_reused_array<std::string>& uint_reused_output, uint64_t uint_count,
		pod_reused_array<int64_t>& int_datas, pod_reused_array<std::string>& int_reused_output, uint64_t int_count) {
		static constexpr auto library_name{ benchmarksuite::string_literal{ "rtc-tree-" } + benchmarksuite::internal::to_string_literal<tree_digits>() };
		using serializer = rtc_serializer<tree_digits>;
		stage_type::template run_benchmark<"Uint64 Test Write", library_name, serialize_test_struct<serializer, uint64_t>>(uint_datas, uint_count);
		stage_type::template run_benchmark<"Uint64 Test Write (Reused)", library_name, reused_serialize_test_struct<serializer, uint64_t>>(uint_datas, uint_reused_output, uint_count);
		stage_type::template run_benchmark<"Int64 Test Write", library_name, serialize_test_struct<serializer, int64_t>>(int_datas, int_count);
		stage_type::template run_benchmark<"Int64 Test Write (Reused)", library_name, reused_serialize_test_struct<serializer, int64_t>>(int_datas, int_reused_output, int_count);
		if constexpr (tree_digits < max_tree_digits) {
			cutoff_sweep<tree_digits + 1>::template benchmark<stage_type>(uint_datas, uint_reused_output, uint_count, int_datas, int_reused_output, int_count);
		}
	}
};

template<uint64_t tree_digits> struct rtc_digits {
	BNCH_SWT_HOST static char* impl(char* __restrict out, uint64_t value) noexcept {
		return int_writer::write_u64<tree_digits>::impl(out, value);
	}
};

struct jsonifier_digits {
	BNCH_SWT_HOST static char* impl(char* __restrict out, uint64_t value) noexcept {
		return reinterpret_cast<char*>(jsonifier::internal::to_chars<uint64_t>::impl(reinterpret_cast<uint8_t*>(out), value));
	}
};

struct simdjson_digits {
	BNCH_SWT_HOST static char* impl(char* __restrict out, uint64_t value) noexcept {
		return simdjson::internal::write_uint(out, value);
	}
};

template<typename value_type, typename digits_type> struct inline_glue_writer {
	value_type value;

	BNCH_SWT_HOST size_t operator()(char* __restrict data, size_t) const noexcept {
		uint64_t magnitude{ static_cast<uint64_t>(value) };
		uint64_t negative{};
		if constexpr (std::is_signed_v<value_type>) {
			negative  = value < 0;
			magnitude = negative ? 0ull - magnitude : magnitude;
			*data	  = '-';
		}
		return static_cast<size_t>(digits_type::impl(data + negative, magnitude) - data);
	}
};

template<typename digits_type> struct inline_glue_serializer {
	template<typename value_type> [[gnu::flatten]] BNCH_SWT_HOST static void impl(const value_type value, std::string& json_data_out) {
		bool fits_inline{};
		if constexpr (std::is_signed_v<value_type>) {
			fits_inline = value > -100000000000000ll && value < 1000000000000000ll;
		} else {
			fits_inline = value < 1000000000000000ull;
		}
		json_data_out.resize_and_overwrite(fits_inline ? 15 : 24, inline_glue_writer<value_type, digits_type>{ value });
	}
};

template<typename value_type, typename digits_type> struct inline_glue_verifier {
	static bool impl(const std::vector<value_type>& values) {
		char expected[32]{};
		std::string actual{};
		for (const value_type value: values) {
			const char* expected_end = std::to_chars(expected, expected + sizeof(expected), value).ptr;
			inline_glue_serializer<digits_type>::impl(value, actual);
			if (std::string_view{ expected, static_cast<size_t>(expected_end - expected) } != actual) {
				std::cerr << "inline glue mismatch: expected " << std::string_view{ expected, static_cast<size_t>(expected_end - expected) } << ", wrote " << actual << std::endl;
				return false;
			}
		}
		return true;
	}
};

inline constexpr bool focus_reused{ true };

template<typename stage_type, benchmarksuite::string_literal test_name, benchmarksuite::string_literal library_name, typename serializer_type, typename value_type>
struct fresh_reused_run {
	static void impl(pod_reused_array<value_type>& datas, uint64_t count) {
		pod_reused_array<std::string> json_data_out{};
		stage_type::template run_benchmark<test_name, library_name, reused_serialize_test_struct<serializer_type, value_type>>(datas, json_data_out, count);
	}
};

template<typename stage_type, benchmarksuite::string_literal library_name, typename serializer_type> struct fresh_reused_pair {
	static void impl(pod_reused_array<uint64_t>& uint_datas, uint64_t uint_count, pod_reused_array<int64_t>& int_datas, uint64_t int_count) {
		fresh_reused_run<stage_type, "Uint64 Test Write (Reused)", library_name, serializer_type, uint64_t>::impl(uint_datas, uint_count);
		fresh_reused_run<stage_type, "Int64 Test Write (Reused)", library_name, serializer_type, int64_t>::impl(int_datas, int_count);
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
	std::vector<uint64_t> uint_checks{ uint_corpus };
	uint_checks.insert(uint_checks.end(), uint_random.begin(), uint_random.end());
	const std::vector<uint64_t> uint_edges{ edge_values<uint64_t>::impl() };
	uint_checks.insert(uint_checks.end(), uint_edges.begin(), uint_edges.end());
	std::vector<int64_t> int_checks{ int_corpus };
	int_checks.insert(int_checks.end(), int_random.begin(), int_random.end());
	const std::vector<int64_t> int_edges{ edge_values<int64_t>::impl() };
	int_checks.insert(int_checks.end(), int_edges.begin(), int_edges.end());
	if (!cutoff_sweep<0>::verify(uint_checks, int_checks)) {
		return 1;
	}
	if (!inline_glue_verifier<uint64_t, rtc_digits<3>>::impl(uint_checks) || !inline_glue_verifier<int64_t, rtc_digits<3>>::impl(int_checks) ||
		!inline_glue_verifier<uint64_t, rtc_digits<0>>::impl(uint_checks) || !inline_glue_verifier<int64_t, rtc_digits<0>>::impl(int_checks) ||
		!inline_glue_verifier<uint64_t, jsonifier_digits>::impl(uint_checks) || !inline_glue_verifier<int64_t, jsonifier_digits>::impl(int_checks) ||
		!inline_glue_verifier<uint64_t, simdjson_digits>::impl(uint_checks) || !inline_glue_verifier<int64_t, simdjson_digits>::impl(int_checks) ||
		!counted_verifier<uint64_t, int_writer::write_counted<int_writer::counted_modes::exact>>::impl(uint_checks) || !counted_verifier<uint64_t, int_writer::write_counted<int_writer::counted_modes::window>>::impl(uint_checks) ||
		!counted_verifier<int64_t, int_writer::write_counted<int_writer::counted_modes::exact>>::impl(int_checks) || !counted_verifier<uint64_t, tree_counted_writer<3>>::impl(uint_checks) || !counted_verifier<int64_t, tree_counted_writer<3>>::impl(int_checks) ||
		!counted_verifier<uint64_t, tree_counted_writer<0>>::impl(uint_checks) || !counted_verifier<int64_t, tree_counted_writer<0>>::impl(int_checks) ||
		!counted_verifier<uint64_t, jsonifier_tree_counted_writer>::impl(uint_checks) || !counted_verifier<int64_t, jsonifier_tree_counted_writer>::impl(int_checks) || !counted_verifier<uint64_t, jsonifier_counted_exact>::impl(uint_checks) || !counted_verifier<int64_t, jsonifier_counted_exact>::impl(int_checks) || !counted_verifier<int64_t, int_writer::write_counted<int_writer::counted_modes::window>>::impl(int_checks)) {
		return 1;
	}

	if (uint_corpus.size() > pod_reused_capacity || int_corpus.size() > pod_reused_capacity) {
		std::cerr << "Pod corpus holds more than pod_reused_capacity (" << pod_reused_capacity << ") documents." << std::endl;
		return 1;
	}
	if (!cutoff_sweep<0>::agree(uint_corpus, int_corpus)) {
		return 1;
	}
	if (!jsonifier_agreement<uint64_t>::impl(uint_checks) || !jsonifier_agreement<int64_t>::impl(int_checks)) {
		return 1;
	}

	using stage_type = benchmarksuite::benchmark_stage<"int-writer", config>;
	benchmarksuite::pin_for_benchmark();

	const uint64_t uint_count{ uint_corpus.size() };
	const uint64_t int_count{ int_corpus.size() };
	pod_reused_array<uint64_t> uint_datas{ pod_loader<uint64_t>::impl(uint_corpus) };
	pod_reused_array<int64_t> int_datas{ pod_loader<int64_t>::impl(int_corpus) };
	pod_reused_array<std::string> uint_reused_output{};
	pod_reused_array<std::string> int_reused_output{};

	if constexpr (focus_reused) {
		using sign_modes = int_writer::sign_modes;
		fresh_reused_pair<stage_type, "simdjson", simdjson_serializer>::impl(uint_datas, uint_count, int_datas, int_count);
		fresh_reused_pair<stage_type, "jsonifier", jsonifier_serializer>::impl(uint_datas, uint_count, int_datas, int_count);
		fresh_reused_pair<stage_type, "glue-rtc-tree-3", inline_glue_serializer<rtc_digits<3>>>::impl(uint_datas, uint_count, int_datas, int_count);
		fresh_reused_pair<stage_type, "glue-rtc-tree-0", inline_glue_serializer<rtc_digits<0>>>::impl(uint_datas, uint_count, int_datas, int_count);
		fresh_reused_pair<stage_type, "glue-jsonifier-digits", inline_glue_serializer<jsonifier_digits>>::impl(uint_datas, uint_count, int_datas, int_count);
		fresh_reused_pair<stage_type, "glue-simdjson-digits", inline_glue_serializer<simdjson_digits>>::impl(uint_datas, uint_count, int_datas, int_count);
		fresh_reused_pair<stage_type, "rtc-heap-20", rtc_sized_serializer<3, 20, sign_modes::select>>::impl(uint_datas, uint_count, int_datas, int_count);
		fresh_reused_pair<stage_type, "simdjson-late", simdjson_serializer>::impl(uint_datas, uint_count, int_datas, int_count);
		fresh_reused_pair<stage_type, "jsonifier-late", jsonifier_serializer>::impl(uint_datas, uint_count, int_datas, int_count);
		for (const std::string_view test_name: { "Uint64 Test Write (Reused)", "Int64 Test Write (Reused)" }) {
			std::cout << stage_type::get_test_results(test_name).to_markdown() << std::endl;
		}
		std::cout << stage_type::get_all_results().to_csv() << std::endl;
		return 0;
	}

	stage_type::run_benchmark<"Uint64 Test Write (Reused)", "rtc-tree-3-early", reused_serialize_test_struct<rtc_serializer<3>, uint64_t>>(uint_datas, uint_reused_output, uint_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-tree-3-early", reused_serialize_test_struct<rtc_serializer<3>, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Uint64 Test Write", "simdjson", serialize_test_struct<simdjson_serializer, uint64_t>>(uint_datas, uint_count);
	stage_type::run_benchmark<"Uint64 Test Write", "jsonifier", serialize_test_struct<jsonifier_serializer, uint64_t>>(uint_datas, uint_count);
	stage_type::run_benchmark<"Uint64 Test Write (Reused)", "simdjson", reused_serialize_test_struct<simdjson_serializer, uint64_t>>(uint_datas, uint_reused_output, uint_count);
	stage_type::run_benchmark<"Uint64 Test Write (Reused)", "jsonifier", reused_serialize_test_struct<jsonifier_serializer, uint64_t>>(uint_datas, uint_reused_output, uint_count);
	stage_type::run_benchmark<"Int64 Test Write", "simdjson", serialize_test_struct<simdjson_serializer, int64_t>>(int_datas, int_count);
	stage_type::run_benchmark<"Int64 Test Write", "jsonifier", serialize_test_struct<jsonifier_serializer, int64_t>>(int_datas, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "simdjson", reused_serialize_test_struct<simdjson_serializer, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "jsonifier", reused_serialize_test_struct<jsonifier_serializer, int64_t>>(int_datas, int_reused_output, int_count);
	cutoff_sweep<0>::benchmark<stage_type>(uint_datas, uint_reused_output, uint_count, int_datas, int_reused_output, int_count);

	stage_type::run_benchmark<"Uint64 Test Write (Reused)", "rtc-sized-tree-3", reused_serialize_test_struct<rtc_sized_serializer<3, 84>, uint64_t>>(uint_datas, uint_reused_output, uint_count);
	stage_type::run_benchmark<"Uint64 Test Write (Reused)", "rtc-sized-tree-5", reused_serialize_test_struct<rtc_sized_serializer<5, 84>, uint64_t>>(uint_datas, uint_reused_output, uint_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-sized-tree-3", reused_serialize_test_struct<rtc_sized_serializer<3, 84>, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-sized-tree-5", reused_serialize_test_struct<rtc_sized_serializer<5, 84>, int64_t>>(int_datas, int_reused_output, int_count);

	stage_type::run_benchmark<"Uint64 Test Write (Reused)", "simdjson-late", reused_serialize_test_struct<simdjson_serializer, uint64_t>>(uint_datas, uint_reused_output, uint_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "simdjson-late", reused_serialize_test_struct<simdjson_serializer, int64_t>>(int_datas, int_reused_output, int_count);

	using sign_modes = int_writer::sign_modes;
	stage_type::run_benchmark<"Int64 Test Write", "rtc-tree-3-sign-branch", serialize_test_struct<rtc_serializer<3, sign_modes::branch>, int64_t>>(int_datas, int_count);
	stage_type::run_benchmark<"Int64 Test Write", "rtc-tree-3-sign-table", serialize_test_struct<rtc_serializer<3, sign_modes::signed_table>, int64_t>>(int_datas, int_count);
	stage_type::run_benchmark<"Int64 Test Write", "rtc-tree-3-sign-select", serialize_test_struct<rtc_serializer<3, sign_modes::select>, int64_t>>(int_datas, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-tree-3-sign-branch", reused_serialize_test_struct<rtc_serializer<3, sign_modes::branch>, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-tree-3-sign-table", reused_serialize_test_struct<rtc_serializer<3, sign_modes::signed_table>, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-tree-3-sign-select", reused_serialize_test_struct<rtc_serializer<3, sign_modes::select>, int64_t>>(int_datas, int_reused_output, int_count);


	stage_type::run_benchmark<"Uint64 Test Write", "rtc-counted", serialize_test_struct<counted_serializer<int_writer::write_counted<int_writer::counted_modes::exact>>, uint64_t>>(uint_datas, uint_count);
	stage_type::run_benchmark<"Uint64 Test Write (Reused)", "rtc-counted", reused_serialize_test_struct<counted_serializer<int_writer::write_counted<int_writer::counted_modes::exact>>, uint64_t>>(uint_datas, uint_reused_output, uint_count);
	stage_type::run_benchmark<"Int64 Test Write", "rtc-counted", serialize_test_struct<counted_serializer<int_writer::write_counted<int_writer::counted_modes::exact>>, int64_t>>(int_datas, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-counted", reused_serialize_test_struct<counted_serializer<int_writer::write_counted<int_writer::counted_modes::exact>>, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Uint64 Test Write", "rtc-counted-window", serialize_test_struct<counted_serializer<int_writer::write_counted<int_writer::counted_modes::window>>, uint64_t>>(uint_datas, uint_count);
	stage_type::run_benchmark<"Uint64 Test Write (Reused)", "rtc-counted-window", reused_serialize_test_struct<counted_serializer<int_writer::write_counted<int_writer::counted_modes::window>>, uint64_t>>(uint_datas, uint_reused_output, uint_count);
	stage_type::run_benchmark<"Int64 Test Write", "rtc-counted-window", serialize_test_struct<counted_serializer<int_writer::write_counted<int_writer::counted_modes::window>>, int64_t>>(int_datas, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-counted-window", reused_serialize_test_struct<counted_serializer<int_writer::write_counted<int_writer::counted_modes::window>>, int64_t>>(int_datas, int_reused_output, int_count);

	stage_type::run_benchmark<"Uint64 Test Write", "rtc-counted-jsonifier", serialize_test_struct<counted_serializer<jsonifier_counted_exact>, uint64_t>>(uint_datas, uint_count);
	stage_type::run_benchmark<"Uint64 Test Write (Reused)", "rtc-counted-jsonifier", reused_serialize_test_struct<counted_serializer<jsonifier_counted_exact>, uint64_t>>(uint_datas, uint_reused_output, uint_count);
	stage_type::run_benchmark<"Int64 Test Write", "rtc-counted-jsonifier", serialize_test_struct<counted_serializer<jsonifier_counted_exact>, int64_t>>(int_datas, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-counted-jsonifier", reused_serialize_test_struct<counted_serializer<jsonifier_counted_exact>, int64_t>>(int_datas, int_reused_output, int_count);

	stage_type::run_benchmark<"Uint64 Test Write", "rtc-counted-tree-3", serialize_test_struct<counted_serializer<tree_counted_writer<3>>, uint64_t>>(uint_datas, uint_count);
	stage_type::run_benchmark<"Uint64 Test Write (Reused)", "rtc-counted-tree-3", reused_serialize_test_struct<counted_serializer<tree_counted_writer<3>>, uint64_t>>(uint_datas, uint_reused_output, uint_count);
	stage_type::run_benchmark<"Int64 Test Write", "rtc-counted-tree-3", serialize_test_struct<counted_serializer<tree_counted_writer<3>>, int64_t>>(int_datas, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-counted-tree-3", reused_serialize_test_struct<counted_serializer<tree_counted_writer<3>>, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Uint64 Test Write", "rtc-counted-tree-0", serialize_test_struct<counted_serializer<tree_counted_writer<0>>, uint64_t>>(uint_datas, uint_count);
	stage_type::run_benchmark<"Uint64 Test Write (Reused)", "rtc-counted-tree-0", reused_serialize_test_struct<counted_serializer<tree_counted_writer<0>>, uint64_t>>(uint_datas, uint_reused_output, uint_count);
	stage_type::run_benchmark<"Int64 Test Write", "rtc-counted-tree-0", serialize_test_struct<counted_serializer<tree_counted_writer<0>>, int64_t>>(int_datas, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-counted-tree-0", reused_serialize_test_struct<counted_serializer<tree_counted_writer<0>>, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Uint64 Test Write", "rtc-counted-jsonifier-tree", serialize_test_struct<counted_serializer<jsonifier_tree_counted_writer>, uint64_t>>(uint_datas, uint_count);
	stage_type::run_benchmark<"Uint64 Test Write (Reused)", "rtc-counted-jsonifier-tree", reused_serialize_test_struct<counted_serializer<jsonifier_tree_counted_writer>, uint64_t>>(uint_datas, uint_reused_output, uint_count);
	stage_type::run_benchmark<"Int64 Test Write", "rtc-counted-jsonifier-tree", serialize_test_struct<counted_serializer<jsonifier_tree_counted_writer>, int64_t>>(int_datas, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-counted-jsonifier-tree", reused_serialize_test_struct<counted_serializer<jsonifier_tree_counted_writer>, int64_t>>(int_datas, int_reused_output, int_count);

	raw_buffer_state<uint64_t> uint_raw{ uint_datas, {}, uint_count };
	raw_buffer_state<int64_t> int_raw{ int_datas, {}, int_count };
	stage_type::run_benchmark<"Uint64 Raw Write", "simdjson", simdjson_raw_write>(uint_raw);
	stage_type::run_benchmark<"Uint64 Raw Write", "rtc-tree-0", rtc_raw_write<0>>(uint_raw);
	stage_type::run_benchmark<"Uint64 Raw Write", "rtc-tree-3", rtc_raw_write<3>>(uint_raw);
	stage_type::run_benchmark<"Uint64 Raw Write", "rtc-tree-5", rtc_raw_write<5>>(uint_raw);
	stage_type::run_benchmark<"Int64 Raw Write", "simdjson", simdjson_raw_write>(int_raw);
	stage_type::run_benchmark<"Int64 Raw Write", "rtc-tree-0", rtc_raw_write<0>>(int_raw);
	stage_type::run_benchmark<"Int64 Raw Write", "rtc-tree-3", rtc_raw_write<3>>(int_raw);
	stage_type::run_benchmark<"Int64 Raw Write", "rtc-tree-5", rtc_raw_write<5>>(int_raw);
	stage_type::run_benchmark<"Int64 Raw Write", "rtc-tree-3-sign-branch", rtc_raw_write<3, sign_modes::branch>>(int_raw);
	stage_type::run_benchmark<"Int64 Raw Write", "rtc-tree-3-sign-table", rtc_raw_write<3, sign_modes::signed_table>>(int_raw);
	stage_type::run_benchmark<"Int64 Raw Write", "rtc-tree-3-sign-select", rtc_raw_write<3, sign_modes::select>>(int_raw);
	stage_type::run_benchmark<"Uint64 Raw Write", "rtc-counted", counted_raw_write<int_writer::write_counted<int_writer::counted_modes::exact>>>(uint_raw);
	stage_type::run_benchmark<"Uint64 Raw Write", "rtc-counted-window", counted_raw_write<int_writer::write_counted<int_writer::counted_modes::window>>>(uint_raw);
	stage_type::run_benchmark<"Int64 Raw Write", "rtc-counted", counted_raw_write<int_writer::write_counted<int_writer::counted_modes::exact>>>(int_raw);
	stage_type::run_benchmark<"Int64 Raw Write", "rtc-counted-window", counted_raw_write<int_writer::write_counted<int_writer::counted_modes::window>>>(int_raw);
	stage_type::run_benchmark<"Uint64 Raw Write", "rtc-counted-jsonifier", counted_raw_write<jsonifier_counted_exact>>(uint_raw);
	stage_type::run_benchmark<"Int64 Raw Write", "rtc-counted-jsonifier", counted_raw_write<jsonifier_counted_exact>>(int_raw);

	stage_type::run_benchmark<"Uint64 Test Write (Reused)", "rtc-sized-32-tree-3", reused_serialize_test_struct<rtc_sized_serializer<3, 32>, uint64_t>>(uint_datas, uint_reused_output, uint_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-sized-tree-3-sign-select", reused_serialize_test_struct<rtc_sized_serializer<3, 84, sign_modes::select>, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-sized-32-tree-3-sign-select", reused_serialize_test_struct<rtc_sized_serializer<3, 32, sign_modes::select>, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-sized-tree-0-sign-select", reused_serialize_test_struct<rtc_sized_serializer<0, 84, sign_modes::select>, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-sized-tree-1-sign-select", reused_serialize_test_struct<rtc_sized_serializer<1, 84, sign_modes::select>, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-sized-tree-2-sign-select", reused_serialize_test_struct<rtc_sized_serializer<2, 84, sign_modes::select>, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-sized-tree-4-sign-select", reused_serialize_test_struct<rtc_sized_serializer<4, 84, sign_modes::select>, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-sized-tree-5-sign-select", reused_serialize_test_struct<rtc_sized_serializer<5, 84, sign_modes::select>, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-sized-tree-3-sign-folded", reused_serialize_test_struct<rtc_sized_serializer<3, 84, sign_modes::folded>, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "rtc-sized-tree-5-sign-folded", reused_serialize_test_struct<rtc_sized_serializer<5, 84, sign_modes::folded>, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Int64 Raw Write", "rtc-tree-3-sign-folded", rtc_raw_write<3, sign_modes::folded>>(int_raw);
	stage_type::run_benchmark<"Int64 Test Write (Reused)", "control-rtc-glue-simdjson-digits", reused_serialize_test_struct<rtc_glue_simdjson_digits_serializer, int64_t>>(int_datas, int_reused_output, int_count);
	stage_type::run_benchmark<"Int64 Test Write", "rtc-tree-3-sign-folded", serialize_test_struct<rtc_serializer<3, sign_modes::folded>, int64_t>>(int_datas, int_count);

	for (const std::string_view test_name:
		{ "Uint64 Test Write", "Uint64 Test Write (Reused)", "Int64 Test Write", "Int64 Test Write (Reused)", "Uint64 Raw Write", "Int64 Raw Write" }) {
		std::cout << stage_type::get_test_results(test_name).to_markdown() << std::endl;
	}
	std::cout << stage_type::get_all_results().to_csv() << std::endl;
	return 0;
}

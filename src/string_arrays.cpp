/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * src/string_arrays.cpp
 */

#include <benchmarksuite>
#include <jsonifier>
#include <iostream>
#include <string>
#include <vector>

#if BNCH_SWT_CI_RUN
inline constexpr double convergence_threshold{ 5.0 };
inline constexpr double rse_threshold{ 10.0 };
#else
inline constexpr double convergence_threshold{ 2.5 };
inline constexpr double rse_threshold{ 5.0 };
#endif

using stage_type = benchmarksuite::benchmark_stage<"string_arrays",
	benchmarksuite::stage_config_data{
		.convergence_threshold = convergence_threshold, .max_time_in_s = 10, .rse_threshold = rse_threshold, .include_non_converged_results = true }>;

struct string_documents {
	std::vector<std::string> documents{};
	std::vector<std::string> values{};
	uint64_t document_bytes{};
};

template<jsonifier::string_tail_modes tails> struct tail_traits;

template<> struct tail_traits<jsonifier::string_tail_modes::cascade> {
	static constexpr benchmarksuite::string_literal name{ "cascade" };
};

template<> struct tail_traits<jsonifier::string_tail_modes::buffered> {
	static constexpr benchmarksuite::string_literal name{ "buffered" };
};

template<> struct tail_traits<jsonifier::string_tail_modes::masked> {
	static constexpr benchmarksuite::string_literal name{ "masked" };
};

template<jsonifier::string_tail_modes tails> struct schema_aware_parse_fresh {
	BNCH_SWT_HOST static uint64_t impl(jsonifier::jsonifier_core<>& parser, const string_documents& data) {
		for (const std::string& document: data.documents) {
			std::string value{};
			parser.parseJson<jsonifier::parse_options{ .stringTails = tails }>(value, document);
			benchmarksuite::do_not_optimize_away(value);
		}
		return data.document_bytes;
	}
};

template<jsonifier::string_tail_modes tails> struct schema_aware_parse_reused {
	BNCH_SWT_HOST static uint64_t impl(jsonifier::jsonifier_core<>& parser, const string_documents& data, std::string& value) {
		for (const std::string& document: data.documents) {
			parser.parseJson<jsonifier::parse_options{ .stringTails = tails }>(value, document);
			benchmarksuite::do_not_optimize_away(value);
		}
		return data.document_bytes;
	}
};

template<jsonifier::string_tail_modes tails> struct generic_parse_fresh {
	BNCH_SWT_HOST static uint64_t impl(jsonifier::jsonifier_core<>& parser, const string_documents& data) {
		for (const std::string& document: data.documents) {
			std::string value{};
			static_cast<void>(parser.iterate(document).template getString<tails>(value));
			benchmarksuite::do_not_optimize_away(value);
		}
		return data.document_bytes;
	}
};

template<jsonifier::string_tail_modes tails> struct generic_parse_reused {
	BNCH_SWT_HOST static uint64_t impl(jsonifier::jsonifier_core<>& parser, const string_documents& data, std::string& value) {
		for (const std::string& document: data.documents) {
			static_cast<void>(parser.iterate(document).template getString<tails>(value));
			benchmarksuite::do_not_optimize_away(value);
		}
		return data.document_bytes;
	}
};

template<jsonifier::string_tail_modes tails> struct schema_aware_serialize_fresh {
	BNCH_SWT_HOST static uint64_t impl(jsonifier::jsonifier_core<>& parser, const string_documents& data) {
		for (const std::string& value: data.values) {
			std::string document{};
			parser.serializeJson<jsonifier::serialize_options{ .stringTails = tails }>(value, document);
			benchmarksuite::do_not_optimize_away(document);
		}
		return data.document_bytes;
	}
};

template<jsonifier::string_tail_modes tails> struct schema_aware_serialize_reused {
	BNCH_SWT_HOST static uint64_t impl(jsonifier::jsonifier_core<>& parser, const string_documents& data, std::string& document) {
		for (const std::string& value: data.values) {
			parser.serializeJson<jsonifier::serialize_options{ .stringTails = tails }>(value, document);
			benchmarksuite::do_not_optimize_away(document);
		}
		return data.document_bytes;
	}
};

template<benchmarksuite::string_literal document_name, jsonifier::string_tail_modes tails> struct tail_contender {
	static constexpr benchmarksuite::string_literal serialize_reused_test_name{ document_name + "-serialize-reused" };
	static constexpr benchmarksuite::string_literal schema_aware_name{ "jsonifier-schema-aware-" + tail_traits<tails>::name };
	static constexpr benchmarksuite::string_literal parse_reused_test_name{ document_name + "-parse-reused" };
	static constexpr benchmarksuite::string_literal serialize_test_name{ document_name + "-serialize" };
	static constexpr benchmarksuite::string_literal generic_name{ "jsonifier-generic-" + tail_traits<tails>::name };
	static constexpr benchmarksuite::string_literal parse_test_name{ document_name + "-parse" };

	BNCH_SWT_NOINLINE static void impl(jsonifier::jsonifier_core<>& parser, const string_documents& data) {
		std::string reused{};
		stage_type::run_benchmark<parse_test_name, schema_aware_name, schema_aware_parse_fresh<tails>>(parser, data);
		stage_type::run_benchmark<parse_test_name, generic_name, generic_parse_fresh<tails>>(parser, data);
		stage_type::run_benchmark<parse_reused_test_name, schema_aware_name, schema_aware_parse_reused<tails>>(parser, data, reused);
		stage_type::run_benchmark<parse_reused_test_name, generic_name, generic_parse_reused<tails>>(parser, data, reused);
		stage_type::run_benchmark<serialize_test_name, schema_aware_name, schema_aware_serialize_fresh<tails>>(parser, data);
		stage_type::run_benchmark<serialize_reused_test_name, schema_aware_name, schema_aware_serialize_reused<tails>>(parser, data, reused);
	}
};

template<benchmarksuite::string_literal document_name> struct string_array_test {
	using contenders = tail_contender<document_name, jsonifier::string_tail_modes::cascade>;

	BNCH_SWT_HOST static string_documents load(jsonifier::jsonifier_core<>& parser) {
		const std::string array_json{ benchmarksuite::file_handle::get(std::string{ BNCH_SWT_STRING_ARRAYS_DIR } + "/" + std::string{ document_name.operator std::string_view() } + "-strings.json") };
		string_documents data{};
		parser.parseJson(data.values, array_json);
		data.documents.resize(data.values.size());
		for (uint64_t x = 0; x < data.values.size(); ++x) {
			parser.serializeJson(data.values[x], data.documents[x]);
			data.document_bytes += data.documents[x].size();
		}
		return data;
	}

	BNCH_SWT_HOST static void print(std::string_view test_name) {
		std::cout << stage_type::get_test_results(test_name).to_markdown() << std::endl;
	}

	BNCH_SWT_NOINLINE static void impl(jsonifier::jsonifier_core<>& parser) {
		std::cerr << "loading " << document_name.operator std::string_view() << std::endl;
		const string_documents data{ load(parser) };
		std::cerr << "running " << document_name.operator std::string_view() << " with " << data.documents.size() << " documents" << std::endl;
		tail_contender<document_name, jsonifier::string_tail_modes::cascade>::impl(parser, data);
		tail_contender<document_name, jsonifier::string_tail_modes::buffered>::impl(parser, data);
#if JSONIFIER_AVX512
		tail_contender<document_name, jsonifier::string_tail_modes::masked>::impl(parser, data);
#endif
		print(contenders::parse_test_name.operator std::string_view());
		print(contenders::parse_reused_test_name.operator std::string_view());
		print(contenders::serialize_test_name.operator std::string_view());
		print(contenders::serialize_reused_test_name.operator std::string_view());
	}
};

template<typename... test_types> struct string_array_tests {
	BNCH_SWT_HOST static void impl(jsonifier::jsonifier_core<>& parser) {
		(test_types::impl(parser), ...);
	}
};

using all_string_array_tests = string_array_tests<string_array_test<"apache-builds">, string_array_test<"canada">, string_array_test<"citmcatalog">, string_array_test<"discord">,
	string_array_test<"github-events">, string_array_test<"google-maps-response">, string_array_test<"instruments">, string_array_test<"marine-ik">, string_array_test<"random">,
	string_array_test<"twitter">>;

int32_t main() {
	try {
		benchmarksuite::pin_for_benchmark();
		jsonifier::jsonifier_core<> parser{};
		all_string_array_tests::impl(parser);
		std::cout << stage_type::get_all_results().to_csv() << std::endl;
		return 0;
	} catch (const std::exception& error) {
		std::cerr << "benchmarksuite-string-arrays failed: " << error.what() << std::endl;
		return 2;
	}
}

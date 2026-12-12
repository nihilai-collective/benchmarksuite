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

using stage_type = benchmarksuite::benchmark_stage<"string_arrays", benchmarksuite::stage_config_data{ .max_time_in_s = 10 }>;

struct string_documents {
	std::vector<std::string> documents{};
	std::vector<std::string> values{};
	uint64_t document_bytes{};
};

struct schema_aware_parse_fresh {
	BNCH_SWT_HOST static uint64_t impl(jsonifier::jsonifier_core<>& parser, const string_documents& data) {
		for (const std::string& document: data.documents) {
			std::string value{};
			parser.parseJson(value, document);
			benchmarksuite::do_not_optimize_away(value);
		}
		return data.document_bytes;
	}
};

struct schema_aware_parse_reused {
	BNCH_SWT_HOST static uint64_t impl(jsonifier::jsonifier_core<>& parser, const string_documents& data, std::string& value) {
		for (const std::string& document: data.documents) {
			parser.parseJson(value, document);
			benchmarksuite::do_not_optimize_away(value);
		}
		return data.document_bytes;
	}
};

struct generic_parse_fresh {
	BNCH_SWT_HOST static uint64_t impl(jsonifier::jsonifier_core<>& parser, const string_documents& data) {
		for (const std::string& document: data.documents) {
			std::string value{};
			static_cast<void>(parser.iterate(document).getString(value));
			benchmarksuite::do_not_optimize_away(value);
		}
		return data.document_bytes;
	}
};

struct generic_parse_reused {
	BNCH_SWT_HOST static uint64_t impl(jsonifier::jsonifier_core<>& parser, const string_documents& data, std::string& value) {
		for (const std::string& document: data.documents) {
			static_cast<void>(parser.iterate(document).getString(value));
			benchmarksuite::do_not_optimize_away(value);
		}
		return data.document_bytes;
	}
};

struct schema_aware_serialize_fresh {
	BNCH_SWT_HOST static uint64_t impl(jsonifier::jsonifier_core<>& parser, const string_documents& data) {
		for (const std::string& value: data.values) {
			std::string document{};
			parser.serializeJson(value, document);
			benchmarksuite::do_not_optimize_away(document);
		}
		return data.document_bytes;
	}
};

struct schema_aware_serialize_reused {
	BNCH_SWT_HOST static uint64_t impl(jsonifier::jsonifier_core<>& parser, const string_documents& data, std::string& document) {
		for (const std::string& value: data.values) {
			parser.serializeJson(value, document);
			benchmarksuite::do_not_optimize_away(document);
		}
		return data.document_bytes;
	}
};

template<benchmarksuite::string_literal document_name> struct string_array_test {
	static constexpr benchmarksuite::string_literal serialize_reused_test_name{ document_name + "-serialize-reused" };
	static constexpr benchmarksuite::string_literal parse_reused_test_name{ document_name + "-parse-reused" };
	static constexpr benchmarksuite::string_literal serialize_test_name{ document_name + "-serialize" };
	static constexpr benchmarksuite::string_literal parse_test_name{ document_name + "-parse" };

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

	BNCH_SWT_HOST static void impl(jsonifier::jsonifier_core<>& parser) {
		const string_documents data{ load(parser) };
		std::string reused{};
		stage_type::run_benchmark<parse_test_name, "jsonifier-schema-aware", schema_aware_parse_fresh>(parser, data);
		stage_type::run_benchmark<parse_test_name, "jsonifier-generic", generic_parse_fresh>(parser, data);
		stage_type::run_benchmark<parse_reused_test_name, "jsonifier-schema-aware", schema_aware_parse_reused>(parser, data, reused);
		stage_type::run_benchmark<parse_reused_test_name, "jsonifier-generic", generic_parse_reused>(parser, data, reused);
		stage_type::run_benchmark<serialize_test_name, "jsonifier-schema-aware", schema_aware_serialize_fresh>(parser, data);
		stage_type::run_benchmark<serialize_reused_test_name, "jsonifier-schema-aware", schema_aware_serialize_reused>(parser, data, reused);
		print(parse_test_name.operator std::string_view());
		print(parse_reused_test_name.operator std::string_view());
		print(serialize_test_name.operator std::string_view());
		print(serialize_reused_test_name.operator std::string_view());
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
	benchmarksuite::pin_for_benchmark();
	jsonifier::jsonifier_core<> parser{};
	all_string_array_tests::impl(parser);
	std::cout << stage_type::get_all_results().to_csv() << std::endl;
	return 0;
}

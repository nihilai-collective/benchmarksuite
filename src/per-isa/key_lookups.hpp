/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * src/per-isa/key_lookups.hpp
 */
#pragma once

#include <benchmarksuite>
#include <filesystem>
#include <algorithm>
#include <iostream>
#include <iterator>
#include <fstream>
#include <cstdint>
#include <cstring>
#include <random>
#include <string>
#include <vector>
#include "bounded.hpp"
#include "neon.hpp"
#include "avx.hpp"

namespace key_lookups {

	static constexpr uint64_t runLength{ 512 };
	static constexpr uint64_t runCount{ 8 };

	struct lookup_trace {
		std::mt19937_64 engine{ 0x5EEDull };
		std::vector<uint64_t> selected{};
		std::vector<uint64_t> offsets{};
		std::string document{};
		uint64_t byte_count{};

		BNCH_SWT_NOINLINE bool load(const std::string& document_name, const uint64_t length) {
			std::ifstream document_file{ std::filesystem::path{ CORPUS_DIR } / (document_name + " Test (Minified).json"), std::ios::binary };
			document.assign(std::istreambuf_iterator<char>{ document_file }, std::istreambuf_iterator<char>{});
			std::ifstream trace_file{ std::filesystem::path{ KEY_LOOKUP_DIR } / (document_name + " " + std::to_string(length) + ".txt") };
			uint64_t document_size{};
			trace_file >> document_size;
			uint64_t delta{};
			uint64_t offset{};
			while (trace_file >> delta) {
				offset += delta;
				offsets.emplace_back(offset);
			}
			const bool valid{ document_size != 0 && document_size == document.size() && !offsets.empty() && offsets.back() < document_size };
			if (!valid) {
				std::cout << "key lookups for " << document_name << " do not match the document" << std::endl;
			}
			return valid;
		}

		BNCH_SWT_NOINLINE void select() {
			selected.clear();
			byte_count = 0;
			for (uint64_t run = 0; run < runCount; ++run) {
				const uint64_t start{ engine() % offsets.size() };
				for (uint64_t x = 0; x < runLength; ++x) {
					const uint64_t offset{ offsets[(start + x) % offsets.size()] };
					selected.emplace_back(offset);
					byte_count += document.find('"', offset) + 1 - offset;
				}
			}
		}
	};

	template<uint64_t length> struct std_lookup {
		JSONIFIER_INLINE static const char* impl(const char* data, const uint64_t remaining) noexcept {
			return static_cast<const char*>(std::memchr(data, '"', remaining < length ? remaining : length));
		}
	};

	template<uint64_t length> struct current_lookup {
		JSONIFIER_INLINE static const char* impl(const char* data, const uint64_t remaining) noexcept {
			return jsonifier::internal::memchar<'"', char>::impl(data, remaining < length ? remaining : length);
		}
	};

	template<uint64_t length> struct per_isa_lookup {
		JSONIFIER_INLINE static const char* impl(const char* data, const uint64_t remaining) noexcept {
			using kernel_type = per_isa::cascading_memchar<per_isa::native_memchar<static_cast<uint8_t>('"')>>;
			const uint8_t* const start{ std::bit_cast<const uint8_t*>(data) };
			return std::bit_cast<const char*>(kernel_type::impl(start, remaining < length ? remaining : length));
		}
	};

	template<uint64_t length> struct bounded_lookup {
		JSONIFIER_INLINE static const char* impl(const char* data, const uint64_t remaining) noexcept {
			return per_isa::bounded_memchar<'"', length, char>::impl(data, remaining);
		}
	};

	template<typename kernel_type> struct lookup_runner {
		BNCH_SWT_HOST static void before(lookup_trace& trace) {
			trace.select();
		}

		BNCH_SWT_HOST static uint64_t impl(lookup_trace& trace) {
			const char* const data{ trace.document.data() };
			const uint64_t size{ trace.document.size() };
			uint64_t positions{};
			for (const uint64_t offset: trace.selected) {
				const char* const found{ kernel_type::impl(data + offset, size - offset) };
				positions += found != nullptr ? static_cast<uint64_t>(found - data) : 1u;
			}
			benchmarksuite::do_not_optimize_away(positions);
			return trace.byte_count;
		}
	};

	template<typename kernel_type, uint64_t length> BNCH_SWT_NOINLINE uint64_t failures(const lookup_trace& trace) {
		uint64_t count{};
		for (const uint64_t offset: trace.offsets) {
			const uint64_t position{ trace.document.find('"', offset) };
			const char* const expected{ position - offset < length ? trace.document.data() + position : nullptr };
			count += kernel_type::impl(trace.document.data() + offset, trace.document.size() - offset) == expected ? 0u : 1u;
		}
		return count;
	}

	using stage_type = benchmarksuite::benchmark_stage<"key-lookups",
		benchmarksuite::stage_config_data{ .max_time_in_s = 8, .clear_cpu_caches_before_iterations = false, .include_non_converged_results = true }>;

	template<benchmarksuite::string_literal test_name, uint64_t length> BNCH_SWT_NOINLINE bool run(const std::string& document_name) {
		lookup_trace trace{};
		if (!trace.load(document_name, length)) {
			return false;
		}
		const uint64_t failure_count{ failures<current_lookup<length>, length>(trace) + failures<per_isa_lookup<length>, length>(trace) +
			failures<bounded_lookup<length>, length>(trace) };
		std::cout << "verify " << document_name << " " << length << ": " << (failure_count == 0 ? "ok" : "MISMATCH") << " (" << trace.offsets.size() << " lookups, failures "
				  << failure_count << ")" << std::endl;
		if (failure_count != 0) {
			return false;
		}
		stage_type::run_benchmark<test_name, "std::memchr", lookup_runner<std_lookup<length>>>(trace);
		stage_type::run_benchmark<test_name, "jsonifier-current", lookup_runner<current_lookup<length>>>(trace);
		stage_type::run_benchmark<test_name, "jsonifier-bounded", lookup_runner<bounded_lookup<length>>>(trace);
		stage_type::run_benchmark<test_name, "jsonifier-per-isa", lookup_runner<per_isa_lookup<length>>>(trace);
		std::cout << stage_type::get_test_results(test_name.operator std::string_view()).to_markdown() << std::endl;
		return true;
	}

	BNCH_SWT_NOINLINE bool run_all() {
		return run<"semantic-scholar-15", 15>("Semantic Scholar") && run<"twitter-34", 34>("Twitter") && run<"twitter-27", 27>("Twitter") &&
			run<"instruments-34", 34>("Instruments") && run<"instruments-18", 18>("Instruments") && run<"instruments-17", 17>("Instruments");
	}

}

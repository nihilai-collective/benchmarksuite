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
#include <chrono>
#include <array>
#include <random>
#include <string>
#include <vector>
#include <string_view>
#include "stage_config.hpp"
#include "bounded.hpp"
#include "neon.hpp"
#include "avx.hpp"

namespace key_lookups {

	static constexpr uint64_t runLength{ 512 };
	static constexpr uint64_t runCount{ 8 };
	static constexpr uint64_t contenderCount{ 4 };
	static constexpr uint64_t timingRounds{ 32 };
	static constexpr uint64_t timingsPerRound{ 128 };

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

	using stage_type = benchmarksuite::benchmark_stage<"key-lookups", config>;

	template<uint64_t index, uint64_t length> struct contender;

	template<uint64_t length> struct contender<0, length> {
		static constexpr benchmarksuite::string_literal name{ "std::memchr" };
		using lookup_type = std_lookup<length>;
	};

	template<uint64_t length> struct contender<1, length> {
		static constexpr benchmarksuite::string_literal name{ "jsonifier-current" };
		using lookup_type = current_lookup<length>;
	};

	template<uint64_t length> struct contender<2, length> {
		static constexpr benchmarksuite::string_literal name{ "jsonifier-bounded" };
		using lookup_type = bounded_lookup<length>;
	};

	template<uint64_t length> struct contender<3, length> {
		static constexpr benchmarksuite::string_literal name{ "jsonifier-per-isa" };
		using lookup_type = per_isa_lookup<length>;
	};

	template<benchmarksuite::string_literal test_name, uint64_t length, uint64_t rotation, typename integer_sequence> struct contender_runner;

	template<benchmarksuite::string_literal test_name, uint64_t length, uint64_t rotation, uint64_t... positions>
	struct contender_runner<test_name, length, rotation, jsonifier::internal::integer_sequence<positions...>> {
		BNCH_SWT_NOINLINE static void impl(lookup_trace& trace) {
			(run_contender<contender<(rotation + positions) % contenderCount, length>>(trace), ...);
		}

	  protected:
		template<typename contender_type> BNCH_SWT_NOINLINE static void run_contender(lookup_trace& trace) {
			stage_type::run_benchmark<test_name, contender_type::name, lookup_runner<typename contender_type::lookup_type>>(trace);
		}
	};

	template<uint64_t length, typename integer_sequence> struct timing_profile;

	template<uint64_t length, uint64_t... indices> struct timing_profile<length, jsonifier::internal::integer_sequence<indices...>> {
		std::array<std::vector<double>, contenderCount> timings{};

		template<uint64_t index> BNCH_SWT_NOINLINE void record(lookup_trace& trace) {
			using runner_type = lookup_runner<typename contender<index, length>::lookup_type>;
			for (uint64_t x = 0; x < timingsPerRound; ++x) {
				runner_type::before(trace);
				const auto start = std::chrono::steady_clock::now();
				runner_type::impl(trace);
				const auto end = std::chrono::steady_clock::now();
				timings[index].emplace_back(std::chrono::duration<double, std::nano>{ end - start }.count());
			}
		}

		BNCH_SWT_NOINLINE void record_rotated(lookup_trace& trace) {
			for (uint64_t round = 0; round < timingRounds; ++round) {
				for (uint64_t position = 0; position < contenderCount; ++position) {
					switch ((round + position) % contenderCount) {
						case 0: {
							record<0>(trace);
							break;
						}
						case 1: {
							record<1>(trace);
							break;
						}
						case 2: {
							record<2>(trace);
							break;
						}
						default: {
							record<3>(trace);
							break;
						}
					}
				}
			}
		}

		BNCH_SWT_NOINLINE void print(const std::string_view test_name) {
			(print_contender<indices>(test_name), ...);
		}

	  protected:
		template<uint64_t index> BNCH_SWT_NOINLINE void print_contender(const std::string_view test_name) {
			std::vector<double>& values{ timings[index] };
			std::sort(values.begin(), values.end());
			const double median{ values[values.size() / 2] };
			const auto slow_begin = std::upper_bound(values.begin(), values.end(), median * 1.5);
			const double slow_share{ static_cast<double>(values.end() - slow_begin) * 100.0 / static_cast<double>(values.size()) };
			std::cout << "timing " << test_name << " " << contender<index, length>::name.operator std::string_view() << ": fastest " << values.front() << " ns, median " << median
					  << " ns, p90 " << values[values.size() * 9 / 10] << " ns, slower than 1.5x median " << slow_share << "%" << std::endl;
		}
	};

	template<benchmarksuite::string_literal test_name, uint64_t length, uint64_t rotation> BNCH_SWT_NOINLINE bool run(const std::string& document_name) {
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
		using sequence_type = jsonifier::internal::make_integer_sequence<contenderCount>;
		contender_runner<test_name, length, rotation, sequence_type>::impl(trace);
		std::cout << stage_type::get_test_results(test_name.operator std::string_view()).to_markdown() << std::endl;
		timing_profile<length, sequence_type> profile{};
		profile.record_rotated(trace);
		profile.print(test_name.operator std::string_view());
		return true;
	}

	BNCH_SWT_NOINLINE bool run_all() {
		return run<"semantic-scholar-15", 15, 0>("Semantic Scholar") && run<"twitter-34", 34, 1>("Twitter") && run<"twitter-27", 27, 2>("Twitter") &&
			run<"instruments-34", 34, 3>("Instruments") && run<"instruments-18", 18, 0>("Instruments") && run<"instruments-17", 17, 1>("Instruments");
	}

}

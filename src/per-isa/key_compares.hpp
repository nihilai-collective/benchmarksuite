/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * src/per-isa/key_compares.hpp
 */
#pragma once

#include <benchmarksuite>
#include <string_view>
#include <functional>
#include <filesystem>
#include <algorithm>
#include <iostream>
#include <iterator>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <chrono>
#include <random>
#include <string>
#include <vector>
#include <array>
#include <bit>
#include "cascading_literals.hpp"
#include "stage_config.hpp"
#include "bool_literals.hpp"
#include "literals.hpp"

namespace key_compares {

	static constexpr uint64_t comparesPerRun{ 4096 };
	static constexpr uint64_t contenderCount{ 7 };
	static constexpr uint64_t timingRounds{ 32 };
	static constexpr uint64_t timingsPerRound{ 128 };

	using stage_type = benchmarksuite::benchmark_stage<"key-compares", config>;

	template<auto string> struct std_compare {
		JSONIFIER_INLINE static bool impl(const uint8_t* data, const uint64_t remaining) noexcept {
			return remaining >= string.size() && std::memcmp(data, string.data(), string.size()) == 0;
		}
	};

	template<auto string> struct runtime_compare {
		JSONIFIER_INLINE static bool impl(const uint8_t* data, const uint64_t remaining) noexcept {
			return remaining >= string.size() && jsonifier::internal::comparison::compare(data, string.data(), string.size());
		}
	};

	template<uint64_t index> struct contender;

	template<> struct contender<0> {
		static constexpr benchmarksuite::string_literal name{ "std::memcmp" };
		template<auto string> using compare_type = std_compare<string>;
	};

	template<> struct contender<1> {
		static constexpr benchmarksuite::string_literal name{ "jsonifier-comparison" };
		template<auto string> using compare_type = runtime_compare<string>;
	};

	template<> struct contender<2> {
		static constexpr benchmarksuite::string_literal name{ "jsonifier-literal" };
		template<auto string> using compare_type = per_isa::exact_literal<string>;
	};

	template<> struct contender<3> {
		static constexpr benchmarksuite::string_literal name{ "jsonifier-windowed" };
		template<auto string> using compare_type = per_isa::windowed_literal<string>;
	};

	template<> struct contender<4> {
		static constexpr benchmarksuite::string_literal name{ "jsonifier-bool" };
		template<auto string> using compare_type = per_isa::bool_literal<string>;
	};

	template<> struct contender<5> {
		static constexpr benchmarksuite::string_literal name{ "jsonifier-cascade" };
		template<auto string> using compare_type = per_isa::cascading_literal<string>;
	};

	template<> struct contender<6> {
		static constexpr benchmarksuite::string_literal name{ "jsonifier-overlap" };
		template<auto string> using compare_type = per_isa::overlapping_literal<string>;
	};

	struct compare_trace {
		std::mt19937_64 engine{ 0x5EEDull };
		std::vector<std::vector<uint64_t>> offsets{};
		std::vector<uint64_t> selected{};
		std::string document{};
		uint64_t object_count{};
		uint64_t byte_count{};

		BNCH_SWT_NOINLINE void load(const std::string& document_name) {
			std::ifstream document_file{ std::filesystem::path{ CORPUS_DIR } / (document_name + " Test (Minified).json"), std::ios::binary };
			document.assign(std::istreambuf_iterator<char>{ document_file }, std::istreambuf_iterator<char>{});
		}

		BNCH_SWT_NOINLINE void locate(const std::string_view literal) {
			std::vector<uint64_t>& positions{ offsets.emplace_back() };
			for (uint64_t offset = document.find(literal); offset != std::string::npos; offset = document.find(literal, offset + 1)) {
				positions.emplace_back(offset);
			}
		}

		BNCH_SWT_NOINLINE void select() {
			selected.clear();
			const uint64_t start{ engine() };
			for (uint64_t object = 0; object < object_count; ++object) {
				for (const std::vector<uint64_t>& positions: offsets) {
					selected.emplace_back(positions[(start % positions.size() + object) % positions.size()]);
				}
			}
		}
	};

	template<jsonifier::internal::string_literal name> struct member_literal {
		static constexpr auto value{ jsonifier::internal::string_literal{ ",\"" } + name + jsonifier::internal::string_literal{ "\":" } };
	};

	template<jsonifier::internal::string_literal... names> struct key_set {
		static constexpr uint64_t size{ sizeof...(names) };
		static constexpr uint64_t byteCount{ (member_literal<names>::value.size() + ...) };

		BNCH_SWT_NOINLINE static bool load(compare_trace& trace, const std::string& document_name) {
			trace.load(document_name);
			(trace.locate(std::string_view{ member_literal<names>::value.data(), member_literal<names>::value.size() }), ...);
			trace.object_count = comparesPerRun / size;
			trace.byte_count   = trace.object_count * byteCount;
			const bool valid{ std::none_of(trace.offsets.begin(), trace.offsets.end(), std::mem_fn(&std::vector<uint64_t>::empty)) };
			if (!valid) {
				std::cout << "key compares for " << document_name << " are missing a key" << std::endl;
			}
			return valid;
		}

		template<typename contender_type> JSONIFIER_INLINE static uint64_t misses(const uint8_t* data, const uint64_t documentSize, const uint64_t* positions) noexcept {
			uint64_t count{};
			(check<typename contender_type::template compare_type<member_literal<names>::value>>(data, documentSize, *positions++, count), ...);
			return count;
		}

		template<typename contender_type> BNCH_SWT_NOINLINE static uint64_t failures(const compare_trace& trace) {
			return (literalFailures<typename contender_type::template compare_type<member_literal<names>::value>, member_literal<names>::value>(trace) + ...);
		}

	  protected:
		template<typename compare_type> JSONIFIER_INLINE static void check(const uint8_t* data, const uint64_t documentSize, const uint64_t offset, uint64_t& count) noexcept {
			if (!compare_type::impl(data + offset, documentSize - offset)) [[unlikely]] {
				++count;
			}
		}

		template<typename compare_type, auto string> BNCH_SWT_NOINLINE static uint64_t literalFailures(const compare_trace& trace) {
			uint64_t count{};
			for (const std::vector<uint64_t>& positions: trace.offsets) {
				for (const uint64_t offset: positions) {
					const uint8_t* const data{ std::bit_cast<const uint8_t*>(trace.document.data()) + offset };
					const uint64_t remaining{ trace.document.size() - offset };
					const bool expected{ remaining >= string.size() && std::memcmp(data, string.data(), string.size()) == 0 };
					count += compare_type::impl(data, remaining) == expected ? 0u : 1u;
				}
			}
			for (uint64_t room = 0; room <= 72; ++room) {
				std::vector<uint8_t> buffer(string.size() + room, static_cast<uint8_t>('#'));
				std::copy_n(string.data(), string.size(), buffer.data());
				count += compare_type::impl(buffer.data(), buffer.size()) ? 0u : 1u;
				for (uint64_t x = 0; x < string.size(); ++x) {
					buffer[x] ^= 0x01u;
					count += compare_type::impl(buffer.data(), buffer.size()) ? 1u : 0u;
					buffer[x] ^= 0x81u;
					count += compare_type::impl(buffer.data(), buffer.size()) ? 1u : 0u;
					buffer[x] ^= 0x80u;
				}
				count += compare_type::impl(buffer.data(), string.size() - 1) ? 1u : 0u;
			}
			return count;
		}
	};

	template<typename key_set_type, typename contender_type> struct compare_runner {
		BNCH_SWT_HOST static void before(compare_trace& trace) {
			trace.select();
		}

		BNCH_SWT_HOST static uint64_t impl(compare_trace& trace) {
			const uint8_t* const data{ std::bit_cast<const uint8_t*>(trace.document.data()) };
			const uint64_t* positions{ trace.selected.data() };
			const uint64_t documentSize{ trace.document.size() };
			uint64_t misses{};
			for (uint64_t object = 0; object < trace.object_count; ++object) {
				misses += key_set_type::template misses<contender_type>(data, documentSize, positions);
				positions += key_set_type::size;
			}
			benchmarksuite::do_not_optimize_away(misses);
			return trace.byte_count;
		}
	};

	template<benchmarksuite::string_literal test_name, typename key_set_type, uint64_t rotation, typename integer_sequence> struct compare_test;

	template<benchmarksuite::string_literal test_name, typename key_set_type, uint64_t rotation, uint64_t... indices>
	struct compare_test<test_name, key_set_type, rotation, jsonifier::internal::integer_sequence<indices...>> {
		std::array<std::vector<double>, contenderCount> timings{};

		BNCH_SWT_NOINLINE bool impl(const std::string& document_name) {
			compare_trace trace{};
			if (!key_set_type::load(trace, document_name)) {
				return false;
			}
			const uint64_t failure_count{ (key_set_type::template failures<contender<indices>>(trace) + ...) };
			std::cout << "verify " << test_name.operator std::string_view() << ": " << (failure_count == 0 ? "ok" : "MISMATCH") << " (failures " << failure_count << ")"
					  << std::endl;
			if (failure_count != 0) {
				return false;
			}
			(benchmark<contender<(rotation + indices) % contenderCount>>(trace), ...);
			std::cout << stage_type::get_test_results(test_name.operator std::string_view()).to_markdown() << std::endl;
			for (uint64_t round = 0; round < timingRounds; ++round) {
				(recordWhen<indices>(trace, round), ...);
				(recordWhen<indices>(trace, round + 1), ...);
				(recordWhen<indices>(trace, round + 2), ...);
				(recordWhen<indices>(trace, round + 3), ...);
				(recordWhen<indices>(trace, round + 4), ...);
				(recordWhen<indices>(trace, round + 5), ...);
				(recordWhen<indices>(trace, round + 6), ...);
			}
			(print<indices>(), ...);
			return true;
		}

	  protected:
		template<typename contender_type> BNCH_SWT_NOINLINE static void benchmark(compare_trace& trace) {
			stage_type::run_benchmark<test_name, contender_type::name, compare_runner<key_set_type, contender_type>>(trace);
		}

		template<uint64_t index> BNCH_SWT_NOINLINE void recordWhen(compare_trace& trace, const uint64_t turn) {
			using runner_type = compare_runner<key_set_type, contender<index>>;
			if (turn % contenderCount != index) {
				return;
			}
			for (uint64_t x = 0; x < timingsPerRound; ++x) {
				runner_type::before(trace);
				const auto start = std::chrono::steady_clock::now();
				runner_type::impl(trace);
				const auto end = std::chrono::steady_clock::now();
				timings[index].emplace_back(std::chrono::duration<double, std::nano>{ end - start }.count());
			}
		}

		template<uint64_t index> BNCH_SWT_NOINLINE void print() {
			std::vector<double>& values{ timings[index] };
			std::sort(values.begin(), values.end());
			std::cout << "timing " << test_name.operator std::string_view() << " " << contender<index>::name.operator std::string_view() << ": fastest " << values.front()
					  << " ns, median " << values[values.size() / 2] << " ns, p90 " << values[values.size() * 9 / 10] << " ns" << std::endl;
		}
	};

	using twitter_user = key_set<"id_str", "name", "screen_name", "location", "description", "url", "entities", "protected", "followers_count", "friends_count", "listed_count",
		"created_at", "favourites_count", "utc_offset", "time_zone", "geo_enabled", "verified", "statuses_count", "lang", "contributors_enabled", "is_translator",
		"is_translation_enabled", "profile_background_color", "profile_background_image_url", "profile_background_image_url_https", "profile_background_tile", "profile_image_url",
		"profile_image_url_https", "profile_banner_url", "profile_link_color", "profile_sidebar_border_color", "profile_sidebar_fill_color", "profile_text_color",
		"profile_use_background_image", "default_profile", "default_profile_image", "following", "follow_request_sent", "notifications">;

	using semantic_scholar_paper = key_set<"magId", "journalVolume", "journalPages", "pmid", "fieldsOfStudy", "year", "outCitations", "s2Url", "s2PdfUrl", "id", "authors",
		"journalName", "paperAbstract", "inCitations", "pdfUrls", "title", "doi", "sources", "doiUrl", "venue">;

	using instruments_instrument = key_set<"default_filter_cutoff_enabled", "default_filter_mode", "default_filter_resonance", "default_filter_resonance_enabled", "default_pan",
		"duplicate_check_type", "duplicate_note_action", "fadeout", "global_volume", "graph_insert", "legacy_filename", "midi_bank", "midi_channel", "midi_drum_set",
		"midi_program", "name", "new_note_action", "note_map", "panning_envelope", "pitch_envelope", "pitch_pan_center", "pitch_pan_separation", "pitch_to_tempo_lock",
		"random_cutoff_weight", "random_pan_weight", "random_resonance_weight", "random_volume_weight", "sample_map", "tuning", "volume_envelope", "volume_ramp_down",
		"volume_ramp_up">;

	using update_center_plugin = key_set<"dependencies", "developers", "excerpt", "gav", "labels", "name", "previousTimestamp", "previousVersion", "releaseTimestamp",
		"requiredCore", "scm", "sha1", "title", "url", "version", "wiki">;

	using discord_role = key_set<"name", "description", "permissions", "position", "color", "hoist", "managed", "mentionable", "icon", "unicode_emoji", "flags", "tags">;

	using marine_ik_key = key_set<"time", "scl", "pos">;

	template<benchmarksuite::string_literal test_name, typename key_set_type, uint64_t rotation> BNCH_SWT_NOINLINE bool run(const std::string& document_name) {
		compare_test<test_name, key_set_type, rotation, jsonifier::internal::make_integer_sequence<contenderCount>> test{};
		return test.impl(document_name);
	}

	BNCH_SWT_NOINLINE bool run_all() {
		return run<"twitter-user", twitter_user, 0>("Twitter") && run<"semantic-scholar-paper", semantic_scholar_paper, 1>("Semantic Scholar") &&
			run<"instruments-instrument", instruments_instrument, 2>("Instruments") && run<"update-center-plugin", update_center_plugin, 3>("Update Center") &&
			run<"discord-role", discord_role, 0>("Discord") && run<"marine-ik-key", marine_ik_key, 1>("Marine IK");
	}

}

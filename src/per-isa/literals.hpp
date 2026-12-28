/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * src/per-isa/literals.hpp
 */
#pragma once

#include "common.hpp"
#include <algorithm>
#include <bit>

namespace per_isa {

	template<uint64_t length> struct windowed_literal_traits {
#if JSONIFIER_AVX512 || JSONIFIER_AVX2
		static constexpr uint64_t listIndex{ length > 16 ? 1 : 2 };
#else
		static constexpr uint64_t listIndex{ 2 };
#endif
		using type_list_element = jsonifier::internal::type_list_element_t<listIndex, simd::avx_list>;
		using simd_type			= typename type_list_element::type::type;
		static constexpr uint64_t vectorSize{ type_list_element::bytesProcessed };
		static constexpr uint64_t stepCount{ (length + vectorSize - 1) / vectorSize };
		static constexpr uint64_t windowSize{ std::max(length, vectorSize) };
		static constexpr bool masked{ length < vectorSize };
	};

	template<auto string, uint64_t offset, uint64_t vectorSize, bool maskBytes> struct literal_bytes {
		alignas(vectorSize) uint8_t values[vectorSize]{};

		consteval literal_bytes() noexcept {
			for (uint64_t x = 0; x < vectorSize && offset + x < string.size(); ++x) {
				values[x] = maskBytes ? static_cast<uint8_t>(0xFFu) : static_cast<uint8_t>(string[offset + x]);
			}
		}
	};

	template<auto string, uint64_t offset, uint64_t vectorSize> struct literal_window {
		static constexpr literal_bytes<string, offset, vectorSize, false> bytes{};
		static constexpr literal_bytes<string, offset, vectorSize, true> mask{};
	};

	template<auto string, typename integer_sequence> struct windowed_literal_steps;

	template<auto string, uint64_t... indices> struct windowed_literal_steps<string, jsonifier::internal::integer_sequence<indices...>>
		: public windowed_literal_traits<string.size()> {
		using traits_type = windowed_literal_traits<string.size()>;
		using simd_type	  = typename traits_type::simd_type;

		JSONIFIER_INLINE static bool impl(const uint8_t* data) noexcept {
			if constexpr (traits_type::masked) {
				return maskedMatch(difference<0>(data), simd::gatherValues<simd_type>(literal_window<string, 0, traits_type::vectorSize>::mask.values));
			} else {
				simd_type result{ difference<0>(data) };
				((result = combine<indices>(result, data)), ...);
				return static_cast<bool>(simd::opTest(result));
			}
		}

	  protected:
		template<uint64_t index> JSONIFIER_INLINE static simd_type combine(const simd_type result, const uint8_t* data) noexcept {
			if constexpr (index == 0) {
				return result;
			} else {
				return simd::opOr(result, difference<index>(data));
			}
		}

		template<uint64_t index> JSONIFIER_INLINE static simd_type difference(const uint8_t* data) noexcept {
			static constexpr uint64_t offset{ std::min(index * traits_type::vectorSize, traits_type::windowSize - traits_type::vectorSize) };
			return simd::opXor(simd::gatherValuesU<simd_type>(data + offset),
				simd::gatherValues<simd_type>(literal_window<string, offset, traits_type::vectorSize>::bytes.values));
		}

		JSONIFIER_INLINE static bool maskedMatch(const simd_type value, const simd_type mask) noexcept {
#if JSONIFIER_ARCH_X64
			if constexpr (traits_type::vectorSize == 32) {
				return _mm256_testz_si256(value, mask) != 0;
			} else {
				return _mm_testz_si128(value, mask) != 0;
			}
#else
			return static_cast<bool>(simd::opTest(simd::opAnd(value, mask)));
#endif
		}
	};

	template<template<uint64_t> typename blocks, uint64_t width, auto string, typename integer_sequence> struct overlapped_literal_steps;

	template<template<uint64_t> typename blocks, uint64_t width, auto string, uint64_t... indices>
	struct overlapped_literal_steps<blocks, width, string, jsonifier::internal::integer_sequence<indices...>> {
		JSONIFIER_INLINE static bool impl(const uint8_t* data) noexcept {
			auto result{ difference<0>(data) };
			((result = blocks<width>::combine(result, difference<indices + 1>(data))), ...);
			return blocks<width>::allZero(result);
		}

	  protected:
		template<uint64_t index> JSONIFIER_INLINE static auto difference(const uint8_t* data) noexcept {
			static constexpr uint64_t offset{ std::min(index * width, string.size() - width) };
			return blocks<width>::difference(data + offset, literal_window<string, offset, width>::bytes.values);
		}
	};

	template<uint64_t length, uint64_t widest> struct overlapped_literal_traits {
		static constexpr uint64_t width{ std::min(std::bit_floor(length), widest) };
		static constexpr uint64_t extraSteps{ (length - 1) / width };
	};

	template<template<uint64_t> typename blocks, uint64_t widest, auto string> using overlapped_literal =
		overlapped_literal_steps<blocks, overlapped_literal_traits<string.size(), widest>::width, string,
			jsonifier::internal::make_integer_sequence<overlapped_literal_traits<string.size(), widest>::extraSteps>>;

	template<auto string> struct word_literal {
		static constexpr uint64_t lowBytes{ std::min(std::bit_floor(string.size()), uint64_t{ 8 }) };
		static constexpr uint64_t remainder{ string.size() - lowBytes };
#if JSONIFIER_ARCH_X64
		static constexpr uint64_t highBytes{ std::bit_ceil(remainder) };
#else
		static constexpr uint64_t highBytes{ lowBytes };
#endif

		JSONIFIER_INLINE static bool impl(const uint8_t* data) noexcept {
			if constexpr (remainder == 0) {
				return difference<0, lowBytes>(data) == 0;
			} else {
				return (difference<0, lowBytes>(data) | difference<string.size() - highBytes, highBytes>(data)) == 0;
			}
		}

	  protected:
		template<uint64_t offset, uint64_t width> JSONIFIER_INLINE static uint64_t difference(const uint8_t* data) noexcept {
			using word_type = jsonifier::internal::convert_length_to_int_t<width>;
			static constexpr word_type literal{ std::bit_cast<word_type>(literal_window<string, offset, width>::bytes) };
			return static_cast<uint64_t>(static_cast<word_type>(loader<word_type>::impl(data + offset) ^ literal));
		}
	};

	template<auto string> struct exact_literal {
		JSONIFIER_INLINE static bool impl(const uint8_t* data, const uint64_t remaining) noexcept {
			return remaining >= string.size() && jsonifier::internal::string_literal_comparator_impl<decltype(string), string>::impl(data) != nullptr;
		}
	};

	template<auto string> struct windowed_literal {
		using traits_type = windowed_literal_traits<string.size()>;
		static constexpr bool singleLoad{ std::has_single_bit(string.size()) && string.size() <= traits_type::vectorSize };

		JSONIFIER_INLINE static bool impl(const uint8_t* data, const uint64_t remaining) noexcept {
			if constexpr (singleLoad) {
				return exact_literal<string>::impl(data, remaining);
			} else {
				if (remaining >= traits_type::windowSize) [[likely]] {
					return windowed_literal_steps<string, jsonifier::internal::make_integer_sequence<traits_type::stepCount>>::impl(data);
				}
				return nearEnd(data, remaining);
			}
		}

	  protected:
		JSONIFIER_NOINLINE static bool nearEnd(const uint8_t* data, const uint64_t remaining) noexcept {
			return exact_literal<string>::impl(data, remaining);
		}
	};

}

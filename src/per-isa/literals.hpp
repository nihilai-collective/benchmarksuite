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

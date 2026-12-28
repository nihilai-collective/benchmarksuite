/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * src/per-isa/bounded.hpp
 */
#pragma once

#include "common.hpp"

namespace per_isa {

	template<uint64_t length> struct bounded_memchar_traits {
		static_assert(length > 0, "Sorry, but the searched length must be non-zero.");
#if JSONIFIER_AVX512 || JSONIFIER_AVX2
		static constexpr uint64_t listIndex{ length > 16 ? 1 : 2 };
#else
		static constexpr uint64_t listIndex{ 2 };
#endif
		using type_list_element = jsonifier::internal::type_list_element_t<listIndex, simd::avx_list>;
		using simd_type			= typename type_list_element::type::type;
		using integer_type		= typename type_list_element::integer_type;
		static constexpr uint64_t vectorSize{ type_list_element::bytesProcessed };
		static constexpr uint64_t stepCount{ (length + vectorSize - 1) / vectorSize };
		static constexpr uint64_t windowSize{ stepCount * vectorSize };
	};

	template<char valueNewer, uint64_t length, typename char_type, typename integer_sequence> struct bounded_memchar_steps;

	template<char valueNewer, uint64_t length, typename char_type, uint64_t... indices>
	struct bounded_memchar_steps<valueNewer, length, char_type, jsonifier::internal::integer_sequence<indices...>> : public bounded_memchar_traits<length> {
		using traits_type  = bounded_memchar_traits<length>;
		using simd_type	   = typename traits_type::simd_type;
		using integer_type = typename traits_type::integer_type;

		JSONIFIER_INLINE static const char_type* impl(const char_type* data) noexcept {
			const simd_type searchValue{ simd::setValues<simd_type, static_cast<uint8_t>(valueNewer)>() };
			const char_type* result{ nullptr };
			static_cast<void>((step<indices>(data, searchValue, result) || ...));
			return result;
		}

	  protected:
		template<uint64_t index> JSONIFIER_INLINE static bool step(const char_type* data, const simd_type searchValue, const char_type*& result) noexcept {
			static constexpr uint64_t offset{ index * traits_type::vectorSize };
			const integer_type mask{ static_cast<integer_type>(simd::opCmpEq(simd::gatherValuesU<simd_type>(data + offset), searchValue)) };
			if (mask != 0) [[likely]] {
				const uint64_t position{ offset + simd::postCmpTzcntUnsafe(mask) };
				if constexpr (offset + traits_type::vectorSize > length) {
					result = position < length ? data + position : nullptr;
				} else {
					result = data + position;
				}
				return true;
			}
			return false;
		}
	};

	template<char valueNewer, uint64_t length, typename char_type> struct bounded_memchar {
		using traits_type = bounded_memchar_traits<length>;

		JSONIFIER_INLINE static const char_type* impl(const char_type* data, uint64_t remaining) noexcept {
			if (remaining >= traits_type::windowSize) [[likely]] {
				return bounded_memchar_steps<valueNewer, length, char_type, jsonifier::internal::make_integer_sequence<traits_type::stepCount>>::impl(data);
			}
			return nearEnd(data, remaining);
		}

	  protected:
		JSONIFIER_NOINLINE static const char_type* nearEnd(const char_type* data, uint64_t remaining) noexcept {
			return jsonifier::internal::memchar<valueNewer, char_type>::impl(data, remaining < length ? remaining : length);
		}
	};

}

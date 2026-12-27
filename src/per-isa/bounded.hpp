/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * src/per-isa/bounded.hpp
 */
#pragma once

#include "common.hpp"

namespace per_isa {

	template<char valueNewer, uint64_t length, typename char_type> struct bounded_memchar {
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

		JSONIFIER_INLINE static const char_type* impl(const char_type* data, uint64_t remaining) noexcept {
			if (remaining >= windowSize) [[likely]] {
				return step<0>(data, simd::setValues<simd_type, static_cast<uint8_t>(valueNewer)>());
			}
			return nearEnd(data, remaining);
		}

	  protected:
		template<uint64_t index> JSONIFIER_INLINE static const char_type* step(const char_type* data, const simd_type searchValue) noexcept {
			static constexpr uint64_t offset{ index * vectorSize };
			const integer_type mask{ static_cast<integer_type>(simd::opCmpEq(simd::gatherValuesU<simd_type>(data + offset), searchValue)) };
			if (mask != 0) [[likely]] {
				const uint64_t position{ offset + simd::postCmpTzcntUnsafe(mask) };
				if constexpr (offset + vectorSize > length) {
					return position < length ? data + position : nullptr;
				} else {
					return data + position;
				}
			}
			if constexpr (index + 1 < stepCount) {
				return step<index + 1>(data, searchValue);
			} else {
				return nullptr;
			}
		}

		JSONIFIER_NOINLINE static const char_type* nearEnd(const char_type* data, uint64_t remaining) noexcept {
			return jsonifier::internal::memchar<valueNewer, char_type>::impl(data, remaining < length ? remaining : length);
		}
	};

}

/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * src/per-isa/avx.hpp
 */
#pragma once

#include "common.hpp"

#if JSONIFIER_ANY_AVX

namespace per_isa {

	using simd128 = jsonifier::internal::jsonifier_simd_int_128;

	struct avx_comparison {
		static constexpr uint64_t shortLimit{ 15 };

		JSONIFIER_INLINE static bool equalShort(const uint8_t* lhs, const uint8_t* rhs, const uint64_t length) noexcept {
			if (page_guard::crosses(lhs, rhs)) [[unlikely]] {
				return short_comparison::coldImpl(lhs, rhs, length);
			}
			const uint64_t equal{ simd::opCmpEq(simd::gatherValuesU<simd128>(lhs), simd::gatherValuesU<simd128>(rhs)) };
			return (~equal & lowBits(length)) == 0;
		}

		JSONIFIER_INLINE static simd128 difference(const uint8_t* lhs, const uint8_t* rhs) noexcept {
			return simd::opXor(simd::gatherValuesU<simd128>(lhs), simd::gatherValuesU<simd128>(rhs));
		}

		JSONIFIER_INLINE static bool equal32(const uint8_t* lhs, const uint8_t* rhs, const uint64_t highOffset) noexcept {
			const simd128 low{ difference(lhs, rhs) };
			const simd128 high{ difference(lhs + highOffset, rhs + highOffset) };
			return simd::opTest(simd::opOr(low, high)) != 0;
		}

		JSONIFIER_INLINE static bool equal64(const uint8_t* lhs, const uint8_t* rhs, const uint64_t highOffset) noexcept {
			const simd128 low{ simd::opOr(difference(lhs, rhs), difference(lhs + 16, rhs + 16)) };
			const simd128 high{ simd::opOr(difference(lhs + highOffset, rhs + highOffset), difference(lhs + highOffset + 16, rhs + highOffset + 16)) };
			return simd::opTest(simd::opOr(low, high)) != 0;
		}

		JSONIFIER_INLINE static bool equalBlock(const uint8_t* lhs, const uint8_t* rhs) noexcept {
			return equal64(lhs, rhs, 32);
		}
	};

	template<uint8_t value> struct avx_memchar {
		static constexpr uint64_t shortLimit{ 15 };

		JSONIFIER_INLINE static const uint8_t* findShort(const uint8_t* data, const uint64_t length) noexcept {
			if (page_guard::crosses(data)) [[unlikely]] {
				return short_memchar<value>::coldImpl(data, length);
			}
			const uint64_t mask{ simd::opCmpEq(simd::gatherValuesU<simd128>(data), simd::setValues<simd128, value>()) & lowBits(length) };
			return mask != 0 ? data + std::countr_zero(mask) : nullptr;
		}

		JSONIFIER_INLINE static uint64_t matches32(const uint8_t* data, const uint64_t highOffset) noexcept {
			const simd128 needles{ simd::setValues<simd128, value>() };
			const uint64_t low{ simd::opCmpEq(simd::gatherValuesU<simd128>(data), needles) };
			const uint64_t high{ simd::opCmpEq(simd::gatherValuesU<simd128>(data + highOffset), needles) };
			return low | (high << 16);
		}

		JSONIFIER_INLINE static const uint8_t* find32(const uint8_t* data, const uint64_t highOffset) noexcept {
			const uint64_t mask{ matches32(data, highOffset) };
			return mask != 0 ? split_position<16>::impl(data, highOffset, static_cast<uint64_t>(std::countr_zero(mask))) : nullptr;
		}

		JSONIFIER_INLINE static const uint8_t* find64(const uint8_t* data, const uint64_t highOffset) noexcept {
			const uint64_t mask{ matches32(data, 16) | (matches32(data + highOffset, 16) << 32) };
			return mask != 0 ? split_position<32>::impl(data, highOffset, static_cast<uint64_t>(std::countr_zero(mask))) : nullptr;
		}

		JSONIFIER_INLINE static const uint8_t* findBlock(const uint8_t* data) noexcept {
			return find64(data, 32);
		}
	};

	#if JSONIFIER_AVX2 || JSONIFIER_AVX512

	using simd256 = jsonifier::internal::jsonifier_simd_int_256;

	struct avx2_comparison : public avx_comparison {
		JSONIFIER_INLINE static simd256 difference(const uint8_t* lhs, const uint8_t* rhs) noexcept {
			return simd::opXor(simd::gatherValuesU<simd256>(lhs), simd::gatherValuesU<simd256>(rhs));
		}

		JSONIFIER_INLINE static bool equal64(const uint8_t* lhs, const uint8_t* rhs, const uint64_t highOffset) noexcept {
			const simd256 low{ difference(lhs, rhs) };
			const simd256 high{ difference(lhs + highOffset, rhs + highOffset) };
			return simd::opTest(simd::opOr(low, high)) != 0;
		}

		JSONIFIER_INLINE static bool equalBlock(const uint8_t* lhs, const uint8_t* rhs) noexcept {
			return equal64(lhs, rhs, 32);
		}
	};

	template<uint8_t value> struct avx2_memchar : public avx_memchar<value> {
		JSONIFIER_INLINE static const uint8_t* find64(const uint8_t* data, const uint64_t highOffset) noexcept {
			const simd256 needles{ simd::setValues<simd256, value>() };
			const simd256 low{ simd::opCmpEqRaw(simd::gatherValuesU<simd256>(data), needles) };
			const simd256 high{ simd::opCmpEqRaw(simd::gatherValuesU<simd256>(data + highOffset), needles) };
			if (simd::opTest(simd::opOr(low, high)) != 0) {
				return nullptr;
			}
			const uint64_t lowMask{ static_cast<uint32_t>(simd::opBitMask(low)) };
			const uint64_t highMask{ static_cast<uint32_t>(simd::opBitMask(high)) };
			return split_position<32>::impl(data, highOffset, static_cast<uint64_t>(std::countr_zero(lowMask | (highMask << 32))));
		}

		JSONIFIER_INLINE static const uint8_t* findBlock(const uint8_t* data) noexcept {
			return find64(data, 32);
		}
	};

	#endif

	#if JSONIFIER_AVX512

	using simd512 = jsonifier::internal::jsonifier_simd_int_512;

	template<uint64_t limit> struct masked_register;

	template<> struct masked_register<16> {
		JSONIFIER_INLINE static simd128 load(const uint8_t* data, const uint64_t mask) noexcept {
			return _mm_maskz_loadu_epi8(static_cast<__mmask16>(mask), data);
		}

		JSONIFIER_INLINE static uint64_t different(const simd128 lhs, const simd128 rhs) noexcept {
			return _mm_cmpneq_epi8_mask(lhs, rhs);
		}

		JSONIFIER_INLINE static uint64_t matches(const uint64_t mask, const simd128 values, const uint8_t value) noexcept {
			return _mm_mask_cmpeq_epi8_mask(static_cast<__mmask16>(mask), values, _mm_set1_epi8(static_cast<char>(value)));
		}
	};

	template<> struct masked_register<32> {
		JSONIFIER_INLINE static simd256 load(const uint8_t* data, const uint64_t mask) noexcept {
			return _mm256_maskz_loadu_epi8(static_cast<__mmask32>(mask), data);
		}

		JSONIFIER_INLINE static uint64_t different(const simd256 lhs, const simd256 rhs) noexcept {
			return _mm256_cmpneq_epi8_mask(lhs, rhs);
		}

		JSONIFIER_INLINE static uint64_t matches(const uint64_t mask, const simd256 values, const uint8_t value) noexcept {
			return _mm256_mask_cmpeq_epi8_mask(static_cast<__mmask32>(mask), values, _mm256_set1_epi8(static_cast<char>(value)));
		}
	};

	template<uint64_t limit> struct avx512_comparison : public avx2_comparison {
		static constexpr uint64_t shortLimit{ limit };

		JSONIFIER_INLINE static bool equalShort(const uint8_t* lhs, const uint8_t* rhs, const uint64_t length) noexcept {
			using register_type = masked_register<limit>;
			const uint64_t mask{ lowBits(length) };
			return register_type::different(register_type::load(lhs, mask), register_type::load(rhs, mask)) == 0;
		}

		JSONIFIER_INLINE static bool equalBlock(const uint8_t* lhs, const uint8_t* rhs) noexcept {
			return simd::opCmpNeq(simd::gatherValuesU<simd512>(lhs), simd::gatherValuesU<simd512>(rhs)) == 0;
		}
	};

	template<uint8_t value, uint64_t limit> struct avx512_memchar : public avx2_memchar<value> {
		static constexpr uint64_t shortLimit{ limit };

		JSONIFIER_INLINE static const uint8_t* findShort(const uint8_t* data, const uint64_t length) noexcept {
			using register_type = masked_register<limit>;
			const uint64_t keep{ lowBits(length) };
			const uint64_t mask{ register_type::matches(keep, register_type::load(data, keep), value) };
			return mask != 0 ? data + std::countr_zero(mask) : nullptr;
		}

		JSONIFIER_INLINE static const uint8_t* findBlock(const uint8_t* data) noexcept {
			const uint64_t mask{ simd::opCmpEq(simd::gatherValuesU<simd512>(data), simd::setValues<simd512, value>()) };
			return mask != 0 ? data + std::countr_zero(mask) : nullptr;
		}
	};

	using native_comparison						 = avx512_comparison<16>;
	template<uint8_t value> using native_memchar = avx512_memchar<value, 16>;

	#elif JSONIFIER_AVX2

	using native_comparison						 = avx2_comparison;
	template<uint8_t value> using native_memchar = avx2_memchar<value>;

	#else

	using native_comparison						 = avx_comparison;
	template<uint8_t value> using native_memchar = avx_memchar<value>;

	#endif

}

#endif

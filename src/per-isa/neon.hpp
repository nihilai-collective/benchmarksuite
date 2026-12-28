/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * src/per-isa/neon.hpp
 */
#pragma once

#include "literals.hpp"
#include "common.hpp"

#if JSONIFIER_NEON

namespace per_isa {

	struct neon_comparison {
		JSONIFIER_INLINE static uint8x16_t difference(const uint8_t* lhs, const uint8_t* rhs) noexcept {
			return veorq_u8(vld1q_u8(lhs), vld1q_u8(rhs));
		}

		JSONIFIER_INLINE static bool allZero(const uint8x16_t values) noexcept {
			return vgetq_lane_u64(vreinterpretq_u64_u8(vpmaxq_u8(values, values)), 0) == 0;
		}

		static constexpr uint64_t shortLimit{ 15 };

		JSONIFIER_INLINE static uint64_t nibbles(const uint8x16_t values) noexcept {
			return vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(values), 4)), 0);
		}

		JSONIFIER_INLINE static bool equalShort(const uint8_t* lhs, const uint8_t* rhs, const uint64_t length) noexcept {
			if (page_guard::crosses(lhs, rhs)) [[unlikely]] {
				return short_comparison::coldImpl(lhs, rhs, length);
			}
			const uint64_t equal{ nibbles(vceqq_u8(vld1q_u8(lhs), vld1q_u8(rhs))) };
			return (~equal & lowBits(length * 4)) == 0;
		}

		JSONIFIER_INLINE static bool equal32(const uint8_t* lhs, const uint8_t* rhs, const uint64_t highOffset) noexcept {
			return allZero(vorrq_u8(difference(lhs, rhs), difference(lhs + highOffset, rhs + highOffset)));
		}

		JSONIFIER_INLINE static bool equal64(const uint8_t* lhs, const uint8_t* rhs, const uint64_t highOffset) noexcept {
			const uint8x16_t low{ vorrq_u8(difference(lhs, rhs), difference(lhs + 16, rhs + 16)) };
			const uint8x16_t high{ vorrq_u8(difference(lhs + highOffset, rhs + highOffset), difference(lhs + highOffset + 16, rhs + highOffset + 16)) };
			return allZero(vorrq_u8(low, high));
		}

		JSONIFIER_INLINE static bool equalBlock(const uint8_t* lhs, const uint8_t* rhs) noexcept {
			return equal64(lhs, rhs, 32);
		}
	};

	template<uint8_t value> struct neon_memchar {
		JSONIFIER_INLINE static uint8x16_t matches(const uint8_t* data) noexcept {
			return vceqq_u8(vld1q_u8(data), vdupq_n_u8(value));
		}

		static constexpr uint64_t shortLimit{ 15 };

		JSONIFIER_INLINE static const uint8_t* findShort(const uint8_t* data, const uint64_t length) noexcept {
			if (page_guard::crosses(data)) [[unlikely]] {
				return short_memchar<value>::coldImpl(data, length);
			}
			const uint64_t mask{ neon_comparison::nibbles(matches(data)) & lowBits(length * 4) };
			return mask != 0 ? data + (std::countr_zero(mask) >> 2) : nullptr;
		}

		JSONIFIER_INLINE static const uint8_t* find32(const uint8_t* data, const uint64_t highOffset) noexcept {
			const uint64_t low{ neon_comparison::nibbles(matches(data)) };
			if (low != 0) {
				return data + (std::countr_zero(low) >> 2);
			}
			const uint64_t high{ neon_comparison::nibbles(matches(data + highOffset)) };
			return high != 0 ? data + highOffset + (std::countr_zero(high) >> 2) : nullptr;
		}

		JSONIFIER_INLINE static const uint8_t* find64(const uint8_t* data, const uint64_t highOffset) noexcept {
			const uint8x16_t match0{ matches(data) };
			const uint8x16_t match1{ matches(data + 16) };
			const uint8x16_t match2{ matches(data + highOffset) };
			const uint8x16_t match3{ matches(data + highOffset + 16) };
			if (neon_comparison::allZero(vorrq_u8(vorrq_u8(match0, match1), vorrq_u8(match2, match3)))) {
				return nullptr;
			}
			const uint8x16_t laneBits{ vreinterpretq_u8_u64(vdupq_n_u64(0x8040201008040201ull)) };
			const uint8x16_t low{ vpaddq_u8(vandq_u8(match0, laneBits), vandq_u8(match1, laneBits)) };
			const uint8x16_t high{ vpaddq_u8(vandq_u8(match2, laneBits), vandq_u8(match3, laneBits)) };
			const uint8x16_t packed{ vpaddq_u8(low, high) };
			const uint64_t mask{ vgetq_lane_u64(vreinterpretq_u64_u8(vpaddq_u8(packed, packed)), 0) };
			return split_position<32>::impl(data, highOffset, static_cast<uint64_t>(std::countr_zero(mask)));
		}

		JSONIFIER_INLINE static const uint8_t* findBlock(const uint8_t* data) noexcept {
			return find64(data, 32);
		}
	};

	template<uint64_t width> struct neon_literal;

	template<> struct neon_literal<16> {
		JSONIFIER_INLINE static uint8x16_t difference(const uint8_t* data, const uint8_t* literal) noexcept {
			return veorq_u8(vld1q_u8(data), vld1q_u8(literal));
		}

		JSONIFIER_INLINE static uint8x16_t combine(const uint8x16_t lhs, const uint8x16_t rhs) noexcept {
			return vorrq_u8(lhs, rhs);
		}

		JSONIFIER_INLINE static bool allZero(const uint8x16_t value) noexcept {
			return neon_comparison::allZero(value);
		}
	};

	template<auto string> using native_literal	 = overlapped_literal<neon_literal, 16, string>;
	template<auto string> using native_overlap	 = native_literal<string>;
	using native_comparison						 = neon_comparison;
	template<uint8_t value> using native_memchar = neon_memchar<value>;

}

#endif

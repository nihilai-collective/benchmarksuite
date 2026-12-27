/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * src/per-isa/common.hpp
 */
#pragma once

#include <jsonifier>
#include <bit>
#include <cstdint>

namespace per_isa {

	namespace simd = jsonifier::internal::simd;

	template<typename value_type> using loader = jsonifier::internal::val_loader<value_type>;

	template<uint64_t halfBytes> struct split_position {
		JSONIFIER_INLINE static const uint8_t* impl(const uint8_t* data, const uint64_t highOffset, const uint64_t index) noexcept {
			return data + index + (index >= halfBytes ? highOffset - halfBytes : 0);
		}
	};

	struct page_guard {
		static constexpr uint64_t pageSize{ 4096 };
		static constexpr uint64_t loadSize{ 16 };

		template<typename... pointer_types> JSONIFIER_INLINE static bool crosses(const pointer_types*... data) noexcept {
			return ((std::bit_cast<uint64_t>(data) | ...) & (pageSize - 1)) > pageSize - loadSize;
		}
	};

	JSONIFIER_INLINE uint64_t lowBits(const uint64_t count) noexcept {
		return (uint64_t{ 1 } << count) - 1;
	}

	struct short_comparison {
		template<typename word_type> JSONIFIER_INLINE static bool overlapped(const uint8_t* lhs, const uint8_t* rhs, const uint64_t highOffset) noexcept {
			const word_type low{ loader<word_type>::impl(lhs) ^ loader<word_type>::impl(rhs) };
			const word_type high{ loader<word_type>::impl(lhs + highOffset) ^ loader<word_type>::impl(rhs + highOffset) };
			return (low | high) == 0;
		}

		JSONIFIER_INLINE static bool impl(const uint8_t* lhs, const uint8_t* rhs, const uint64_t length) noexcept {
			if (length >= 8) {
				return overlapped<uint64_t>(lhs, rhs, length - 8);
			}
			if (length >= 4) {
				return overlapped<uint32_t>(lhs, rhs, length - 4);
			}
			if (length == 0) {
				return true;
			}
			const uint64_t middle{ length >> 1 };
			const uint64_t last{ length - 1 };
			return ((lhs[0] ^ rhs[0]) | (lhs[middle] ^ rhs[middle]) | (lhs[last] ^ rhs[last])) == 0;
		}

		JSONIFIER_COLD static bool coldImpl(const uint8_t* lhs, const uint8_t* rhs, const uint64_t length) noexcept {
			return impl(lhs, rhs, length);
		}
	};

	template<uint8_t value> struct short_memchar {
		static constexpr uint64_t lows{ 0x0101010101010101ull };
		static constexpr uint64_t highs{ 0x8080808080808080ull };
		static constexpr uint64_t needles{ lows * value };

		JSONIFIER_INLINE static uint64_t matches(const uint64_t word) noexcept {
			const uint64_t difference{ word ^ needles };
			return (difference - lows) & ~difference & highs;
		}

		JSONIFIER_INLINE static uint64_t firstLane(const uint64_t mask) noexcept {
			return static_cast<uint64_t>(std::countr_zero(mask)) >> 3;
		}

		JSONIFIER_INLINE static const uint8_t* impl(const uint8_t* data, const uint64_t length) noexcept {
			if (length >= 8) {
				const uint64_t low{ matches(loader<uint64_t>::impl(data)) };
				if (low != 0) {
					return data + firstLane(low);
				}
				const uint64_t high{ matches(loader<uint64_t>::impl(data + length - 8)) };
				return high != 0 ? data + length - 8 + firstLane(high) : nullptr;
			}
			if (length >= 4) {
				const uint64_t low{ loader<uint32_t>::impl(data) };
				const uint64_t high{ loader<uint32_t>::impl(data + length - 4) };
				const uint64_t mask{ matches(low | (high << 32)) };
				return mask != 0 ? split_position<4>::impl(data, length - 4, firstLane(mask)) : nullptr;
			}
			if (length == 0) {
				return nullptr;
			}
			const uint64_t first{ data[0] };
			const uint64_t middle{ data[length >> 1] };
			const uint64_t last{ data[length - 1] };
			const uint64_t mask{ matches(first | (middle << 8) | (last << 16) | (~needles << 24)) };
			return mask != 0 ? data + firstLane(mask) : nullptr;
		}

		JSONIFIER_COLD static const uint8_t* coldImpl(const uint8_t* data, const uint64_t length) noexcept {
			return impl(data, length);
		}
	};

	template<typename blocks> struct branchy_comparison : public blocks {
		static constexpr uint64_t shortLimit{ 15 };

		JSONIFIER_INLINE static bool equalShort(const uint8_t* lhs, const uint8_t* rhs, const uint64_t length) noexcept {
			return short_comparison::impl(lhs, rhs, length);
		}
	};

	template<typename blocks, uint8_t value> struct branchy_memchar : public blocks {
		static constexpr uint64_t shortLimit{ 15 };

		JSONIFIER_INLINE static const uint8_t* findShort(const uint8_t* data, const uint64_t length) noexcept {
			return short_memchar<value>::impl(data, length);
		}
	};

	template<typename blocks> struct cascading_comparison {
		JSONIFIER_INLINE static bool impl(const uint8_t* lhs, const uint8_t* rhs, const uint64_t length) noexcept {
			if (length <= blocks::shortLimit) {
				return blocks::equalShort(lhs, rhs, length);
			}
			if constexpr (blocks::shortLimit < 32) {
				if (length <= 32) {
					return blocks::equal32(lhs, rhs, length - 16);
				}
			}
			if (length <= 64) {
				return blocks::equal64(lhs, rhs, length - 32);
			}
			const uint8_t* const lhsTail{ lhs + length - 64 };
			const uint8_t* const rhsTail{ rhs + length - 64 };
			do {
				if (!blocks::equalBlock(lhs, rhs)) {
					return false;
				}
				lhs += 64;
				rhs += 64;
			} while (lhs < lhsTail);
			return blocks::equalBlock(lhsTail, rhsTail);
		}
	};

	template<typename blocks> struct cascading_memchar {
		JSONIFIER_INLINE static const uint8_t* impl(const uint8_t* data, const uint64_t length) noexcept {
			if (length <= blocks::shortLimit) {
				return blocks::findShort(data, length);
			}
			if constexpr (blocks::shortLimit < 32) {
				if (length <= 32) {
					return blocks::find32(data, length - 16);
				}
			}
			if (length <= 64) {
				return blocks::find64(data, length - 32);
			}
			const uint8_t* const tail{ data + length - 64 };
			do {
				const uint8_t* const found{ blocks::findBlock(data) };
				if (found != nullptr) {
					return found;
				}
				data += 64;
			} while (data < tail);
			return blocks::findBlock(tail);
		}
	};

}

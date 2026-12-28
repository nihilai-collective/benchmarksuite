/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * src/per-isa/bool_literals.hpp
 */
#pragma once

#include "common.hpp"
#include <bit>

namespace per_isa::bool_literals {

	using namespace jsonifier::internal;

	template<typename sequence, auto stringNew, uint64_t splitMod> struct bool_literal_splitter;

	template<typename sl_type, base_t<sl_type> stringNew, typename = void> struct bool_literal_comparator;

	template<uint64_t... indices, auto stringNew, uint64_t splitMod> struct bool_literal_splitter<integer_sequence<indices...>, stringNew, splitMod> {
		JSONIFIER_INLINE static bool impl(read_buffer_ptr str) noexcept {
			return (match<string_literal_splitter_impl<getSplitStringStatus(indices, stringNew.size()), stringNew, splitMod>::string>(str + splitMod * indices) && ...);
		}

	  protected:
		template<auto string> JSONIFIER_INLINE static bool match(read_buffer_ptr str) noexcept {
			return bool_literal_comparator<decltype(string), string>::impl(str);
		}

		static consteval string_status getSplitStringStatus(uint64_t index, uint64_t totalLength) noexcept {
			uint64_t currentIndex{ splitMod * index };
			string_status status{ totalLength, currentIndex };
			status.remainingLength -= currentIndex;
			return status;
		}
	};

	template<eq_0_types sl_type, base_t<sl_type> stringNew> struct bool_literal_comparator<sl_type, stringNew, void> {
		JSONIFIER_INLINE static bool impl(read_buffer_ptr) noexcept {
			return true;
		}
	};

	template<eq_1_types sl_type, base_t<sl_type> stringNew> struct bool_literal_comparator<sl_type, stringNew, void> {
		JSONIFIER_INLINE static bool impl(read_buffer_ptr str) noexcept {
			static constexpr auto stringLiteral{ stringNew };
			return *str == stringLiteral[0];
		}
	};

	template<eq_2_types sl_type, base_t<sl_type> stringNew> struct bool_literal_comparator<sl_type, stringNew, void> {
		JSONIFIER_INLINE static bool impl(read_buffer_ptr str) noexcept {
			static constexpr auto stringLiteral{ stringNew };
			static constexpr uint16_t valuesNew{ pack_values<stringLiteral>::value };
			uint16_t l{ val_loader<uint16_t>::impl(str) };
			return !(l ^ valuesNew);
		}
	};

	template<eq_3_types sl_type, base_t<sl_type> stringNew> struct bool_literal_comparator<sl_type, stringNew, void> {
		JSONIFIER_INLINE static bool impl(read_buffer_ptr str) noexcept {
			static constexpr auto stringLiteral{ stringNew };
			static constexpr auto loString{ stringLiteral.template substr<0, 2>() };
			static constexpr auto hiString{ stringLiteral.template substr<1, 2>() };
			static constexpr uint16_t loValuesNew{ pack_values<loString>::value };
			static constexpr uint16_t hiValuesNew{ pack_values<hiString>::value };
			const uint16_t lo{ val_loader<uint16_t>::impl(str) };
			const uint16_t hi{ val_loader<uint16_t>::impl(str + 1) };
			return !((lo ^ loValuesNew) | (hi ^ hiValuesNew));
		}
	};

	template<eq_4_types sl_type, base_t<sl_type> stringNew> struct bool_literal_comparator<sl_type, stringNew, void> {
		JSONIFIER_INLINE static bool impl(read_buffer_ptr str) noexcept {
			static constexpr auto stringLiteral{ stringNew };
			static constexpr uint32_t valuesNew{ pack_values<stringLiteral>::value };
			uint32_t l{ val_loader<uint32_t>::impl(str) };
			return !(l ^ valuesNew);
		}
	};

	template<eq_5_types sl_type, base_t<sl_type> stringNew> struct bool_literal_comparator<sl_type, stringNew, void> {
		JSONIFIER_INLINE static bool impl(read_buffer_ptr str) noexcept {
			static constexpr auto stringLiteral{ stringNew };
			static constexpr auto loString{ stringLiteral.template substr<0, 4>() };
			static constexpr auto hiString{ stringLiteral.template substr<1, 4>() };
			static constexpr uint32_t loValuesNew{ pack_values<loString>::value };
			static constexpr uint32_t hiValuesNew{ pack_values<hiString>::value };
			const uint32_t lo{ val_loader<uint32_t>::impl(str) };
			const uint32_t hi{ val_loader<uint32_t>::impl(str + 1) };
			return !((lo ^ loValuesNew) | (hi ^ hiValuesNew));
		}
	};

	template<eq_6_types sl_type, base_t<sl_type> stringNew> struct bool_literal_comparator<sl_type, stringNew, void> {
		JSONIFIER_INLINE static bool impl(read_buffer_ptr str) noexcept {
			static constexpr auto stringLiteral{ stringNew };
			static constexpr auto loString{ stringLiteral.template substr<0, 4>() };
			static constexpr auto hiString{ stringLiteral.template substr<2, 4>() };
			static constexpr uint32_t loValuesNew{ pack_values<loString>::value };
			static constexpr uint32_t hiValuesNew{ pack_values<hiString>::value };
			const uint32_t lo{ val_loader<uint32_t>::impl(str) };
			const uint32_t hi{ val_loader<uint32_t>::impl(str + 2) };
			return !((lo ^ loValuesNew) | (hi ^ hiValuesNew));
		}
	};

	template<eq_7_types sl_type, base_t<sl_type> stringNew> struct bool_literal_comparator<sl_type, stringNew, void> {
		JSONIFIER_INLINE static bool impl(read_buffer_ptr str) noexcept {
			static constexpr auto stringLiteral{ stringNew };
			static constexpr auto loString{ stringLiteral.template substr<0, 4>() };
			static constexpr auto hiString{ stringLiteral.template substr<3, 4>() };
			static constexpr uint32_t loValuesNew{ pack_values<loString>::value };
			static constexpr uint32_t hiValuesNew{ pack_values<hiString>::value };
			const uint32_t lo{ val_loader<uint32_t>::impl(str) };
			const uint32_t hi{ val_loader<uint32_t>::impl(str + 3) };
			return !((lo ^ loValuesNew) | (hi ^ hiValuesNew));
		}
	};

	template<eq_8_types sl_type, base_t<sl_type> stringNew> struct bool_literal_comparator<sl_type, stringNew, void> {
		JSONIFIER_INLINE static bool impl(read_buffer_ptr str) noexcept {
			static constexpr auto stringLiteral{ stringNew };
			static constexpr uint64_t valuesNew{ pack_values<stringLiteral>::value };
			uint64_t l{ val_loader<uint64_t>::impl(str) };
			return !(l ^ valuesNew);
		}
	};

	template<gt_8_lt_16_types sl_type, base_t<sl_type> stringNew> struct bool_literal_comparator<sl_type, stringNew, void> {
		JSONIFIER_INLINE static bool impl(read_buffer_ptr str) noexcept {
			static constexpr auto stringLiteral{ stringNew };
			static constexpr auto newCount{ stringLiteral.size() };
			static constexpr auto loString{ stringLiteral.template substr<0, 8>() };
			static constexpr uint64_t loValuesNew{ pack_values<loString>::value };
#if JSONIFIER_ARCH_X64
			static constexpr uint64_t tailBytes{ std::bit_ceil(newCount - 8) };
			using tail_type = convert_length_to_int_t<tailBytes>;
			static constexpr auto tailString{ stringLiteral.template substr<newCount - tailBytes, tailBytes>() };
			static constexpr tail_type tailValuesNew{ pack_values<tailString>::value };
			const uint64_t lo{ val_loader<uint64_t>::impl(str) };
			const tail_type tail{ val_loader<tail_type>::impl(str + newCount - tailBytes) };
			return !((lo ^ loValuesNew) | static_cast<uint64_t>(static_cast<tail_type>(tail ^ tailValuesNew)));
#else
			static constexpr auto hiString{ stringLiteral.template substr<newCount - 8, 8>() };
			static constexpr uint64_t hiValuesNew{ pack_values<hiString>::value };
			const uint64_t lo{ val_loader<uint64_t>::impl(str) };
			const uint64_t hi{ val_loader<uint64_t>::impl(str + newCount - 8) };
			return !((lo ^ loValuesNew) | (hi ^ hiValuesNew));
#endif
		}
	};

	template<eq_16_types sl_type, base_t<sl_type> stringNew> struct bool_literal_comparator<sl_type, stringNew, void> {
		JSONIFIER_INLINE static bool impl(read_buffer_ptr str) noexcept {
			static constexpr auto newLiteral{ stringNew };
			alignas(simdBytesPerRegister) static constexpr auto valuesNew{ pack_values<newLiteral>::value };
			const jsonifier_simd_int_128 data1{ simd::gatherValuesU<jsonifier_simd_int_128>(str) };
			const jsonifier_simd_int_128 data2{ simd::gatherValues<jsonifier_simd_int_128>(valuesNew.data()) };
			return static_cast<bool>(simd::opTest(simd::opXor(data1, data2)));
		}
	};

	template<gt_16_lt_32_types sl_type, base_t<sl_type> stringNew> struct bool_literal_comparator<sl_type, stringNew, void> {
		JSONIFIER_INLINE static bool impl(read_buffer_ptr str) noexcept {
			static constexpr auto stringLiteral{ stringNew };
			static constexpr auto newCount{ stringLiteral.size() };
			static constexpr auto loString{ stringLiteral.template substr<0, 16>() };
			static constexpr auto hiString{ stringLiteral.template substr<newCount - 16, 16>() };
			alignas(simdBytesPerRegister) static constexpr auto loValuesNew{ pack_values<loString>::value };
			alignas(simdBytesPerRegister) static constexpr auto hiValuesNew{ pack_values<hiString>::value };
			const jsonifier_simd_int_128 lo{ simd::opXor(simd::gatherValuesU<jsonifier_simd_int_128>(str), simd::gatherValues<jsonifier_simd_int_128>(loValuesNew.data())) };
			const jsonifier_simd_int_128 hi{ simd::opXor(simd::gatherValuesU<jsonifier_simd_int_128>(str + newCount - 16),
				simd::gatherValues<jsonifier_simd_int_128>(hiValuesNew.data())) };
			return static_cast<bool>(simd::opTest(simd::opOr(lo, hi)));
		}
	};

#if JSONIFIER_AVX512 || JSONIFIER_AVX2

	template<eq_32_types sl_type, base_t<sl_type> stringNew> struct bool_literal_comparator<sl_type, stringNew, void> {
		JSONIFIER_INLINE static bool impl(read_buffer_ptr str) noexcept {
			static constexpr auto newLiteral{ stringNew };
			alignas(simdBytesPerRegister) static constexpr auto valuesNew{ pack_values<newLiteral>::value };
			const jsonifier_simd_int_256 data1{ simd::gatherValuesU<jsonifier_simd_int_256>(str) };
			const jsonifier_simd_int_256 data2{ simd::gatherValues<jsonifier_simd_int_256>(valuesNew.data()) };
			return static_cast<bool>(simd::opTest(simd::opXor(data1, data2)));
		}
	};

	template<gt_32_lt_64_types sl_type, base_t<sl_type> stringNew> struct bool_literal_comparator<sl_type, stringNew, void> {
		JSONIFIER_INLINE static bool impl(read_buffer_ptr str) noexcept {
			static constexpr auto stringLiteral{ stringNew };
			static constexpr auto newCount{ stringLiteral.size() };
			static constexpr auto loString{ stringLiteral.template substr<0, 32>() };
			static constexpr auto hiString{ stringLiteral.template substr<newCount - 32, 32>() };
			alignas(simdBytesPerRegister) static constexpr auto loValuesNew{ pack_values<loString>::value };
			alignas(simdBytesPerRegister) static constexpr auto hiValuesNew{ pack_values<hiString>::value };
			const jsonifier_simd_int_256 lo{ simd::opXor(simd::gatherValuesU<jsonifier_simd_int_256>(str), simd::gatherValues<jsonifier_simd_int_256>(loValuesNew.data())) };
			const jsonifier_simd_int_256 hi{ simd::opXor(simd::gatherValuesU<jsonifier_simd_int_256>(str + newCount - 32),
				simd::gatherValues<jsonifier_simd_int_256>(hiValuesNew.data())) };
			return static_cast<bool>(simd::opTest(simd::opOr(lo, hi)));
		}
	};

#endif

#if JSONIFIER_AVX512
	template<eq_64_types sl_type, base_t<sl_type> stringNew> struct bool_literal_comparator<sl_type, stringNew, void> {
		JSONIFIER_INLINE static bool impl(read_buffer_ptr str) noexcept {
			static constexpr auto newLiteral{ stringNew };
			alignas(simdBytesPerRegister) static constexpr auto valuesNew{ pack_values<newLiteral>::value };
			const jsonifier_simd_int_512 data1{ simd::gatherValuesU<jsonifier_simd_int_512>(str) };
			const jsonifier_simd_int_512 data2{ simd::gatherValues<jsonifier_simd_int_512>(valuesNew.data()) };
			return simd::opCmpNeq(data1, data2) == 0;
		}
	};
#endif

	template<gt_16_types sl_type, base_t<sl_type> stringNew> struct bool_literal_comparator<sl_type, stringNew, void> {
		static constexpr uint64_t splitMod{ getOffsetIntoLiteralSize(stringNew.size()) };
		static constexpr auto stringCount{ getSplitStringCount<splitMod>(stringNew) };

		JSONIFIER_INLINE static bool impl(read_buffer_ptr str) noexcept {
			return bool_literal_splitter<make_integer_sequence<stringCount>, stringNew, splitMod>::impl(str);
		}
	};

}

namespace per_isa {

	template<auto string> struct bool_literal {
		JSONIFIER_INLINE static bool impl(const uint8_t* data, const uint64_t remaining) noexcept {
			return remaining >= string.size() && bool_literals::bool_literal_comparator<decltype(string), string>::impl(data);
		}
	};

}

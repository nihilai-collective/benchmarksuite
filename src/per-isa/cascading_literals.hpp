/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * src/per-isa/cascading_literals.hpp
 */
#pragma once

#include "literals.hpp"
#include "neon.hpp"
#include "avx.hpp"

namespace per_isa {

	template<auto string> struct cascading_literal {
		JSONIFIER_INLINE static bool impl(const uint8_t* data, const uint64_t remaining) noexcept {
			if constexpr (string.size() < 16) {
				return remaining >= string.size() && word_literal<string>::impl(data);
			} else {
				return remaining >= string.size() && native_literal<string>::impl(data);
			}
		}
	};

}

/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Nihilai Collective Corp
 * https://github.com/nihilai-collective/benchmarksuite
 * src/per-isa/stage_config.hpp
 */
#pragma once

#include <benchmarksuite>

inline constexpr double convergence_threshold{ 2.5 };
inline constexpr double rse_threshold{ 5.0 };

#if defined(NDEBUG)
inline constexpr uint64_t measured_iteration_count{ 100 };
inline constexpr uint64_t max_iteration_count{ 100000 };
#else
inline constexpr uint64_t measured_iteration_count{ 20 };
inline constexpr uint64_t max_iteration_count{ 100 };
#endif

inline constexpr benchmarksuite::stage_config_data config{ .measured_iteration_count = measured_iteration_count,
	.max_iteration_count															 = max_iteration_count,
	.convergence_threshold															 = convergence_threshold,
	.max_time_in_s																	 = 5,
	.rse_threshold																	 = rse_threshold,
	.clear_cpu_caches_before_iterations												 = true,
	.include_non_converged_results													 = true };

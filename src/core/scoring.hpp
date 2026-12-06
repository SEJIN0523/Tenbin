// Scoring v1. Works on the JSON test entries, so any saved result can be
// re-scored and compared without re-running.
// SPDX-License-Identifier: MIT
#pragma once

#include "json.hpp"

namespace tenbin {

constexpr int kScoringVersion = 1;

// 1000 * value/reference (higher is better) or 1000 * reference/value
// (lower is better), clamped to [10, 10000].
double test_score(double value, double reference, bool higher_is_better);

// Builds the "scores" object from the "tests" array of a result:
// one entry per category with the geometric mean of the test scores,
// plus a "peak" variant for performance (best sample instead of median).
json::Value compute_scores(const json::Value& tests);

}  // namespace tenbin

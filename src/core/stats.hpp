// SPDX-License-Identifier: MIT
#pragma once

#include <vector>

#include "json.hpp"

namespace tenbin {

struct Summary {
    std::size_t n = 0;
    double min = 0, max = 0, mean = 0, median = 0, stddev = 0;
    double cv = 0;  // coefficient of variation (stddev / mean), 0 if mean == 0
    double p05 = 0, p95 = 0, p99 = 0;
};

// Linear-interpolated percentile, q in [0, 1]. Input need not be sorted.
double percentile(std::vector<double> v, double q);
Summary summarize(const std::vector<double>& samples);
json::Value to_json(const Summary& s);

// Mean of the slice [from_frac, to_frac) of a series (fractions of its length).
double slice_mean(const std::vector<double>& v, double from_frac, double to_frac);

}  // namespace tenbin

// SPDX-License-Identifier: MIT
#include "stats.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace tenbin {

double percentile(std::vector<double> v, double q) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    q = std::clamp(q, 0.0, 1.0);
    const double pos = q * static_cast<double>(v.size() - 1);
    const auto lo = static_cast<std::size_t>(std::floor(pos));
    const auto hi = static_cast<std::size_t>(std::ceil(pos));
    const double frac = pos - static_cast<double>(lo);
    return v[lo] + (v[hi] - v[lo]) * frac;
}

Summary summarize(const std::vector<double>& samples) {
    Summary s;
    s.n = samples.size();
    if (samples.empty()) return s;
    auto [mn, mx] = std::minmax_element(samples.begin(), samples.end());
    s.min = *mn;
    s.max = *mx;
    s.mean = std::accumulate(samples.begin(), samples.end(), 0.0) / static_cast<double>(s.n);
    double var = 0;
    for (double x : samples) var += (x - s.mean) * (x - s.mean);
    s.stddev = s.n > 1 ? std::sqrt(var / static_cast<double>(s.n - 1)) : 0.0;
    s.cv = s.mean != 0 ? s.stddev / std::fabs(s.mean) : 0.0;
    s.median = percentile(samples, 0.5);
    s.p05 = percentile(samples, 0.05);
    s.p95 = percentile(samples, 0.95);
    s.p99 = percentile(samples, 0.99);
    return s;
}

json::Value to_json(const Summary& s) {
    json::Value o = json::Value::object();
    o["n"] = s.n;
    o["min"] = s.min;
    o["max"] = s.max;
    o["mean"] = s.mean;
    o["median"] = s.median;
    o["stddev"] = s.stddev;
    o["cv"] = s.cv;
    o["p05"] = s.p05;
    o["p95"] = s.p95;
    o["p99"] = s.p99;
    return o;
}

double slice_mean(const std::vector<double>& v, double from_frac, double to_frac) {
    if (v.empty()) return 0.0;
    const auto n = static_cast<double>(v.size());
    auto a = static_cast<std::size_t>(std::floor(from_frac * n));
    auto b = static_cast<std::size_t>(std::ceil(to_frac * n));
    a = std::min(a, v.size() - 1);
    b = std::clamp(b, a + 1, v.size());
    return std::accumulate(v.begin() + static_cast<std::ptrdiff_t>(a),
                           v.begin() + static_cast<std::ptrdiff_t>(b), 0.0) /
           static_cast<double>(b - a);
}

}  // namespace tenbin

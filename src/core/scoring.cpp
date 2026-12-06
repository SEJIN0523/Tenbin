// SPDX-License-Identifier: MIT
#include "scoring.hpp"

#include <algorithm>
#include <cmath>

namespace tenbin {

double test_score(double value, double reference, bool higher_is_better) {
    if (!(reference > 0)) return 10.0;
    if (!(value > 0)) return higher_is_better ? 10.0 : 10000.0;  // e.g. 0 % idle CPU
    double ratio = higher_is_better ? value / reference : reference / value;
    ratio = std::clamp(ratio, 0.01, 10.0);
    return 1000.0 * ratio;
}

namespace {

struct Acc {
    double log_sum = 0;
    int used = 0;
    int total = 0;
    int skipped_power = 0;
};

json::Value finish(const Acc& a) {
    json::Value o = json::Value::object();
    o["value"] = a.used ? json::Value(std::round(std::exp(a.log_sum / a.used))) : json::Value();
    o["tests_used"] = a.used;
    o["tests_total"] = a.total;
    o["complete"] = a.used == a.total && a.total > 0;
    return o;
}

}  // namespace

json::Value compute_scores(const json::Value& tests) {
    Acc perf, perf_peak, eff, resp;
    if (tests.is_array()) {
        for (const auto& t : tests.as_array()) {
            const std::string cat = t.find("category") ? t.find("category")->string_or("") : "";
            Acc* acc = cat == "performance" ? &perf : cat == "efficiency" ? &eff : cat == "responsiveness" ? &resp : nullptr;
            if (!acc) continue;
            acc->total++;
            if (cat == "performance") perf_peak.total++;

            const auto* status = t.find("status");
            if (!status || status->string_or("") != "ok") {
                const auto* reason = t.find("skip_reason");
                if (reason && reason->string_or("") == "no_power_sensor") acc->skipped_power++;
                continue;
            }
            const auto* v = t.find("value");
            const auto* ref = t.find("reference");
            const auto* dir = t.find("direction");
            if (!v || !v->is_number() || !ref || !ref->is_number() || !dir) continue;
            const bool higher = dir->string_or("") == "higher_is_better";
            const double s = test_score(v->as_number(), ref->as_number(), higher);
            acc->log_sum += std::log(s);
            acc->used++;

            if (cat == "performance") {
                // Peak: best single sample instead of the median.
                double best = v->as_number();
                if (const auto* st = t.find("stats")) {
                    const auto* b = st->find(higher ? "max" : "min");
                    if (b && b->is_number()) best = b->as_number();
                }
                perf_peak.log_sum += std::log(test_score(best, ref->as_number(), higher));
                perf_peak.used++;
            }
        }
    }
    json::Value scores = json::Value::object();
    scores["scoring_version"] = kScoringVersion;
    json::Value p = finish(perf);
    p["peak"] = finish(perf_peak)["value"];
    scores["performance"] = p;
    json::Value e = finish(eff);
    e["power_based"] = eff.skipped_power == 0 && eff.used > 0;
    scores["efficiency"] = e;
    scores["responsiveness"] = finish(resp);
    return scores;
}

}  // namespace tenbin

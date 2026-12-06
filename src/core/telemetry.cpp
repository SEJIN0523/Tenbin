// SPDX-License-Identifier: MIT
#include "telemetry.hpp"

#include <algorithm>
#include <numeric>

namespace tenbin {

namespace {
std::optional<double> mean_of(const std::vector<double>& v) {
    if (v.empty()) return std::nullopt;
    return std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(v.size());
}
json::Value arr(const std::vector<double>& v) {
    json::Value a = json::Value::array();
    for (double x : v) a.push_back(x);
    return a;
}
}  // namespace

double TelemetryResult::mean_cpu_busy() const { return mean_of(cpu_busy).value_or(0.0); }
std::optional<double> TelemetryResult::mean_freq() const { return mean_of(freq_mhz); }
std::optional<double> TelemetryResult::mean_temp() const { return mean_of(temp_c); }
std::optional<double> TelemetryResult::max_temp() const {
    if (temp_c.empty()) return std::nullopt;
    return *std::max_element(temp_c.begin(), temp_c.end());
}

json::Value TelemetryResult::traces_json() const {
    json::Value o = json::Value::object();
    o["t_s"] = arr(t_s);
    o["cpu_busy_percent"] = arr(cpu_busy);
    o["freq_mhz"] = freq_mhz.empty() ? json::Value() : arr(freq_mhz);
    o["temp_c"] = temp_c.empty() ? json::Value() : arr(temp_c);
    o["power_w"] = power_w.empty() ? json::Value() : arr(power_w);
    return o;
}

Telemetry::~Telemetry() {
    if (th_.joinable()) stop();
}

void Telemetry::start() {
    r_ = TelemetryResult{};
    stop_ = false;
    last_cpu_ = platform::read_cpu_times();
    e0_.reset();
    last_e_.reset();
    if (sensor_ && sensor_->cumulative()) e0_ = last_e_ = sensor_->read_energy_j();
    t0_ = std::chrono::steady_clock::now();
    last_t_ = 0;
    th_ = std::thread([this] { loop(); });
}

void Telemetry::tick(double t) {
    if (auto c = platform::read_cpu_times()) {
        if (last_cpu_) {
            r_.t_s.push_back(t);
            r_.cpu_busy.push_back(platform::cpu_busy_percent(*last_cpu_, *c));
            if (auto f = platform::cpu_freq_mhz()) r_.freq_mhz.push_back(*f);
            if (auto k = platform::cpu_temp_c()) r_.temp_c.push_back(*k);
        }
        last_cpu_ = c;
    }
    if (!sensor_) return;
    if (sensor_->cumulative()) {
        auto e = sensor_->read_energy_j();
        if (e && last_e_ && t > last_t_) r_.power_w.push_back((*e - *last_e_) / (t - last_t_));
        if (e) last_e_ = e;
    } else if (auto p = sensor_->read_power_w()) {
        r_.power_w.push_back(*p);
    }
    last_t_ = t;
}

void Telemetry::loop() {
    using namespace std::chrono;
    const auto step = duration_cast<steady_clock::duration>(duration<double>(interval_s_));
    auto next = t0_ + step;
    std::unique_lock lk(m_);
    while (!stop_) {
        if (cv_.wait_until(lk, next, [this] { return stop_; })) break;
        const double t = duration<double>(steady_clock::now() - t0_).count();
        tick(t);
        next += step;
    }
}

TelemetryResult Telemetry::stop() {
    {
        std::lock_guard lk(m_);
        stop_ = true;
    }
    cv_.notify_all();
    if (th_.joinable()) th_.join();
    using namespace std::chrono;
    r_.duration_s = duration<double>(steady_clock::now() - t0_).count();

    if (sensor_ && sensor_->cumulative()) {
        auto e1 = sensor_->read_energy_j();
        if (e0_ && e1 && r_.duration_s > 0) {
            r_.energy_j = *e1 - *e0_;
            r_.avg_power_w = *r_.energy_j / r_.duration_s;
        }
    } else if (sensor_ && !r_.power_w.empty()) {
        // Instantaneous readings (battery): average power times duration.
        r_.avg_power_w = std::accumulate(r_.power_w.begin(), r_.power_w.end(), 0.0) /
                         static_cast<double>(r_.power_w.size());
        r_.energy_j = *r_.avg_power_w * r_.duration_s;
    }
    return r_;
}

}  // namespace tenbin

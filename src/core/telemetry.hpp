// Background sampler: CPU load, clock, temperature and (optional) power while a
// test runs. One sample per interval; the sampler itself sleeps between ticks.
// SPDX-License-Identifier: MIT
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "json.hpp"
#include "platform.hpp"

namespace tenbin {

struct TelemetryResult {
    double duration_s = 0;
    std::vector<double> t_s;          // seconds since start, one per tick
    std::vector<double> cpu_busy;     // % system-wide over the tick
    std::vector<double> freq_mhz;     // empty when unavailable
    std::vector<double> temp_c;       // empty when unavailable
    std::vector<double> power_w;      // empty without a power sensor
    std::optional<double> energy_j;   // integrated energy over the whole window
    std::optional<double> avg_power_w;

    double mean_cpu_busy() const;
    std::optional<double> mean_freq() const;
    std::optional<double> mean_temp() const;
    std::optional<double> max_temp() const;
    json::Value traces_json() const;  // arrays for reports / charts
};

class Telemetry {
public:
    Telemetry(platform::PowerSensor* sensor, double interval_s) : sensor_(sensor), interval_s_(interval_s) {}
    ~Telemetry();
    Telemetry(const Telemetry&) = delete;
    Telemetry& operator=(const Telemetry&) = delete;

    void start();
    TelemetryResult stop();

private:
    void loop();
    void tick(double t);

    platform::PowerSensor* sensor_;
    double interval_s_;
    std::thread th_;
    std::mutex m_;
    std::condition_variable cv_;
    bool stop_ = false;
    std::chrono::steady_clock::time_point t0_;
    std::optional<platform::CpuTimes> last_cpu_;
    std::optional<double> e0_, last_e_;
    double last_t_ = 0;
    TelemetryResult r_;
};

}  // namespace tenbin

// Test definitions shared by the engine, the CLI and (later) the Qt GUI.
// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "json.hpp"
#include "platform.hpp"
#include "telemetry.hpp"

namespace tenbin {

// stress: hardware-under-load results; reported but not part of the three scores.
enum class Category { performance, efficiency, responsiveness, stress };
enum class Direction { higher_is_better, lower_is_better };

const char* to_string(Category c);
const char* to_string(Direction d);
std::optional<Category> category_from_string(const std::string& s);

// How long and how often each test runs. Same profile => comparable results.
struct Profile {
    std::string name;
    double sample_ms;         // target length of one throughput sample
    int samples;              // samples per throughput test
    int latency_samples;      // samples for timer / wake tests
    double settle_s;          // quiet time before the run starts
    double idle_s;            // idle measurement window
    double sustained_s;       // sustained all-core load window
    double cooldown_s;        // pause between tests
    std::size_t mem_mb;       // buffer for memory bandwidth / latency
    int small_files;          // files per small-file sample
    std::size_t seq_mb;       // sequential write size
};
const std::vector<Profile>& profiles();
std::optional<Profile> profile_by_name(const std::string& name);

using Logger = std::function<void(const std::string&)>;

struct SharedRuns {   // results some tests share instead of re-measuring
    std::optional<TelemetryResult> idle;
    struct Sustained {
        std::vector<double> throughput;   // Mops/s per interval
        double total_mops = 0;
        TelemetryResult telemetry;
    };
    std::optional<Sustained> sustained;
    struct Stress {
        std::vector<double> throughput;     // work units per second, one per second
        std::vector<double> latency_p99;    // 1 ms sleep p99 per second, us
        std::vector<double> latency_all;    // every sleep latency, us (not saved)
        std::uint64_t checks = 0, errors = 0;
        double total_units = 0;
        TelemetryResult telemetry;
    };
    std::optional<Stress> stress;
};

struct Context {
    Profile profile;
    platform::PowerSensor* sensor = nullptr;
    unsigned threads = 1;
    std::string self_exe;
    std::string work_dir;
    Logger log;
    SharedRuns shared;
};

struct TestResult {
    std::string status = "ok";         // ok | skipped | failed
    std::string message;
    std::vector<double> samples;       // one value per repetition, in `unit`
    std::optional<double> value;       // headline value; default: median(samples)
    std::string value_stat = "median"; // which statistic `value` is
    json::Value extra = json::Value::object();
    std::optional<TelemetryResult> telemetry;
    bool include_traces = false;       // write telemetry time series to JSON
};

struct TestDef {
    std::string id;
    Category category;
    std::string title;
    std::string unit;
    Direction direction;
    double reference;          // score 1000 == reference value (scoring v1)
    bool needs_power = false;  // skipped without a power sensor
    std::string description;
    std::function<TestResult(Context&)> run;
    bool stress = false;       // only in the "stress" profile
};

const std::vector<TestDef>& all_tests();
const TestDef* find_test(const std::string& id);

}  // namespace tenbin

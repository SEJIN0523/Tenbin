// Runs a set of tests and produces a result document (format v1).
// SPDX-License-Identifier: MIT
#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "benchmark.hpp"
#include "json.hpp"

namespace tenbin {

constexpr int kFormatVersion = 1;

struct RunOptions {
    Profile profile;
    std::vector<std::string> only;           // test ids or prefixes ("cpu.", "resp.timer_sleep")
    std::vector<std::string> skip;
    std::vector<Category> categories;        // empty = all
    std::string label;                       // free text, e.g. "Hiyori 0.3 before update"
    std::vector<std::string> tags;
    std::string power_mode_label;            // user override, e.g. "Windows Best performance"
    std::string power_sensor = "auto";       // auto | none | rapl | battery
    std::string work_dir;                    // empty = platform default
    unsigned threads = 0;                    // 0 = all logical CPUs
    bool settle = true;
    double cooldown_s = -1;                  // < 0 = profile default
    double minutes = 0;                      // stress length; 0 = profile default
    std::string command_line;
    std::string frontend = "cli";
    std::string noop_exe;                    // program for resp.process_spawn (GUI: the CLI next to it)            // "cli" or "gui" (the GUI draws while measuring)
    const std::atomic<bool>* cancel = nullptr;   // set to stop after the current test
    std::string stop_file;                   // stop after the current test once this file exists
    std::function<void(int index, int total, const TestDef& test)> on_test_start;
    std::function<void(int index, int total, const json::Value& entry)> on_test_done;
};

// Tests selected by the options, in run order.
std::vector<const TestDef*> select_tests(const RunOptions& opt);

json::Value build_info();       // tool name, version, commit, compiler
json::Value system_snapshot(const std::string& power_sensor_pref);

json::Value run_benchmark(const RunOptions& opt, const Logger& log);

std::string format_value(double v);   // compact human formatting

}  // namespace tenbin

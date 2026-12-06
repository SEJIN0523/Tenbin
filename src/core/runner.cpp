// SPDX-License-Identifier: MIT
#include "runner.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <random>
#include <stdexcept>
#include <thread>

#include "library.hpp"
#include "scoring.hpp"
#include "stats.hpp"
#include "version.hpp"

namespace tenbin {

std::string format_value(double v) {
    char buf[32];
    const double a = std::fabs(v);
    if (v == std::floor(v) && a < 1e15) std::snprintf(buf, sizeof buf, "%.0f", v);
    else if (a >= 1000) std::snprintf(buf, sizeof buf, "%.0f", v);
    else if (a >= 100) std::snprintf(buf, sizeof buf, "%.1f", v);
    else if (a >= 10) std::snprintf(buf, sizeof buf, "%.2f", v);
    else std::snprintf(buf, sizeof buf, "%.3f", v);
    return buf;
}

namespace {

bool matches(const std::string& id, const std::string& pattern) {
    if (pattern.empty()) return false;
    if (id == pattern) return true;
    // "cpu" or "cpu." both select every cpu.* test.
    std::string p = pattern.back() == '.' ? pattern : pattern + ".";
    return id.rfind(p, 0) == 0;
}

std::string compiler_string() {
#if defined(__clang__)
    return std::string("clang ") + __clang_version__;
#elif defined(__GNUC__)
    return std::string("gcc ") + __VERSION__;
#elif defined(_MSC_VER)
    return "msvc " + std::to_string(_MSC_FULL_VER);
#else
    return "unknown";
#endif
}

std::string random_id() {
    std::random_device rd;
    std::mt19937_64 rng((static_cast<std::uint64_t>(rd()) << 32) ^ rd() ^
                        static_cast<std::uint64_t>(std::chrono::system_clock::now().time_since_epoch().count()));
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(rng()));
    return buf;
}

json::Value array_of(const std::vector<double>& v) {
    json::Value a = json::Value::array();
    for (double x : v) a.push_back(x);
    return a;
}

json::Value string_array(const std::vector<std::string>& v) {
    json::Value a = json::Value::array();
    for (const auto& s : v) a.push_back(s);
    return a;
}

}  // namespace

std::vector<const TestDef*> select_tests(const RunOptions& opt) {
    std::vector<const TestDef*> out;
    const bool stress_profile = opt.profile.name == "stress";
    for (const auto& t : all_tests()) {
        if (t.stress != stress_profile) continue;
        if (!opt.categories.empty() &&
            std::find(opt.categories.begin(), opt.categories.end(), t.category) == opt.categories.end())
            continue;
        if (!opt.only.empty() &&
            std::none_of(opt.only.begin(), opt.only.end(), [&](const auto& p) { return matches(t.id, p); }))
            continue;
        if (std::any_of(opt.skip.begin(), opt.skip.end(), [&](const auto& p) { return matches(t.id, p); }))
            continue;
        out.push_back(&t);
    }
    return out;
}

json::Value build_info() {
    json::Value o = json::Value::object();
    o["name"] = "tenbin";
    o["version"] = TENBIN_VERSION;
    o["git_commit"] = TENBIN_GIT_COMMIT;
    o["compiler"] = compiler_string();
    o["build_type"] = TENBIN_BUILD_TYPE;
#if defined(_M_ARM64) || defined(__aarch64__)
    o["arch"] = "arm64";
#else
    o["arch"] = "x86_64";
#endif
    return o;
}

json::Value system_snapshot(const std::string& power_sensor_pref) {
    json::Value s = json::Value::object();
    s["os"] = platform::os_info();
    s["hardware"] = platform::hardware_info();
    s["hardware"]["details"] = platform::hardware_details();
    json::Value power = platform::power_state();
    power["mode"] = platform::power_mode();
    s["power"] = power;

    json::Value sensors = json::Value::object();
    auto probe = platform::open_power_sensor(power_sensor_pref);
    json::Value ps = json::Value::object();
    ps["available"] = probe.sensor != nullptr;
    ps["method"] = probe.sensor ? json::Value(probe.sensor->method()) : json::Value();
    ps["scope"] = probe.sensor ? json::Value(probe.sensor->scope()) : json::Value();
    ps["notes"] = string_array(probe.notes);
    sensors["power"] = ps;
    json::Value temp = json::Value::object();
    const auto tsrc = platform::cpu_temp_source();
    temp["available"] = !tsrc.empty() && platform::cpu_temp_c().has_value();
    temp["source"] = tsrc.empty() ? json::Value() : json::Value(tsrc);
    sensors["temperature"] = temp;
    json::Value freq = json::Value::object();
    freq["available"] = platform::cpu_freq_mhz().has_value();
    freq["source"] = platform::cpu_freq_source();
    sensors["frequency"] = freq;
    s["sensors"] = sensors;
    return s;
}

json::Value run_benchmark(const RunOptions& opt, const Logger& log) {
    using Clock = std::chrono::steady_clock;
    const auto t_start = Clock::now();
    const auto wall_start = std::chrono::system_clock::now();
    platform::KeepAwake awake;
    if (awake.active()) log("keeping the computer awake and the screen on until the run ends");

    json::Value doc = json::Value::object();
    doc["$schema"] = "https://raw.githubusercontent.com/SEJIN0523/Tenbin/main/schema/tenbin-result-v1.schema.json";
    doc["format"] = "tenbin-result";
    doc["format_version"] = kFormatVersion;
    doc["tool"] = build_info();

    Context ctx;
    ctx.profile = opt.profile;
    if (opt.cooldown_s >= 0) ctx.profile.cooldown_s = opt.cooldown_s;
    if (opt.minutes > 0 && ctx.profile.name == "stress") ctx.profile.sustained_s = opt.minutes * 60.0;
    const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
    ctx.threads = opt.threads ? opt.threads : hw;
    ctx.self_exe = opt.noop_exe.empty() ? platform::self_exe_path() : opt.noop_exe;
    ctx.work_dir = opt.work_dir.empty() ? platform::default_work_dir() : opt.work_dir;
    ctx.log = log;
    std::error_code ec;
    std::filesystem::create_directories(ctx.work_dir, ec);

    auto probe = platform::open_power_sensor(opt.power_sensor);
    ctx.sensor = probe.sensor.get();

    json::Value run = json::Value::object();
    run["id"] = random_id();
    run["started_at"] = platform::now_iso_utc();
    run["finished_at"] = json::Value();
    run["duration_s"] = json::Value();
    run["profile"] = ctx.profile.name;
    run["label"] = opt.label.empty() ? json::Value() : json::Value(opt.label);
    run["tags"] = string_array(opt.tags);
    run["power_mode_label"] = opt.power_mode_label.empty() ? json::Value() : json::Value(opt.power_mode_label);
    run["threads"] = ctx.threads;
    run["stress_s"] = ctx.profile.name == "stress" ? json::Value(ctx.profile.sustained_s) : json::Value();
    run["work_dir"] = ctx.work_dir;
    run["command_line"] = opt.command_line;
    run["frontend"] = opt.frontend;
    run["cancelled"] = false;
    doc["run"] = run;
    doc["system"] = system_snapshot(opt.power_sensor);

    // ------------------------------------------------ pre-run conditions
    json::Value cond = json::Value::object();
    json::Value warnings = json::Value::array();
    if (opt.settle && ctx.profile.settle_s > 0) {
        log("settling for " + std::to_string(static_cast<int>(ctx.profile.settle_s)) +
            " s (measuring background activity)...");
        Telemetry tel(nullptr, 1.0);
        tel.start();
        std::this_thread::sleep_for(std::chrono::duration<double>(ctx.profile.settle_s));
        auto t = tel.stop();
        cond["background_cpu_percent"] = t.mean_cpu_busy();
        cond["start_temp_c"] = t.mean_temp();
        if (t.mean_cpu_busy() > 5.0)
            warnings.push_back("background CPU use was " + format_value(t.mean_cpu_busy()) +
                               " % before the run; close other programs and wait for updates/indexing to finish");
    } else {
        cond["background_cpu_percent"] = json::Value();
        cond["start_temp_c"] = platform::cpu_temp_c();
    }
    const auto* src = doc["system"]["power"].find("source");
    if (src && src->string_or("") == "battery")
        warnings.push_back("running on battery: performance may be limited by the OS battery policy");
    if (ctx.threads != hw)
        warnings.push_back("--threads " + std::to_string(ctx.threads) + " differs from " + std::to_string(hw) +
                           " logical CPUs");

    // ------------------------------------------------ tests
    const auto selected = select_tests(opt);
    json::Value tests = json::Value::array();
    int idx = 0;
    const int total = static_cast<int>(selected.size());
    for (const TestDef* def : selected) {
        std::error_code stop_ec;
        const bool stop_requested = !opt.stop_file.empty() && std::filesystem::exists(opt.stop_file, stop_ec);
        if ((opt.cancel && opt.cancel->load()) || stop_requested) {
            doc["run"]["cancelled"] = true;
            warnings.push_back("run was stopped after " + std::to_string(idx) + " of " + std::to_string(total) +
                               " tests");
            break;
        }
        ++idx;
        if (opt.on_test_start) opt.on_test_start(idx, total, *def);
        log("[" + std::to_string(idx) + "/" + std::to_string(selected.size()) + "] " + def->id + " - " +
            def->title);
        json::Value e = json::Value::object();
        e["id"] = def->id;
        e["category"] = to_string(def->category);
        e["title"] = def->title;
        e["unit"] = def->unit;
        e["direction"] = to_string(def->direction);
        e["reference"] = def->reference;

        TestResult r;
        const auto t0 = Clock::now();
        if (def->needs_power && !ctx.sensor) {
            r.status = "skipped";
            r.message = "no power sensor available";
            e["skip_reason"] = "no_power_sensor";
        } else {
            try {
                r = def->run(ctx);
            } catch (const std::exception& ex) {
                r = TestResult{};
                r.status = "failed";
                r.message = ex.what();
            }
        }
        const double dur = std::chrono::duration<double>(Clock::now() - t0).count();

        e["status"] = r.status;
        e["message"] = r.message.empty() ? json::Value() : json::Value(r.message);
        if (r.status == "ok" && !r.samples.empty()) {
            const Summary s = summarize(r.samples);
            const double value = r.value.value_or(s.median);
            e["value"] = value;
            e["value_stat"] = r.value_stat;
            e["score"] = std::round(test_score(value, def->reference,
                                               def->direction == Direction::higher_is_better));
            e["stats"] = to_json(s);
            e["samples"] = array_of(r.samples);
            log("    " + format_value(value) + " " + def->unit + " (" + r.value_stat + ", cv " +
                format_value(s.cv * 100) + " %)");
        } else {
            if (r.status == "ok") {  // ok but no samples: treat as failed
                e["status"] = "failed";
                e["message"] = "no samples";
            }
            e["value"] = json::Value();
            e["value_stat"] = json::Value();
            e["score"] = json::Value();
            e["stats"] = json::Value();
            e["samples"] = json::Value::array();
            log("    " + e["status"].as_string() + (r.message.empty() ? "" : ": " + r.message));
        }
        e["duration_s"] = dur;
        e["energy_j"] = r.telemetry ? r.telemetry->energy_j : std::optional<double>();
        e["avg_power_w"] = r.telemetry ? r.telemetry->avg_power_w : std::optional<double>();
        e["extra"] = r.extra;
        if (r.include_traces && r.telemetry) {
            json::Value tr = r.telemetry->traces_json();
            if (def->id == "eff.sustained_retention") tr["throughput_mops"] = array_of(r.samples);
            e["traces"] = tr;
        }
        if (opt.on_test_done) opt.on_test_done(idx, total, e);
        tests.push_back(e);

        if (ctx.profile.cooldown_s > 0 && idx < static_cast<int>(selected.size()))
            std::this_thread::sleep_for(std::chrono::duration<double>(ctx.profile.cooldown_s));
    }

    // The monotonic clock stops while the computer sleeps; the wall clock does not.
    const double wall_s = std::chrono::duration<double>(std::chrono::system_clock::now() - wall_start).count();
    const double mono_s = std::chrono::duration<double>(Clock::now() - t_start).count();
    cond["keep_awake"] = awake.active();
    cond["slept_s"] = wall_s - mono_s > 30 ? json::Value(std::round(wall_s - mono_s)) : json::Value(0);
    if (wall_s - mono_s > 30)
        warnings.push_back("the computer slept for about " + format_value(std::round(wall_s - mono_s)) +
                           " s during the run: results are not valid, run again");

    // Noisy throughput tests make OS comparisons unreliable: say which ones.
    std::string noisy;
    for (const auto& t : tests.as_array()) {
        const auto* cat = t.find("category");
        const auto* cv = t.at_path("stats.cv");
        if (cat && cat->string_or("") == "performance" && cv && cv->is_number() && cv->as_number() > 0.10)
            noisy += (noisy.empty() ? "" : ", ") + t.find("id")->as_string() + " (cv " +
                     format_value(cv->as_number() * 100) + " %)";
    }
    if (!noisy.empty())
        warnings.push_back("unsteady results: " + noisy +
                           ". Plug in AC, close other programs and run again; compare medians of 3 runs");
    cond["end_temp_c"] = platform::cpu_temp_c();
    cond["warnings"] = warnings;
    doc["conditions"] = cond;
    doc["tests"] = tests;
    doc["scores"] = compute_scores(doc["tests"]);

    doc["run"]["finished_at"] = platform::now_iso_utc();
    doc["run"]["duration_s"] = std::chrono::duration<double>(Clock::now() - t_start).count();
    // Privacy: no account names in saved paths.
    mask_home(doc, platform::home_dir());
    return doc;
}

}  // namespace tenbin

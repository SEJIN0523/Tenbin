// tenbin - command-line front end of the Tenbin engine.
// SPDX-License-Identifier: MIT
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <functional>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "benchmark.hpp"
#include "library.hpp"
#include "platform.hpp"
#include "result_tools.hpp"
#include "runner.hpp"
#include "version.hpp"

namespace fs = std::filesystem;
using namespace tenbin;

namespace {

void print_usage() {
    std::cout <<
        R"(Tenbin )" TENBIN_VERSION R"( - fair OS benchmark (responsiveness, efficiency, performance)

usage: tenbin <command> [options]

commands:
  run        run the benchmark and write a JSON result
  list       list tests and profiles
  info       show the system snapshot (OS, hardware, power mode, sensors)
  hwinfo     CPU-Z style hardware report (CPU, cache, memory modules, board, GPU, drives) [--json]
  sensors    check power / temperature / clock sensors with a live reading
  compare    compare two results:  tenbin compare BASE.json OTHER.json [--json]
             or saved runs:         tenbin compare --latest windows hiyori [--runs 3] [--power ac|battery]
  history    list saved results [--os TEXT] [--profile NAME] [--limit N]
  recommend  rank the OSes measured on this machine for each use case [--preset ID] [--runs 3] [--power ac|battery]
  sync       share results through a private git repository (see docs/sync.md)
               tenbin sync --setup https://github.com/USER/tenbin-results.git
               tenbin sync [--import FILE...] [--no-push]
  config     show settings [--results-dir DIR]
  validate   check result files:   tenbin validate FILE...
  version    print version

run options:
  --profile NAME         smoke | quick | standard (default) | full | stress
  --minutes N            stress length in minutes (stress profile, default 10)
  --only IDS             comma list of test ids or prefixes (e.g. cpu,resp.timer_sleep)
  --skip IDS             comma list of test ids or prefixes to leave out
  --category NAMES       performance,efficiency,responsiveness,stress (or perf,eff,resp)
  --label TEXT           free text stored with the result ("Hiyori 0.3 before update")
  --tag TAG              add a tag, repeatable ("before-update", "battery")
  --power-mode-label T   name the power mode yourself ("Windows Best performance")
  --power-sensor S       auto (default) | none | rapl | battery
  --threads N            threads for multi-thread tests (default: all logical CPUs)
  --work-dir DIR         directory for file-system tests (default: user cache dir)
  --out FILE             output file (default: <results dir>/runs/<machine>/<os>-<time>-<profile>.json)
  --no-settle            skip the quiet period before the run
  --cooldown SECONDS     pause between tests (default from profile)
  --quiet                only print the output path
)";
}

std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == ',') {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else if (c != ' ') {
            cur += c;
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

struct Args {
    std::vector<std::string> v;
    std::size_t i = 0;
    bool more() const { return i < v.size(); }
    const std::string& next() { return v[i++]; }
    std::string value(const std::string& flag) {
        if (i >= v.size()) throw std::runtime_error(flag + " needs a value");
        return v[i++];
    }
};

std::string stamp_local() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y%m%d-%H%M%S", &tm);
    return buf;
}

int cmd_run(Args& a) {
    RunOptions opt;
    opt.profile = *profile_by_name("standard");
    std::string out;
    bool quiet = false;
    std::string cmdline = "tenbin run";
    for (std::size_t k = a.i; k < a.v.size(); ++k) cmdline += " " + a.v[k];
    opt.command_line = cmdline;

    while (a.more()) {
        const std::string f = a.next();
        if (f == "--profile") {
            auto p = profile_by_name(a.value(f));
            if (!p) throw std::runtime_error("unknown profile (use smoke, quick, standard, full or stress)");
            opt.profile = *p;
        } else if (f == "--only") {
            opt.only = split(a.value(f));
        } else if (f == "--skip") {
            opt.skip = split(a.value(f));
        } else if (f == "--category") {
            for (const auto& c : split(a.value(f))) {
                auto cat = category_from_string(c);
                if (!cat) throw std::runtime_error("unknown category " + c);
                opt.categories.push_back(*cat);
            }
        } else if (f == "--label") {
            opt.label = a.value(f);
        } else if (f == "--tag") {
            opt.tags.push_back(a.value(f));
        } else if (f == "--power-mode-label") {
            opt.power_mode_label = a.value(f);
        } else if (f == "--power-sensor") {
            opt.power_sensor = a.value(f);
            if (opt.power_sensor != "auto" && opt.power_sensor != "none" && opt.power_sensor != "rapl" &&
                opt.power_sensor != "battery")
                throw std::runtime_error("--power-sensor must be auto, none, rapl or battery");
        } else if (f == "--threads") {
            opt.threads = static_cast<unsigned>(std::stoul(a.value(f)));
        } else if (f == "--work-dir") {
            opt.work_dir = a.value(f);
        } else if (f == "--out") {
            out = a.value(f);
        } else if (f == "--no-settle") {
            opt.settle = false;
        } else if (f == "--minutes") {
            opt.minutes = std::stod(a.value(f));
            if (opt.minutes <= 0) throw std::runtime_error("--minutes must be positive");
        } else if (f == "--cooldown") {
            opt.cooldown_s = std::stod(a.value(f));
        } else if (f == "--quiet") {
            quiet = true;
        } else {
            throw std::runtime_error("unknown option " + f);
        }
    }
    if (select_tests(opt).empty()) throw std::runtime_error("no tests match the selection (see tenbin list)");

    Logger log = [quiet](const std::string& s) {
        if (!quiet) std::cerr << s << std::endl;
    };
    log("Tenbin " TENBIN_VERSION " - profile " + opt.profile.name);
    json::Value doc = run_benchmark(opt, log);

    if (out.empty()) out = result_path(results_dir(load_config()), doc, stamp_local());
    if (auto parent = fs::path(out).parent_path(); !parent.empty()) fs::create_directories(parent);
    std::string err;
    if (!save_text(out, doc.dump(), &err)) throw std::runtime_error(err);

    if (!quiet && opt.profile.name == "stress") {
        auto test_val = [&](const char* id, const char* key) -> std::string {
            for (const auto& t : doc["tests"].as_array()) {
                if (t.find("id")->as_string() != id) continue;
                const json::Value* v = key ? t.find("extra")->find(key) : t.find("value");
                if (v && v->is_number()) return format_value(v->as_number());
                return t.find("status")->as_string() == "ok" ? "-" : t.find("status")->as_string();
            }
            return "-";
        };
        std::cerr << "\nstress summary:\n"
                  << "  wrong results:        " << test_val("stress.errors", nullptr) << " (0 = stable)\n"
                  << "  throughput retention: " << test_val("stress.retention", nullptr) << " %\n"
                  << "  throttling after:     " << test_val("stress.retention", "throttle_after_s") << " s\n"
                  << "  steady clock:         " << test_val("stress.retention", "steady_freq_mhz") << " MHz\n"
                  << "  steady / max temp:    " << test_val("stress.retention", "steady_temp_c") << " / "
                  << test_val("stress.retention", "max_temp_c") << " C\n"
                  << "  steady power:         " << test_val("stress.retention", "steady_power_w") << " W\n"
                  << "  wake-up p99 in load:  " << test_val("stress.latency_p99", nullptr) << " us\n\n";
    } else if (!quiet) {
        std::cerr << "\nscores (1000 = reference machine, scoring v1):\n";
        for (const char* c : {"performance", "efficiency", "responsiveness"}) {
            const auto* s = doc.at_path(std::string("scores.") + c);
            const auto* v = s ? s->find("value") : nullptr;
            std::string line = std::string("  ") + c + ": " +
                               (v && v->is_number() ? format_value(v->as_number()) : std::string("-"));
            if (s) {
                line += "  (" + format_value(s->find("tests_used")->as_number()) + "/" +
                        format_value(s->find("tests_total")->as_number()) + " tests)";
                if (const auto* pk = s->find("peak"); pk && pk->is_number())
                    line += "  peak " + format_value(pk->as_number());
                if (const auto* pb = s->find("power_based"); pb && pb->is_bool() && !pb->as_bool())
                    line += "  [no power sensor: partial]";
            }
            std::cerr << line << "\n";
        }
        if (const auto* w = doc.at_path("conditions.warnings"))
            for (const auto& x : w->as_array()) std::cerr << "warning: " << x.as_string() << "\n";
        std::cerr << "\n";
    }
    std::cout << out << std::endl;
    return 0;
}

int cmd_list() {
    std::cout << "profiles:\n";
    for (const auto& p : profiles())
        std::cout << "  " << p.name << "  (settle " << p.settle_s << " s, idle " << p.idle_s << " s, sustained "
                  << p.sustained_s << " s, " << p.samples << " samples)\n";
    std::cout << "\ntests:\n";
    for (const auto& t : all_tests()) {
        std::string id = t.id;
        id.resize(std::max<std::size_t>(id.size(), 26), ' ');
        std::string cat = to_string(t.category);
        cat.resize(16, ' ');
        std::cout << "  " << id << cat << t.title << " [" << t.unit << ", "
                  << (t.direction == Direction::higher_is_better ? "higher" : "lower") << " is better"
                  << (t.needs_power ? ", needs power sensor" : "") << "]\n";
    }
    return 0;
}

int cmd_info(Args& a) {
    bool as_json = false;
    while (a.more()) {
        const auto f = a.next();
        if (f == "--json") as_json = true;
        else throw std::runtime_error("unknown option " + f);
    }
    json::Value s = system_snapshot("auto");
    if (as_json) {
        json::Value o = json::Value::object();
        o["tool"] = build_info();
        o["system"] = s;
        std::cout << o.dump();
        return 0;
    }
    auto get = [&](const char* p) {
        const auto* v = s.at_path(p);
        if (!v || v->is_null()) return std::string("-");
        if (v->is_string()) return v->as_string();
        if (v->is_number()) return format_value(v->as_number());
        if (v->is_bool()) return std::string(v->as_bool() ? "yes" : "no");
        return std::string("-");
    };
    std::cout << "OS:           " << get("os.pretty_name") << "\n"
              << "build:        " << get("os.build") << "\n"
              << "kernel:       " << get("os.kernel") << "\n"
              << "desktop:      " << get("os.desktop") << " (" << get("os.session_type") << ")\n"
              << "update mark:  " << get("os.update_marker") << "\n"
              << "CPU:          " << get("hardware.cpu.model") << " (" << get("hardware.cpu.physical_cores")
              << " cores / " << get("hardware.cpu.logical_cores") << " threads)\n"
              << "memory:       " << format_value(s.at_path("hardware.memory_bytes")
                                                      ? s.at_path("hardware.memory_bytes")->as_number() / 1073741824.0
                                                      : 0)
              << " GiB\n"
              << "board:        " << get("hardware.board_vendor") << " " << get("hardware.board_name") << "\n"
              << "fingerprint:  " << get("hardware.fingerprint") << "\n"
              << "power:        " << get("power.source") << ", mode " << get("power.mode.name") << "\n"
              << "power sensor: " << get("sensors.power.method") << " (" << get("sensors.power.available") << ")\n"
              << "temperature:  " << get("sensors.temperature.source") << "\n"
              << "clock:        " << get("sensors.frequency.source") << "\n";
    return 0;
}

std::string mb_or_gb(double kb) {
    char buf[32];
    if (kb >= 1024) std::snprintf(buf, sizeof buf, "%g MB", kb / 1024.0);
    else std::snprintf(buf, sizeof buf, "%g KB", kb);
    return buf;
}

int cmd_hwinfo(Args& a) {
    bool as_json = false;
    while (a.more()) {
        const auto f = a.next();
        if (f == "--json") as_json = true;
        else throw std::runtime_error("unknown option " + f);
    }
    const json::Value d = platform::hardware_details();
    if (as_json) {
        std::cout << d.dump();
        return 0;
    }
    auto s = [&](const char* path) -> std::string {
        const auto* v = d.at_path(path);
        if (!v || v->is_null()) return "-";
        if (v->is_string()) return v->as_string();
        if (v->is_number()) return format_value(v->as_number());
        return "-";
    };
    auto line = [](const char* k, const std::string& v) {
        std::string key = k;
        key.resize(13, ' ');
        std::cout << "  " << key << v << "\n";
    };

    std::cout << "CPU\n";
    line("Name", s("cpu.name"));
    line("Vendor", s("cpu.vendor") + "   family " + s("cpu.family") + "  model " + s("cpu.model_id") +
                       "  stepping " + s("cpu.stepping") + "  (" + s("cpu.signature") + ")");
    line("Cores", s("cpu.cores") + " cores / " + s("cpu.threads") + " threads" +
                      (s("cpu.socket") != "-" ? "   socket " + s("cpu.socket") : ""));
    line("Clock", "max " + s("cpu.max_mhz") + " MHz   now " + s("cpu.current_mhz") + " MHz");
    std::string caches;
    if (const auto* c = d.at_path("cpu.caches"); c && c->is_array())
        for (const auto& x : c->as_array()) {
            const std::string t = x.find("type")->as_string();
            std::string label = "L" + format_value(x.find("level")->as_number()) +
                                (t == "data" ? "d" : t == "instruction" ? "i" : "");
            const double n = x.find("count")->as_number();
            if (!caches.empty()) caches += ", ";
            caches += label + " " + (n > 1 ? format_value(n) + " x " : "") + mb_or_gb(x.find("size_kb")->as_number());
        }
    line("Cache", caches.empty() ? "-" : caches);
    std::string feats;
    if (const auto* f = d.at_path("cpu.features"); f && f->is_array())
        for (const auto& x : f->as_array()) feats += (feats.empty() ? "" : " ") + x.as_string();
    line("Instructions", feats.empty() ? "-" : feats + "  [" + s("cpu.isa_level") + "]");
    line("Microcode", s("cpu.microcode"));

    std::cout << "\nBoard / BIOS\n";
    line("System", s("system.vendor") + " " + s("system.product"));
    line("Board", s("board.vendor") + " " + s("board.name") + (s("board.version") != "-" ? " (" + s("board.version") + ")" : ""));
    line("BIOS", s("bios.vendor") + " " + s("bios.version") + "  " + s("bios.date"));

    std::cout << "\nMemory\n";
    const auto* tb = d.at_path("memory.total_bytes");
    line("Total", tb && tb->is_number() ? format_value(tb->as_number() / 1073741824.0) + " GiB usable" : "-");
    line("Slots", s("memory.slots_used") + " used / " + s("memory.slots_total"));
    if (const auto* m = d.at_path("memory.modules"); m && m->is_array() && !m->as_array().empty()) {
        for (const auto& x : m->as_array()) {
            auto g = [&](const char* k) {
                const auto* v = x.find(k);
                if (!v || v->is_null()) return std::string("-");
                return v->is_number() ? format_value(v->as_number()) : v->as_string();
            };
            const double mb = x.find("size_mb")->number_or_none().value_or(0);
            // Some firmware names every slot "DIMM 0"; the bank tells them apart.
            std::string where = g("locator");
            if (g("bank") != "-") where += " (" + g("bank") + ")";
            std::cout << "  " << where << "\n";
            line("", format_value(mb / 1024.0) + " GiB " + g("type") + "  " + g("speed_mts") +
                                           " MT/s (running " + g("configured_mts") + ")  " + g("manufacturer") + " " +
                                           g("part_number"));
        }
    } else {
        line("Modules", s("smbios.note"));
    }

    std::cout << "\nGPU\n";
    if (const auto* g = d.at_path("gpus"); g && g->is_array() && !g->as_array().empty())
        for (const auto& x : g->as_array())
            line("", x.find("name")->string_or("-") +
                         (x.find("driver") && x.find("driver")->is_string() ? "  [" + x.find("driver")->as_string() + "]" : ""));
    else
        line("", "-");

    std::cout << "\nStorage\n";
    if (const auto* st = d.at_path("storage"); st && st->is_array() && !st->as_array().empty())
        for (const auto& x : st->as_array()) {
            const auto* sz = x.find("size_bytes");
            line("", x.find("model")->string_or("-") + "  " +
                         (sz && sz->is_number() ? format_value(sz->as_number() / 1e9) + " GB" : "?") + "  " +
                         x.find("kind")->string_or("") + " / " + x.find("bus")->string_or(""));
        }
    else
        line("", "-");
    std::cout << "\nnot read: voltages, memory timings (SPD), CPU codename - these need a kernel driver\n";
    return 0;
}

// ================================================================ library commands
std::string col(std::string s, std::size_t w) {
    std::size_t cps = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80) ++cps;
    if (cps > w) {
        // cut on a code point boundary
        std::size_t keep = 0, seen = 0;
        while (keep < s.size() && seen < w - 1) {
            ++keep;
            while (keep < s.size() && (static_cast<unsigned char>(s[keep]) & 0xC0) == 0x80) ++keep;
            ++seen;
        }
        return s.substr(0, keep) + "~ ";
    }
    return s + std::string(w - cps + 1, ' ');
}

std::string score_of(const json::Value& d, const char* cat) {
    const auto* v = d.at_path(std::string("scores.") + cat + ".value");
    return v && v->is_number() ? format_value(v->as_number()) : "-";
}

int cmd_history(Args& a) {
    std::string os, profile;
    std::size_t limit = 30;
    while (a.more()) {
        const auto f = a.next();
        if (f == "--os") os = a.value(f);
        else if (f == "--profile") profile = a.value(f);
        else if (f == "--limit") limit = std::stoul(a.value(f));
        else throw std::runtime_error("unknown option " + f);
    }
    const std::string dir = results_dir(load_config());
    auto all = scan_results(dir);
    std::vector<const Saved*> rows;
    for (auto it = all.rbegin(); it != all.rend() && rows.size() < limit; ++it) {
        if (!os.empty() && !matches_query(it->doc, os)) continue;
        if (!profile.empty() && (!it->doc.at_path("run.profile") || it->doc.at_path("run.profile")->string_or("") != profile))
            continue;
        rows.push_back(&*it);
    }
    std::cout << "results in " << dir << " (" << all.size() << " total, newest first, * = this machine)\n\n";
    if (rows.empty()) {
        std::cout << "no results yet - run 'tenbin run' first\n";
        return 0;
    }
    const std::string here = platform::hardware_info().find("fingerprint")->as_string();
    std::cout << "  " << col("date (UTC)", 17) << col("profile", 9) << col("power", 8) << col("OS", 30) << col("label", 22)
              << col("perf", 6) << col("eff", 6) << col("resp", 6) << "machine\n";
    for (const auto* r : rows) {
        auto s = [&](const char* p) {
            const auto* v = r->doc.at_path(p);
            return v && v->is_string() ? v->as_string() : std::string("-");
        };
        std::string date = s("run.started_at");
        if (date.size() >= 16) date = date.substr(0, 10) + " " + date.substr(11, 5);
        const std::string fp = s("system.hardware.fingerprint");
        std::cout << (fp == here ? "* " : "  ") << col(date, 17) << col(s("run.profile"), 9) << col(s("system.power.source"), 8)
                  << col(os_display(r->doc), 30) << col(s("run.label"), 22) << col(score_of(r->doc, "performance"), 6)
                  << col(score_of(r->doc, "efficiency"), 6) << col(score_of(r->doc, "responsiveness"), 6)
                  << machine_display(r->doc) << "\n";
    }
    return 0;
}

Selection parse_selection(Args& a, std::vector<std::string>& rest, std::string* preset = nullptr) {
    Selection sel;
    while (a.more()) {
        const auto f = a.next();
        if (f == "--runs") sel.runs = std::max(1, std::stoi(a.value(f)));
        else if (f == "--profile") sel.profile = a.value(f);
        else if (f == "--machine") sel.fingerprint = a.value(f);
        else if (f == "--power") {
            sel.power = a.value(f);
            if (sel.power != "ac" && sel.power != "battery") throw std::runtime_error("--power must be ac or battery");
        }
        else if (preset && f == "--preset") *preset = a.value(f);
        else if (!f.empty() && f[0] == '-') throw std::runtime_error("unknown option " + f);
        else rest.push_back(f);
    }
    return sel;
}

int cmd_compare_latest(Args& a, bool as_json) {
    std::vector<std::string> q;
    Selection sel = parse_selection(a, q);
    if (q.size() != 2) throw std::runtime_error("usage: tenbin compare --latest OS_A OS_B [--runs N]");
    auto all = scan_results(results_dir(load_config()));
    resolve_selection(all, platform::hardware_info().find("fingerprint")->as_string(), sel);
    auto ra = pick_runs(all, sel, q[0]);
    auto rb = pick_runs(all, sel, q[1]);
    for (std::size_t i = 0; i < 2; ++i)
        if ((i == 0 ? ra : rb).empty())
            throw std::runtime_error("no '" + sel.profile + "' results on " + sel.power + " power matching '" + q[i] +
                                     "' on this machine (see tenbin history; --power battery for battery runs)");
    if (!as_json)
        std::cout << "A = median of " << ra.size() << " run(s), B = median of " << rb.size() << " run(s), profile "
                  << sel.profile << ", power " << sel.power << "\n";
    CompareOptions opt;
    opt.as_json = as_json;
    std::cout << compare_results(merge_runs(ra), merge_runs(rb), opt);
    return 0;
}

int cmd_recommend(Args& a) {
    std::vector<std::string> rest;
    std::string only;
    Selection sel = parse_selection(a, rest, &only);
    if (!rest.empty()) throw std::runtime_error("unexpected argument " + rest[0]);
    auto all = scan_results(results_dir(load_config()));
    resolve_selection(all, platform::hardware_info().find("fingerprint")->as_string(), sel);
    auto groups = group_by_os(all, sel);
    if (groups.size() < 2) {
        std::cout << "need results from at least two OSes on the same machine, profile and power source ("
                  << sel.power << ")";
        if (!sel.profile.empty()) std::cout << " ('" << sel.profile << "')";
        std::cout << "; found " << groups.size() << ". See tenbin history.\n";
        return 0;
    }
    std::vector<std::pair<std::string, json::Value>> merged;
    std::string machine;
    std::vector<std::string> methods;
    for (const auto& [key, runs] : groups) {
        merged.push_back({os_display(*runs.front()), merge_runs(runs)});
        machine = machine_display(*runs.front());
        const auto* m = runs.front()->at_path("system.sensors.power.method");
        methods.push_back(m && m->is_string() ? m->as_string() : "none");
    }
    std::cout << "machine: " << machine << "   profile: " << sel.profile << "   power: " << sel.power << "   newest "
              << sel.runs << " run(s) per OS\n";
    bool partial = false;
    for (const auto& p : presets()) {
        if (!only.empty() && only != p.id) continue;
        auto ranked = rank_systems(merged, p);
        char w[64];
        std::snprintf(w, sizeof w, "perf %.0f / eff %.0f / resp %.0f", p.w_perf * 100, p.w_eff * 100, p.w_resp * 100);
        std::cout << "\n" << p.name << " [" << p.id << "]  (" << w << ")\n";
        for (const auto& r : ranked) {
            std::string rank = (r.tied ? "=" : " ") + std::to_string(r.rank) + ".";
            std::cout << "  " << col(rank, 4) << col(r.os, 34) << col(format_value(std::round(r.total)), 7)
                      << "perf " << col(format_value(r.perf), 6) << "eff " << col(format_value(r.eff), 6) << "resp "
                      << format_value(r.resp) << "  (" << r.runs << " run" << (r.runs > 1 ? "s" : "") << ")\n";
            partial = partial || r.eff_partial;
        }
    }
    std::cout << "\n'=' means within 3 % of the next: treat as a tie.\n";
    if (partial) std::cout << "efficiency is partial for some OSes (no power sensor): battery ranking is less certain.\n";
    if (std::adjacent_find(methods.begin(), methods.end(), std::not_equal_to<>()) != methods.end())
        std::cout << "power was measured with different methods on different OSes: compare efficiency with care.\n";
    for (const auto& [key, runs] : groups)
        if (runs.size() < 3) {
            std::cout << "fewer than 3 runs for some OSes: run each OS 3 times for a firmer ranking.\n";
            break;
        }
    std::cout << "not measured: app compatibility (Windows-only programs, anti-cheat games, HWP) - weigh it yourself.\n";
    return 0;
}

int git(const std::string& dir, std::vector<std::string> args) {
    args.insert(args.begin(), {"-C", dir});
    return platform::run_command("git", args);
}

int cmd_config(Args& a) {
    Config c = load_config();
    bool changed = false;
    while (a.more()) {
        const auto f = a.next();
        if (f == "--results-dir") {
            c.results_dir = fs::absolute(a.value(f)).string();
            changed = true;
        } else {
            throw std::runtime_error("unknown option " + f);
        }
    }
    if (changed) {
        std::string err;
        if (!save_config(c, &err)) throw std::runtime_error(err);
    }
    std::cout << "settings file: " << config_path() << "\n"
              << "results dir:   " << fs::absolute(results_dir(c)).string() << "\n"
              << "sync remote:   " << (c.remote.empty() ? "(not set up)" : c.remote) << "\n";
    return 0;
}

int cmd_sync(Args& a) {
    std::string setup_url, dir;
    std::vector<std::string> imports;
    bool push = true;
    while (a.more()) {
        const auto f = a.next();
        if (f == "--setup") setup_url = a.value(f);
        else if (f == "--dir") dir = a.value(f);
        else if (f == "--no-push") push = false;
        else if (f == "--import") {
            while (a.more() && a.v[a.i].rfind("--", 0) != 0) imports.push_back(a.next());
        } else throw std::runtime_error("unknown option " + f);
    }
    std::string ver;
    if (platform::run_capture("git", {"--version"}, ver) != 0)
        throw std::runtime_error("git was not found. Install Git (Windows: https://git-scm.com/download/win) "
                                 "and try again - see docs/sync.md");
    Config c = load_config();

    if (!setup_url.empty()) {
        if (dir.empty()) dir = (fs::path(platform::data_dir()) / "results").string();
        dir = fs::absolute(dir).string();
        if (fs::exists(fs::path(dir) / ".git")) {
            std::cout << "using existing clone in " << dir << "\n";
        } else {
            fs::create_directories(fs::path(dir).parent_path());
            std::cout << "cloning " << setup_url << " into " << dir << "\n";
            if (platform::run_command("git", {"clone", setup_url, dir}) != 0)
                throw std::runtime_error("git clone failed: check the URL and your GitHub login (docs/sync.md)");
        }
        c.results_dir = dir;
        c.remote = setup_url;
        std::string err;
        if (!save_config(c, &err)) throw std::runtime_error(err);
        std::cout << "sync is set up. New results will be saved in " << dir << "\n"
                  << "run 'tenbin sync' after measuring to upload them.\n";
        if (fs::exists("tenbin-results") && fs::absolute("tenbin-results") != fs::path(dir))
            std::cout << "tip: older results in ./tenbin-results can be added with "
                         "'tenbin sync --import tenbin-results/*.json'\n";
        return 0;
    }
    if (c.remote.empty() || !fs::exists(fs::path(results_dir(c)) / ".git"))
        throw std::runtime_error("sync is not set up yet: tenbin sync --setup https://github.com/USER/tenbin-results.git");
    const std::string d = results_dir(c);

    int imported = 0;
    for (const auto& f : imports) {
        std::string err;
        auto doc = load_result(f, &err);
        if (!doc || !validate_result(*doc).empty()) {
            std::cerr << "skipped " << f << ": not a valid Tenbin result\n";
            continue;
        }
        mask_home(*doc, platform::home_dir());
        std::string stamp = doc->at_path("run.started_at")->string_or("unknown");
        stamp.erase(std::remove_if(stamp.begin(), stamp.end(), [](char ch) { return ch == '-' || ch == ':'; }),
                    stamp.end());
        std::replace(stamp.begin(), stamp.end(), 'T', '-');
        const std::string to = result_path(d, *doc, stamp);
        fs::create_directories(fs::path(to).parent_path());
        if (fs::exists(to)) continue;
        if (!save_text(to, doc->dump(), &err)) throw std::runtime_error(err);
        ++imported;
    }
    if (!imports.empty()) std::cout << "imported " << imported << " result(s)\n";

    std::cout << "downloading results from other computers...\n";
    if (git(d, {"pull", "--rebase", "--autostash"}) != 0)
        std::cerr << "warning: could not download (offline or not logged in?). Continuing with local results.\n";

    if (!fs::exists(fs::path(d) / "runs")) {
        std::cout << "no results to upload yet\n";
        return 0;
    }
    git(d, {"add", "runs"});
    std::string status;
    platform::run_capture("git", {"-C", d, "status", "--porcelain", "--", "runs"}, status);
    int added = 0;
    for (std::size_t p = 0; p < status.size(); p = status.find('\n', p) + 1) {
        if (status.compare(p, 2, "A ") == 0) ++added;
        if (status.find('\n', p) == std::string::npos) break;
    }
    if (status.empty()) {
        std::cout << "nothing new to upload\n";
    } else {
        std::string who;
        platform::run_capture("git", {"-C", d, "config", "user.email"}, who);
        std::vector<std::string> args = {"-C", d};
        if (who.find('@') == std::string::npos)
            args.insert(args.end(), {"-c", "user.name=Tenbin", "-c", "user.email=tenbin@localhost"});
        const auto info = platform::os_info();
        const std::string from = info.find("pretty_name") && info.find("pretty_name")->is_string()
                                     ? info.find("pretty_name")->as_string()
                                     : std::string("unknown OS");
        args.insert(args.end(), {"commit", "-m", "results: " + std::to_string(std::max(added, 1)) + " run(s) from " + from});
        if (platform::run_command("git", args) != 0) throw std::runtime_error("git commit failed");
    }
    if (!push) {
        std::cout << "--no-push: changes stay local\n";
    } else if (git(d, {"push"}) != 0) {
        throw std::runtime_error("upload failed: check your login / token (docs/sync.md). "
                                 "Results are safe locally; run 'tenbin sync' again later.");
    } else {
        std::cout << "done. The report on GitHub updates in about a minute.\n";
    }
    std::string newest;
    if (platform::run_capture("git", {"-C", d, "log", "-1", "--format=%cr"}, newest) == 0 && !newest.empty())
        std::cout << "last change: " << newest;
    return 0;
}

int cmd_sensors() {
    auto probe = platform::open_power_sensor("auto");
    for (const auto& n : probe.notes) std::cout << "power: " << n << "\n";
    std::cout << "sampling for 3 seconds...\n";
    Telemetry tel(probe.sensor.get(), 0.5);
    tel.start();
    std::this_thread::sleep_for(std::chrono::seconds(3));
    auto r = tel.stop();
    std::cout << "cpu busy:    " << format_value(r.mean_cpu_busy()) << " %\n";
    std::cout << "clock:       " << (r.mean_freq() ? format_value(*r.mean_freq()) + " MHz" : "n/a") << "\n";
    std::cout << "temperature: "
              << (r.mean_temp() ? format_value(*r.mean_temp()) + " C (" + platform::cpu_temp_source() + ")" : "n/a")
              << "\n";
    std::cout << "power:       " << (r.avg_power_w ? format_value(*r.avg_power_w) + " W" : "n/a") << "\n";
    return 0;
}

int cmd_compare(Args& a) {
    std::vector<std::string> files;
    CompareOptions opt;
    for (const auto& x : a.v)
        if (x == "--json") opt.as_json = true;
    if (std::find(a.v.begin() + static_cast<std::ptrdiff_t>(a.i), a.v.end(), "--latest") != a.v.end()) {
        a.v.erase(std::remove_if(a.v.begin() + static_cast<std::ptrdiff_t>(a.i), a.v.end(),
                                 [](const std::string& x) { return x == "--latest" || x == "--json"; }),
                  a.v.end());
        return cmd_compare_latest(a, opt.as_json);
    }
    while (a.more()) {
        const auto f = a.next();
        if (f == "--json") opt.as_json = true;
        else files.push_back(f);
    }
    if (files.size() != 2) throw std::runtime_error("compare needs exactly two result files");
    std::string err;
    auto x = load_result(files[0], &err);
    if (!x) throw std::runtime_error(err);
    auto y = load_result(files[1], &err);
    if (!y) throw std::runtime_error(err);
    std::cout << compare_results(*x, *y, opt);
    return 0;
}

int cmd_validate(Args& a) {
    int bad = 0, n = 0;
    while (a.more()) {
        const auto f = a.next();
        ++n;
        std::string err;
        auto doc = load_result(f, &err);
        if (!doc) {
            std::cout << f << ": INVALID\n  " << err << "\n";
            ++bad;
            continue;
        }
        auto problems = validate_result(*doc);
        if (problems.empty()) {
            std::cout << f << ": ok\n";
        } else {
            ++bad;
            std::cout << f << ": INVALID\n";
            for (const auto& p : problems) std::cout << "  " << p << "\n";
        }
    }
    if (n == 0) throw std::runtime_error("validate needs at least one file");
    return bad ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
    platform::prepare_console();
    Args a;
    for (int i = 1; i < argc; ++i) a.v.emplace_back(argv[i]);
    if (!a.more()) {
        print_usage();
        return 2;
    }
    const std::string cmd = a.next();
    try {
        if (cmd == "__noop") return 0;  // used by resp.process_spawn
        if (cmd == "run") return cmd_run(a);
        if (cmd == "list") return cmd_list();
        if (cmd == "info") return cmd_info(a);
        if (cmd == "sensors") return cmd_sensors();
        if (cmd == "hwinfo") return cmd_hwinfo(a);
        if (cmd == "history") return cmd_history(a);
        if (cmd == "recommend") return cmd_recommend(a);
        if (cmd == "sync") return cmd_sync(a);
        if (cmd == "config") return cmd_config(a);
        if (cmd == "compare") return cmd_compare(a);
        if (cmd == "validate") return cmd_validate(a);
        if (cmd == "version" || cmd == "--version" || cmd == "-V") {
            std::cout << "tenbin " TENBIN_VERSION " (" TENBIN_GIT_COMMIT ")\n";
            return 0;
        }
        if (cmd == "help" || cmd == "--help" || cmd == "-h") {
            print_usage();
            return 0;
        }
        std::cerr << "unknown command: " << cmd << "\n\n";
        print_usage();
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
}

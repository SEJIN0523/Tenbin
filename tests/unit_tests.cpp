// Small self-contained unit tests (no test framework needed).
// SPDX-License-Identifier: MIT
#include <cmath>
#include <cstdio>
#include <string>

#include "json.hpp"
#include "library.hpp"
#include "platform.hpp"
#include "result_tools.hpp"
#include "runner.hpp"
#include "scoring.hpp"
#include "stats.hpp"

using namespace tenbin;

static int g_failures = 0;
#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                                    \
        }                                                                    \
    } while (0)

static bool near(double a, double b, double eps = 1e-9) { return std::fabs(a - b) <= eps; }

static void test_json_roundtrip() {
    json::Value v = json::Value::object();
    v["name"] = "Tenbin 天秤 \"quoted\"\n";
    v["n"] = 42;
    v["pi"] = 3.25;
    v["none"] = nullptr;
    v["flag"] = true;
    v["list"].push_back(1);
    v["list"].push_back(2.5);
    v["nested"]["deep"]["x"] = -1e-3;
    const std::string text = v.dump();
    json::ParseError err;
    json::Value back = json::parse(text, &err);
    CHECK(err.message.empty());
    CHECK(back.find("name")->as_string() == "Tenbin 天秤 \"quoted\"\n");
    CHECK(back.find("n")->as_number() == 42);
    CHECK(back.find("none")->is_null());
    CHECK(back.find("flag")->as_bool());
    CHECK(back.find("list")->as_array().size() == 2);
    CHECK(near(back.at_path("nested.deep.x")->as_number(), -1e-3));
    CHECK(back.dump() == text);

    // Key order is preserved.
    auto it = back.as_object().begin();
    CHECK(it->first == "name");

    // Copies are deep.
    json::Value a = json::Value::object();
    a["k"] = 1;
    json::Value b = a;
    b["k"] = 2;
    CHECK(a.find("k")->as_number() == 1);
}

static void test_json_errors() {
    json::ParseError err;
    json::parse("{\"a\": }", &err);
    CHECK(!err.message.empty());
    err = {};
    json::parse("[1, 2", &err);
    CHECK(!err.message.empty());
    err = {};
    json::Value u = json::parse("\"\\u00e9\\ud83d\\ude00\"", &err);
    CHECK(err.message.empty());
    CHECK(u.as_string() == "\xC3\xA9\xF0\x9F\x98\x80");
    json::Value nan = json::Value(std::nan(""));
    CHECK(nan.dump(0) == "null");
}

static void test_stats() {
    Summary s = summarize({1, 2, 3, 4, 5});
    CHECK(s.n == 5);
    CHECK(near(s.median, 3));
    CHECK(near(s.mean, 3));
    CHECK(near(s.min, 1) && near(s.max, 5));
    CHECK(near(s.stddev, std::sqrt(2.5)));
    CHECK(near(percentile({10, 20}, 0.5), 15));
    CHECK(near(percentile({7}, 0.99), 7));
    CHECK(near(slice_mean({1, 1, 1, 1, 1, 1, 1, 1, 9, 9}, 0.75, 1.0), (1 + 9 + 9) / 3.0));
    CHECK(summarize({}).n == 0);
}

static void test_scoring() {
    CHECK(near(test_score(200, 100, true), 2000));
    CHECK(near(test_score(200, 100, false), 500));
    CHECK(near(test_score(1e9, 1, true), 10000));   // clamped
    CHECK(near(test_score(0, 1, true), 10));

    json::Value tests = json::Value::array();
    auto add = [&](const char* id, const char* cat, double value, double ref, const char* dir, const char* status) {
        json::Value t = json::Value::object();
        t["id"] = id;
        t["category"] = cat;
        t["value"] = value;
        t["reference"] = ref;
        t["direction"] = dir;
        t["status"] = status;
        t["stats"]["max"] = value * 2;
        t["stats"]["min"] = value / 2;
        tests.push_back(t);
    };
    add("a", "performance", 200, 100, "higher_is_better", "ok");   // 2000
    add("b", "performance", 50, 100, "higher_is_better", "ok");    // 500
    add("c", "responsiveness", 50, 100, "lower_is_better", "ok");  // 2000
    add("d", "efficiency", 1, 1, "higher_is_better", "skipped");
    json::Value s = compute_scores(tests);
    CHECK(near(s.at_path("performance.value")->as_number(), 1000));  // geomean(2000, 500)
    CHECK(near(s.at_path("performance.peak")->as_number(), 2000));   // geomean(4000, 1000)
    CHECK(near(s.at_path("responsiveness.value")->as_number(), 2000));
    CHECK(s.at_path("efficiency.value")->is_null());
    CHECK(!s.at_path("efficiency.complete")->as_bool());
    CHECK(s.at_path("performance.complete")->as_bool());
}

static void test_selection() {
    RunOptions o;
    o.profile = *profile_by_name("smoke");
    o.only = {"cpu"};
    auto sel = select_tests(o);
    CHECK(sel.size() == 4);
    o.only = {"cpu.int"};
    CHECK(select_tests(o).size() == 2);
    o.only = {"resp.timer_sleep"};
    CHECK(select_tests(o).size() == 1);
    o.only.clear();
    o.categories = {Category::efficiency};
    for (auto* t : select_tests(o)) CHECK(t->category == Category::efficiency);
    o.categories.clear();
    o.skip = {"eff", "fs"};
    for (auto* t : select_tests(o)) CHECK(t->id.rfind("eff.", 0) != 0 && t->id.rfind("fs.", 0) != 0);
}

static void test_validate() {
    CHECK(!validate_result(json::Value::object()).empty());
    json::Value bad = json::parse("{\"format\":\"tenbin-result\",\"format_version\":99}");
    bool found = false;
    for (const auto& p : validate_result(bad))
        if (p.find("format_version") != std::string::npos) found = true;
    CHECK(found);
}

static void test_platform() {
    CHECK(platform::trim("  a   b \n") == "a b");
    CHECK(platform::fnv1a_hex("") == "cbf29ce484222325");
    auto os = platform::os_info();
    CHECK(os.find("family") && os.find("family")->is_string());
    auto hw = platform::hardware_info();
    CHECK(hw.find("fingerprint")->as_string().size() == 16);
    CHECK(platform::read_cpu_times().has_value());
    CHECK(platform::now_iso_utc().size() == 20);
}

static void push_struct(std::vector<std::uint8_t>& t, std::vector<std::uint8_t> formatted,
                        const std::vector<std::string>& strings) {
    t.insert(t.end(), formatted.begin(), formatted.end());
    for (const auto& s : strings) {
        t.insert(t.end(), s.begin(), s.end());
        t.push_back(0);
    }
    if (strings.empty()) t.push_back(0);
    t.push_back(0);
}

static void test_smbios() {
    std::vector<std::uint8_t> t;
    // Type 0 BIOS: vendor=1 version=2 date=3
    push_struct(t, {0, 0x12, 0, 0, 1, 2, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0}, {"AMI", "3.10", "11/05/2026"});
    // Type 2 board: vendor=1 product=2 version=3
    push_struct(t, {2, 0x08, 1, 0, 1, 2, 3, 0}, {"ASRock", "B650M PG Lightning", "To Be Filled By O.E.M."});
    // Type 17: 16 GiB DDR5, 6000 MT/s rated, 6000 configured, locator=1 bank=2 maker=3 part=4
    std::vector<std::uint8_t> m(0x28, 0);
    m[0] = 17; m[1] = 0x28;
    m[0x0C] = 0x00; m[0x0D] = 0x40;          // 16384 MB
    m[0x10] = 1; m[0x11] = 2; m[0x12] = 0x22; // DDR5
    m[0x15] = 0x70; m[0x16] = 0x17;           // 6000
    m[0x17] = 3; m[0x1A] = 4;
    m[0x20] = 0x70; m[0x21] = 0x17;           // 6000
    push_struct(t, m, {"DIMM A2", "P0 CHANNEL A", "G.Skill", "F5-6000J3038F16G"});
    // Empty slot
    std::vector<std::uint8_t> e(0x22, 0);
    e[0] = 17; e[1] = 0x22;
    push_struct(t, e, {});
    push_struct(t, {127, 4, 0xFF, 0xFF}, {});

    json::Value j = platform::smbios_to_json(t);
    CHECK(j.at_path("bios.vendor")->as_string() == "AMI");
    CHECK(j.at_path("bios.version")->as_string() == "3.10");
    CHECK(j.at_path("board.name")->as_string() == "B650M PG Lightning");
    CHECK(j.at_path("board.version")->is_null());  // placeholder text dropped
    CHECK(j.find("slots")->as_number() == 2);
    const auto& mods = j.find("modules")->as_array();
    CHECK(mods.size() == 1);
    if (!mods.empty()) {
        CHECK(mods[0].find("size_mb")->as_number() == 16384);
        CHECK(mods[0].find("type")->as_string() == "DDR5");
        CHECK(mods[0].find("speed_mts")->as_number() == 6000);
        CHECK(mods[0].find("configured_mts")->as_number() == 6000);
        CHECK(mods[0].find("part_number")->as_string() == "F5-6000J3038F16G");
        CHECK(mods[0].find("locator")->as_string() == "DIMM A2");
    }
    // Truncated input must not crash.
    std::vector<std::uint8_t> cut(t.begin(), t.begin() + 30);
    platform::smbios_to_json(cut);
}

static json::Value fake_run(const std::string& os, double perf_value, const std::string& when) {
    json::Value d = json::Value::object();
    d["format"] = "tenbin-result";
    d["run"]["id"] = when;
    d["run"]["started_at"] = when;
    d["run"]["profile"] = "standard";
    d["run"]["work_dir"] = "/home/sejin/.cache/tenbin";
    d["system"]["os"]["id"] = os;
    d["system"]["os"]["pretty_name"] = os;
    d["system"]["hardware"]["fingerprint"] = "fp";
    auto add = [&](const char* id, const char* cat, double v, double ref) {
        json::Value t = json::Value::object();
        t["id"] = id;
        t["category"] = cat;
        t["direction"] = "higher_is_better";
        t["reference"] = ref;
        t["status"] = "ok";
        t["value"] = v;
        d["tests"].push_back(t);
    };
    add("p", "performance", perf_value, 100);
    add("e", "efficiency", 100, 100);
    add("r", "responsiveness", 100, 100);
    return d;
}

static void test_library() {
    json::Value d = fake_run("x", 1, "t");
    d["run"]["command_line"] = "tenbin run --out /home/sejin/r.json";
    CHECK(mask_home(d, "/home/sejin") == 2);
    CHECK(d.at_path("run.work_dir")->as_string() == "~/.cache/tenbin");
    CHECK(d.at_path("run.command_line")->as_string() == "tenbin run --out ~/r.json");
    json::Value w = json::Value::object();
    w["p"] = "C:\\Users\\Sejin\\AppData\\Local";
    w["q"] = "C:/Users/Sejin/AppData";   // forward slashes are masked too
    CHECK(mask_home(w, "C:\\Users\\Sejin") == 2);
    CHECK(w.find("p")->as_string() == "~\\AppData\\Local");
    CHECK(w.find("q")->as_string() == "~/AppData");

    // Median of three runs, scores recomputed.
    json::Value a = fake_run("win", 100, "1"), b = fake_run("win", 300, "2"), c = fake_run("win", 200, "3");
    json::Value m = merge_runs({&c, &b, &a});
    CHECK(near(m.at_path("scores.performance.value")->as_number(), 2000));   // median 200 vs ref 100
    CHECK(m.find("merged_from")->as_array().size() == 3);

    // Ranking with a tie (within 3 %).
    json::Value x = fake_run("A", 100, "1"), y = fake_run("B", 102, "1"), z = fake_run("C", 150, "1");
    std::vector<std::pair<std::string, json::Value>> merged = {
        {"A", merge_runs({&x})}, {"B", merge_runs({&y})}, {"C", merge_runs({&z})}};
    auto r = rank_systems(merged, presets()[1]);   // performance-heavy
    CHECK(r.size() == 3);
    if (r.size() == 3) {
        CHECK(r[0].os == "C" && r[0].rank == 1 && !r[0].tied);
        CHECK(r[1].rank == 2 && r[2].rank == 2 && r[1].tied && r[2].tied);
    }
}

int main() {
    test_library();
    test_smbios();
    test_json_roundtrip();
    test_json_errors();
    test_stats();
    test_scoring();
    test_selection();
    test_validate();
    test_platform();
    if (g_failures) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::puts("all unit tests passed");
    return 0;
}

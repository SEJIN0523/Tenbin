// SPDX-License-Identifier: MIT
#include "library.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <map>

#include "platform.hpp"
#include "result_tools.hpp"
#include "scoring.hpp"
#include "stats.hpp"

namespace fs = std::filesystem;

namespace tenbin {

// ================================================================ settings
std::string config_path() { return (fs::path(platform::config_dir()) / "config.json").string(); }

Config load_config() {
    Config c;
    std::string err;
    auto doc = load_result(config_path(), &err);   // plain JSON reader
    if (!doc || !doc->is_object()) return c;
    if (const auto* v = doc->find("results_dir"); v && v->is_string()) c.results_dir = v->as_string();
    if (const auto* v = doc->find("remote"); v && v->is_string()) c.remote = v->as_string();
    return c;
}

bool save_config(const Config& c, std::string* error) {
    std::error_code ec;
    fs::create_directories(platform::config_dir(), ec);
    json::Value o = json::Value::object();
    o["results_dir"] = c.results_dir.empty() ? json::Value() : json::Value(c.results_dir);
    o["remote"] = c.remote.empty() ? json::Value() : json::Value(c.remote);
    return save_text(config_path(), o.dump(), error);
}

std::string results_dir(const Config& c) {
    if (const char* env = std::getenv("TENBIN_RESULTS_DIR"); env && *env) return env;   // tests / CI
    return c.results_dir.empty() ? std::string("tenbin-results") : c.results_dir;
}

// ================================================================ privacy
namespace {
int mask_value(json::Value& v, const std::string& home, const std::string& home_alt) {
    int n = 0;
    if (v.is_string()) {
        std::string s = v.as_string();
        bool changed = false;
        for (const auto* h : {&home, &home_alt}) {
            if (h->size() < 2) continue;
            for (std::size_t pos; (pos = s.find(*h)) != std::string::npos;) {
                s.replace(pos, h->size(), "~");
                changed = true;
            }
        }
        if (changed) {
            v = json::Value(s);
            ++n;
        }
    } else if (v.is_array()) {
        for (auto& x : v.as_array()) n += mask_value(x, home, home_alt);
    } else if (v.is_object()) {
        for (auto& [k, x] : v.as_object()) n += mask_value(x, home, home_alt);
    }
    return n;
}
}  // namespace

int mask_home(json::Value& doc, const std::string& home) {
    // Both slash styles, so Windows paths written either way are caught.
    std::string alt = home;
    for (char& ch : alt) ch = ch == '\\' ? '/' : ch == '/' ? '\\' : ch;
    return mask_value(doc, home, alt);
}

// ================================================================ files
namespace {
std::string safe(std::string s) {
    for (char& c : s)
        if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_' && c != '.') c = '-';
    return s.empty() ? "unknown" : s;
}
std::string str_at(const json::Value& d, const char* path) {
    const auto* v = d.at_path(path);
    return v && v->is_string() ? v->as_string() : std::string();
}
}  // namespace

std::string result_path(const std::string& dir, const json::Value& doc, const std::string& stamp) {
    std::string os = str_at(doc, "system.os.id");
    if (!str_at(doc, "system.os.variant").empty()) os += "-" + str_at(doc, "system.os.variant");
    const std::string fp = str_at(doc, "system.hardware.fingerprint");
    const std::string profile = str_at(doc, "run.profile");
    return (fs::path(dir) / "runs" / safe(fp) / (safe(os) + "-" + stamp + "-" + safe(profile) + ".json")).string();
}

std::vector<Saved> scan_results(const std::string& dir) {
    std::vector<Saved> out;
    std::error_code ec;
    if (!fs::exists(dir, ec)) return out;
    for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        const auto& p = it->path();
        if (it->is_directory() && p.filename() == ".git") {
            it.disable_recursion_pending();
            continue;
        }
        if (p.extension() != ".json") continue;
        std::string err;
        auto doc = load_result(p.string(), &err);
        if (!doc || !doc->is_object()) continue;
        const auto* f = doc->find("format");
        if (!f || f->string_or("") != "tenbin-result") continue;
        out.push_back({p.string(), std::move(*doc)});
    }
    std::sort(out.begin(), out.end(), [](const Saved& a, const Saved& b) {
        return str_at(a.doc, "run.started_at") < str_at(b.doc, "run.started_at");
    });
    return out;
}

// ================================================================ grouping
std::string os_key(const json::Value& d) {
    std::string k = str_at(d, "system.os.id");
    if (k.empty()) k = str_at(d, "system.os.family");
    const std::string v = str_at(d, "system.os.variant");
    return v.empty() ? k : k + "/" + v;
}

std::string os_display(const json::Value& d) {
    std::string n = str_at(d, "system.os.pretty_name");
    if (n.empty()) n = str_at(d, "system.os.name");
    if (n.empty()) n = os_key(d);
    return n;
}

std::string machine_display(const json::Value& d) {
    std::string cpu = str_at(d, "system.hardware.cpu.model");
    std::string board = str_at(d, "system.hardware.product_name");
    if (board.empty()) board = str_at(d, "system.hardware.board_name");
    return board.empty() ? cpu : cpu + " / " + board;
}

namespace {
std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
}  // namespace

bool matches_query(const json::Value& d, const std::string& q) {
    const std::string hay = lower(os_key(d) + " " + os_display(d) + " " + str_at(d, "system.os.name") + " " +
                                  str_at(d, "run.label"));
    return hay.find(lower(q)) != std::string::npos;
}

void resolve_selection(const std::vector<Saved>& all, const std::string& current_fp, Selection& sel) {
    if (sel.fingerprint.empty()) {
        std::map<std::string, int> count;
        for (const auto& s : all) count[str_at(s.doc, "system.hardware.fingerprint")]++;
        if (count.count(current_fp)) sel.fingerprint = current_fp;
        else if (!count.empty())
            sel.fingerprint = std::max_element(count.begin(), count.end(), [](auto& a, auto& b) {
                                  return a.second < b.second;
                              })->first;
    }
    if (sel.power.empty()) {
        std::map<std::string, int> count;
        for (const auto& s : all)
            if (str_at(s.doc, "system.hardware.fingerprint") == sel.fingerprint)
                count[str_at(s.doc, "system.power.source")]++;
        if (count.count("ac") || count.empty()) sel.power = "ac";
        else
            sel.power = std::max_element(count.begin(), count.end(), [](auto& a, auto& b) {
                            return a.second < b.second;
                        })->first;
    }
    if (sel.profile.empty()) {
        std::map<std::string, int> count;
        for (const auto& s : all)
            if (str_at(s.doc, "system.hardware.fingerprint") == sel.fingerprint &&
                str_at(s.doc, "run.profile") != "stress")
                count[str_at(s.doc, "run.profile")]++;
        if (count.count("standard")) sel.profile = "standard";
        else if (!count.empty())
            sel.profile = std::max_element(count.begin(), count.end(), [](auto& a, auto& b) {
                              return a.second < b.second;
                          })->first;
    }
}

namespace {
bool in_selection(const json::Value& d, const Selection& sel) {
    std::string power = str_at(d, "system.power.source");
    if (power == "unknown") power = "ac";
    return str_at(d, "system.hardware.fingerprint") == sel.fingerprint && str_at(d, "run.profile") == sel.profile &&
           (sel.power.empty() || power == sel.power);
}
}  // namespace

std::vector<const json::Value*> pick_runs(const std::vector<Saved>& all, const Selection& sel, const std::string& q) {
    std::vector<const json::Value*> out;
    for (auto it = all.rbegin(); it != all.rend() && static_cast<int>(out.size()) < sel.runs; ++it)
        if (in_selection(it->doc, sel) && matches_query(it->doc, q)) out.push_back(&it->doc);
    return out;
}

std::vector<std::pair<std::string, std::vector<const json::Value*>>> group_by_os(const std::vector<Saved>& all,
                                                                                const Selection& sel) {
    std::vector<std::pair<std::string, std::vector<const json::Value*>>> groups;
    for (auto it = all.rbegin(); it != all.rend(); ++it) {
        if (!in_selection(it->doc, sel)) continue;
        const std::string key = os_key(it->doc);
        auto g = std::find_if(groups.begin(), groups.end(), [&](auto& x) { return x.first == key; });
        if (g == groups.end()) {
            groups.push_back({key, {}});
            g = groups.end() - 1;
        }
        if (static_cast<int>(g->second.size()) < sel.runs) g->second.push_back(&it->doc);
    }
    return groups;
}

json::Value merge_runs(const std::vector<const json::Value*>& runs) {
    if (runs.empty()) return json::Value();
    json::Value out = *runs.front();   // newest run supplies system / tool info
    json::Value ids = json::Value::array();
    for (const auto* r : runs) ids.push_back(str_at(*r, "run.id"));
    out["run"]["id"] = "merged";
    out["run"]["label"] = "median of " + std::to_string(runs.size()) + " run(s)";
    out["merged_from"] = ids;

    json::Value tests = json::Value::array();
    const auto* first_tests = runs.front()->find("tests");
    if (first_tests && first_tests->is_array()) {
        for (const auto& t : first_tests->as_array()) {
            const std::string id = t.find("id") ? t.find("id")->string_or("") : "";
            std::vector<double> values;
            for (const auto* r : runs)
                if (const auto* ts = r->find("tests"); ts && ts->is_array())
                    for (const auto& x : ts->as_array())
                        if (x.find("id") && x.find("id")->string_or("") == id && x.find("status") &&
                            x.find("status")->string_or("") == "ok" && x.find("value") && x.find("value")->is_number())
                            values.push_back(x.find("value")->as_number());
            json::Value e = t;
            e["samples"] = json::Value::array();
            if (values.empty()) {
                tests.push_back(e);
                continue;
            }
            const Summary s = summarize(values);
            e["status"] = "ok";
            e["message"] = json::Value();
            e["value"] = s.median;
            e["value_stat"] = "median";
            e["stats"] = to_json(s);   // spread between runs
            for (double v : values) e["samples"].push_back(v);
            const auto* ref = e.find("reference");
            const auto* dir = e.find("direction");
            if (ref && ref->is_number() && dir)
                e["score"] = std::round(test_score(s.median, ref->as_number(),
                                                   dir->string_or("") == "higher_is_better"));
            tests.push_back(e);
        }
    }
    out["tests"] = tests;
    out["scores"] = compute_scores(out["tests"]);
    return out;
}

// ================================================================ sync
namespace {
int git(const std::string& dir, std::vector<std::string> args, const LogFn& log, std::string* out = nullptr) {
    args.insert(args.begin(), {"-C", dir});
    std::string o;
    const int rc = platform::run_capture("git", args, o);
    if (log && !o.empty()) {
        std::size_t p = 0;
        while (p < o.size()) {
            auto nl = o.find('\n', p);
            std::string line = o.substr(p, nl == std::string::npos ? std::string::npos : nl - p);
            if (!line.empty()) log("  " + line);
            if (nl == std::string::npos) break;
            p = nl + 1;
        }
    }
    if (out) *out = o;
    return rc;
}
}  // namespace

bool git_available(std::string* version) {
    std::string v;
    const bool ok = platform::run_capture("git", {"--version"}, v) == 0;
    if (version) *version = platform::trim(v);
    return ok;
}

SyncOutcome sync_setup(const std::string& url, std::string dir, const LogFn& log) {
    SyncOutcome r;
    if (!git_available()) {
        r.message = "git was not found. Install Git (Windows: https://git-scm.com/download/win) - see docs/sync.md";
        return r;
    }
    if (dir.empty()) dir = (fs::path(platform::data_dir()) / "results").string();
    dir = fs::absolute(dir).string();
    std::error_code ec;
    if (fs::exists(fs::path(dir) / ".git")) {
        if (log) log("using existing clone in " + dir);
    } else {
        fs::create_directories(fs::path(dir).parent_path(), ec);
        if (log) log("cloning " + url + " into " + dir);
        std::string o;
        if (platform::run_capture("git", {"clone", url, dir}, o) != 0) {
            r.message = "git clone failed: check the URL and your GitHub login (docs/sync.md)";
            return r;
        }
    }
    Config c = load_config();
    c.results_dir = dir;
    c.remote = url;
    std::string err;
    if (!save_config(c, &err)) {
        r.message = err;
        return r;
    }
    r.ok = true;
    r.message = "sync is set up. New results will be saved in " + dir;
    return r;
}

int import_results(const std::string& d, const std::vector<std::string>& files, const LogFn& log) {
    int imported = 0;
    for (const auto& f : files) {
        std::string err;
        auto doc = load_result(f, &err);
        if (!doc || !validate_result(*doc).empty()) {
            if (log) log("skipped " + f + ": not a valid Tenbin result");
            continue;
        }
        mask_home(*doc, platform::home_dir());
        std::string stamp = str_at(*doc, "run.started_at");
        stamp.erase(std::remove_if(stamp.begin(), stamp.end(), [](char ch) { return ch == '-' || ch == ':'; }),
                    stamp.end());
        std::replace(stamp.begin(), stamp.end(), 'T', '-');
        if (!stamp.empty() && stamp.back() == 'Z') stamp.pop_back();
        const std::string to = result_path(d, *doc, stamp);
        std::error_code ec;
        fs::create_directories(fs::path(to).parent_path(), ec);
        if (fs::exists(to)) continue;
        if (save_text(to, doc->dump(), &err)) ++imported;
    }
    return imported;
}

SyncOutcome sync_now(bool push, const LogFn& log) {
    SyncOutcome r;
    Config c = load_config();
    if (!git_available()) {
        r.message = "git was not found. Install Git (Windows: https://git-scm.com/download/win) - see docs/sync.md";
        return r;
    }
    const std::string d = results_dir(c);
    if (c.remote.empty() || !fs::exists(fs::path(d) / ".git")) {
        r.message = "sync is not set up yet: tenbin sync --setup https://github.com/USER/tenbin-results.git";
        return r;
    }
    if (log) log("downloading results from other computers...");
    if (git(d, {"pull", "--rebase", "--autostash"}, log) != 0 && log)
        log("warning: could not download (offline or not logged in?). Continuing with local results.");
    if (!fs::exists(fs::path(d) / "runs")) {
        r.ok = true;
        r.message = "no results to upload yet";
        return r;
    }
    git(d, {"add", "runs"}, nullptr);
    std::string status;
    git(d, {"status", "--porcelain", "--", "runs"}, nullptr, &status);
    for (std::size_t p = 0; p < status.size();) {
        if (status.compare(p, 2, "A ") == 0) ++r.uploaded;
        auto nl = status.find('\n', p);
        if (nl == std::string::npos) break;
        p = nl + 1;
    }
    if (!status.empty()) {
        std::string who;
        git(d, {"config", "user.email"}, nullptr, &who);
        std::vector<std::string> args;
        if (who.find('@') == std::string::npos)
            args = {"-c", "user.name=Tenbin", "-c", "user.email=tenbin@localhost"};
        const auto info = platform::os_info();
        const std::string from = str_at(info, "pretty_name").empty() ? "unknown OS" : str_at(info, "pretty_name");
        args.insert(args.end(),
                    {"commit", "-m", "results: " + std::to_string(std::max(r.uploaded, 1)) + " run(s) from " + from});
        if (git(d, args, log) != 0) {
            r.message = "git commit failed";
            return r;
        }
    }
    if (!push) {
        r.ok = true;
        r.message = "changes kept locally (no push)";
        return r;
    }
    if (git(d, {"push"}, log) != 0) {
        r.message = "upload failed: check your login / token (docs/sync.md). Results are safe locally; try again later.";
        return r;
    }
    r.ok = true;
    r.message = status.empty() ? "up to date - nothing new to upload"
                               : "uploaded " + std::to_string(std::max(r.uploaded, 1)) +
                                     " result(s). The report on GitHub updates in about a minute.";
    return r;
}

// ================================================================ recommendation
const std::vector<Preset>& presets() {
    // Weights: performance, efficiency, responsiveness. Same values as tools/build_report.py.
    static const std::vector<Preset> p = {
        {"balanced", "everyday / balanced", 0.30, 0.30, 0.40},
        {"performance", "work / games", 0.60, 0.10, 0.30},
        {"battery", "long battery life", 0.20, 0.65, 0.15},
        {"responsive", "snappy first", 0.20, 0.20, 0.60},
    };
    return p;
}

std::vector<Ranked> rank_systems(const std::vector<std::pair<std::string, json::Value>>& merged, const Preset& p) {
    std::vector<Ranked> out;
    for (const auto& [name, doc] : merged) {
        auto score = [&](const char* c) {
            const auto* v = doc.at_path(std::string("scores.") + c + ".value");
            return v && v->is_number() ? v->as_number() : 0.0;
        };
        Ranked r;
        r.os = name;
        r.perf = score("performance");
        r.eff = score("efficiency");
        r.resp = score("responsiveness");
        const auto* pb = doc.at_path("scores.efficiency.power_based");
        r.eff_partial = !(pb && pb->is_bool() && pb->as_bool());
        const auto* mf = doc.find("merged_from");
        r.runs = mf && mf->is_array() ? static_cast<int>(mf->as_array().size()) : 1;
        if (r.perf <= 0 || r.eff <= 0 || r.resp <= 0) continue;   // incomplete: cannot rank
        r.total = std::exp(p.w_perf * std::log(r.perf) + p.w_eff * std::log(r.eff) + p.w_resp * std::log(r.resp));
        out.push_back(r);
    }
    std::sort(out.begin(), out.end(), [](const Ranked& a, const Ranked& b) { return a.total > b.total; });
    for (std::size_t i = 0; i < out.size(); ++i) {
        const bool tie_prev = i > 0 && (out[i - 1].total - out[i].total) / out[i - 1].total < kTieFraction;
        out[i].rank = tie_prev ? out[i - 1].rank : static_cast<int>(i) + 1;
        if (tie_prev) out[i].tied = out[i - 1].tied = true;
    }
    return out;
}

}  // namespace tenbin

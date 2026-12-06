// The results library: where results are saved, privacy masking, finding and
// grouping saved runs, merging repeat runs and the use-case recommendation.
// SPDX-License-Identifier: MIT
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "json.hpp"

namespace tenbin {

// ------------------------------------------------------------ settings
struct Config {
    std::string results_dir;   // empty: ./tenbin-results
    std::string remote;        // git URL of the results repository, if synced
};
std::string config_path();
Config load_config();
bool save_config(const Config& c, std::string* error);
// The folder results are written to and read from.
std::string results_dir(const Config& c);

// ------------------------------------------------------------ privacy
// Replaces the user's home folder with "~" in every string of the document
// (paths in run.work_dir, command lines, test extras). Returns how many
// strings changed.
int mask_home(json::Value& doc, const std::string& home);

// ------------------------------------------------------------ files
// Path for a new result: <dir>/runs/<hardware fingerprint>/<os>-<time>-<profile>.json
std::string result_path(const std::string& dir, const json::Value& doc, const std::string& local_stamp);

struct Saved {
    std::string path;
    json::Value doc;
};
// Every tenbin-result file under dir (recursively), oldest first.
std::vector<Saved> scan_results(const std::string& dir);

// ------------------------------------------------------------ grouping
std::string os_key(const json::Value& doc);        // "fedora/kinoite", "windows/Professional"
std::string os_display(const json::Value& doc);    // "Fedora Linux 41 (Kinoite)", or label if set
std::string machine_display(const json::Value& doc);
// Case-insensitive substring match against os id, variant, name and label.
bool matches_query(const json::Value& doc, const std::string& query);

struct Selection {
    std::string fingerprint;      // empty: the current machine if it has results, else the most common
    std::string profile;          // empty: "standard" if present, else the most common non-stress profile
    int runs = 3;                 // newest N per OS
    std::string power;            // "ac" / "battery"; empty: ac if present. Never mixed.
};
// Resolves empty fields of `sel` from the library.
void resolve_selection(const std::vector<Saved>& all, const std::string& current_fp, Selection& sel);
// Newest runs (at most sel.runs) of one OS on the selected machine and profile.
std::vector<const json::Value*> pick_runs(const std::vector<Saved>& all, const Selection& sel,
                                          const std::string& os_query);
// All OS groups on the selected machine and profile: key -> newest runs.
std::vector<std::pair<std::string, std::vector<const json::Value*>>> group_by_os(const std::vector<Saved>& all,
                                                                                const Selection& sel);

// Merges repeat runs into one result: each test's value is the median of the
// runs, stats describe the spread between runs, scores are recomputed.
json::Value merge_runs(const std::vector<const json::Value*>& runs);

// ------------------------------------------------------------ sync (git)
using LogFn = std::function<void(const std::string&)>;
struct SyncOutcome {
    bool ok = false;
    int uploaded = 0;          // result files committed in this sync
    std::string message;       // one line for the user
};
bool git_available(std::string* version = nullptr);
// Clones the results repository (or reuses a clone) and saves the settings.
SyncOutcome sync_setup(const std::string& url, std::string dir, const LogFn& log);
// Copies result files into the results folder (home folder masked). Returns how many were new.
int import_results(const std::string& results_dir, const std::vector<std::string>& files, const LogFn& log);
// pull --rebase, commit new results, push.
SyncOutcome sync_now(bool push, const LogFn& log);

// ------------------------------------------------------------ recommendation
struct Preset {
    const char* id;
    const char* name;
    double w_perf, w_eff, w_resp;
};
const std::vector<Preset>& presets();
constexpr double kTieFraction = 0.03;   // closer than 3 %: shared rank

struct Ranked {
    std::string os;
    double perf = 0, eff = 0, resp = 0, total = 0;
    int rank = 0;
    bool tied = false;
    bool eff_partial = false;
    int runs = 0;
};
// Weighted geometric mean of the three category scores, sorted best first.
std::vector<Ranked> rank_systems(const std::vector<std::pair<std::string, json::Value>>& merged, const Preset& p);

}  // namespace tenbin

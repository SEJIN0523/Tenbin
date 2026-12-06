// Reading, validating and comparing saved result files.
// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "json.hpp"

namespace tenbin {

// Reads and parses a file; on failure returns null and sets `error`.
std::optional<json::Value> load_result(const std::string& path, std::string* error);
bool save_text(const std::string& path, const std::string& text, std::string* error);

// Structural check of a result document against format v1.
// Returns a list of problems; empty means valid.
std::vector<std::string> validate_result(const json::Value& doc);

struct CompareOptions {
    bool as_json = false;
};
// "base" is the reference (e.g. before update / Windows), "other" the candidate.
std::string compare_results(const json::Value& base, const json::Value& other, const CompareOptions& opt);

}  // namespace tenbin

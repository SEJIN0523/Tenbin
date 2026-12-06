// SPDX-License-Identifier: MIT
#include "result_tools.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "runner.hpp"

namespace tenbin {

std::optional<json::Value> load_result(const std::string& path, std::string* error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        if (error) *error = "cannot open " + path;
        return std::nullopt;
    }
    std::stringstream ss;
    ss << f.rdbuf();
    std::string text = ss.str();
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF) text.erase(0, 3);  // UTF-8 BOM
    json::ParseError pe;
    json::Value v = json::parse(text, &pe);
    if (!pe.message.empty()) {
        if (error) *error = path + ": JSON error at byte " + std::to_string(pe.offset) + ": " + pe.message;
        return std::nullopt;
    }
    return v;
}

bool save_text(const std::string& path, const std::string& text, std::string* error) {
    std::ofstream f(path, std::ios::binary);
    if (!f) {
        if (error) *error = "cannot write " + path;
        return false;
    }
    f << text;
    f.close();
    if (!f) {
        if (error) *error = "write failed: " + path;
        return false;
    }
    return true;
}

// ================================================================ validate
namespace {

enum class T { Null, Bool, Number, String, Array, Object };

bool is(const json::Value* v, T t) {
    if (!v) return false;
    switch (t) {
        case T::Null: return v->is_null();
        case T::Bool: return v->is_bool();
        case T::Number: return v->is_number();
        case T::String: return v->is_string();
        case T::Array: return v->is_array();
        case T::Object: return v->is_object();
    }
    return false;
}

void need(std::vector<std::string>& errs, const json::Value& doc, const std::string& path, T t,
          bool nullable = false) {
    const json::Value* v = doc.at_path(path);
    if (!v) {
        errs.push_back("missing " + path);
        return;
    }
    if (nullable && v->is_null()) return;
    if (!is(v, t)) errs.push_back("wrong type: " + path);
}

}  // namespace

std::vector<std::string> validate_result(const json::Value& doc) {
    std::vector<std::string> e;
    if (!doc.is_object()) return {"document is not a JSON object"};
    const auto* fmt = doc.find("format");
    if (!fmt || fmt->string_or("") != "tenbin-result") e.push_back("format must be \"tenbin-result\"");
    const auto* ver = doc.find("format_version");
    if (!ver || !ver->is_number()) e.push_back("missing format_version");
    else if (ver->as_number() != kFormatVersion)
        e.push_back("unsupported format_version " + format_value(ver->as_number()));

    need(e, doc, "tool.name", T::String);
    need(e, doc, "tool.version", T::String);
    need(e, doc, "run.id", T::String);
    need(e, doc, "run.started_at", T::String);
    need(e, doc, "run.profile", T::String);
    need(e, doc, "run.tags", T::Array);
    need(e, doc, "system.os.family", T::String);
    need(e, doc, "system.os.name", T::String, true);
    need(e, doc, "system.hardware.cpu", T::Object);
    need(e, doc, "system.hardware.fingerprint", T::String);
    need(e, doc, "system.power.source", T::String);
    need(e, doc, "system.power.mode.name", T::String);
    need(e, doc, "system.sensors.power.available", T::Bool);
    need(e, doc, "conditions.warnings", T::Array);
    need(e, doc, "scores.scoring_version", T::Number);
    for (const char* c : {"performance", "efficiency", "responsiveness"}) {
        need(e, doc, std::string("scores.") + c + ".value", T::Number, true);
        need(e, doc, std::string("scores.") + c + ".tests_used", T::Number);
    }

    const auto* tests = doc.find("tests");
    if (!is(tests, T::Array)) {
        e.push_back("tests must be an array");
        return e;
    }
    std::vector<std::string> ids;
    int i = 0;
    for (const auto& t : tests->as_array()) {
        const std::string where = "tests[" + std::to_string(i++) + "]";
        if (!t.is_object()) {
            e.push_back(where + " is not an object");
            continue;
        }
        const std::string id = t.find("id") ? t.find("id")->string_or("") : "";
        if (id.empty()) e.push_back(where + ".id missing");
        if (std::find(ids.begin(), ids.end(), id) != ids.end()) e.push_back("duplicate test id " + id);
        ids.push_back(id);
        const std::string w = id.empty() ? where : id;
        for (const char* k : {"category", "title", "unit", "direction", "status"})
            if (!is(t.find(k), T::String)) e.push_back(w + "." + k + " missing");
        const std::string cat = t.find("category") ? t.find("category")->string_or("") : "";
        if (cat != "performance" && cat != "efficiency" && cat != "responsiveness" && cat != "stress")
            e.push_back(w + ".category invalid");
        const std::string dir = t.find("direction") ? t.find("direction")->string_or("") : "";
        if (dir != "higher_is_better" && dir != "lower_is_better") e.push_back(w + ".direction invalid");
        const std::string st = t.find("status") ? t.find("status")->string_or("") : "";
        if (st != "ok" && st != "skipped" && st != "failed") e.push_back(w + ".status invalid");
        if (!is(t.find("samples"), T::Array)) e.push_back(w + ".samples missing");
        if (st == "ok") {
            if (!is(t.find("value"), T::Number)) e.push_back(w + ".value must be a number when ok");
            if (!is(t.find("stats"), T::Object)) e.push_back(w + ".stats missing");
            if (is(t.find("samples"), T::Array) && t.find("samples")->as_array().empty())
                e.push_back(w + ".samples empty");
        }
    }
    return e;
}

// ================================================================ compare
namespace {

std::string str_at(const json::Value& d, const char* path) {
    const auto* v = d.at_path(path);
    if (!v) return "-";
    if (v->is_string()) return v->as_string();
    if (v->is_number()) return format_value(v->as_number());
    return "-";
}

std::optional<double> num_at(const json::Value& d, const std::string& path) {
    const auto* v = d.at_path(path);
    if (v && v->is_number()) return v->as_number();
    return std::nullopt;
}

const json::Value* find_test(const json::Value& doc, const std::string& id) {
    const auto* tests = doc.find("tests");
    if (!tests || !tests->is_array()) return nullptr;
    for (const auto& t : tests->as_array())
        if (t.find("id") && t.find("id")->string_or("") == id) return &t;
    return nullptr;
}

std::string pad(std::string s, std::size_t w) {
    // Count UTF-8 code points, not bytes, for alignment.
    std::size_t cps = 0;
    for (unsigned char c : s)
        if ((c & 0xC0) != 0x80) ++cps;
    if (cps < w) s.append(w - cps, ' ');
    return s;
}

std::string run_title(const json::Value& d) {
    std::string t = str_at(d, "system.os.pretty_name");
    if (t == "-") t = str_at(d, "system.os.name");
    const auto label = str_at(d, "run.label");
    if (label != "-") t += " [" + label + "]";
    return t;
}

std::string joined_names(const json::Value& d, const char* path, const char* key) {
    const auto* v = d.at_path(path);
    if (!v || !v->is_array()) return "-";
    std::string out;
    for (const auto& x : v->as_array()) {
        const auto* n = x.find(key);
        if (n && n->is_string()) out += (out.empty() ? "" : ", ") + n->as_string();
    }
    return out.empty() ? "-" : out;
}

std::string memory_desc(const json::Value& d) {
    std::string s = str_at(d, "system.hardware.details.memory.summary");
    if (s != "-") return s;
    const auto b = num_at(d, "system.hardware.memory_bytes");
    if (!b) return "-";
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.0f GiB", *b / 1073741824.0);
    return buf;
}

struct Change {
    std::string what, from, to;
};

// What differs between two runs, so compare can say what kind of comparison it is.
struct Diff {
    std::vector<Change> hardware;
    bool os_family = false, os_update = false, power_mode = false;
    std::string kind;   // os | hardware | update | power-mode | mixed | repeat
};

Diff diff_runs(const json::Value& a, const json::Value& b) {
    Diff d;
    auto check = [&](const char* what, const std::string& x, const std::string& y) {
        if (x != y && !(x == "-" && y == "-")) d.hardware.push_back({what, x, y});
    };
    check("CPU", str_at(a, "system.hardware.cpu.model"), str_at(b, "system.hardware.cpu.model"));
    check("threads", str_at(a, "system.hardware.cpu.logical_cores"), str_at(b, "system.hardware.cpu.logical_cores"));
    check("board", str_at(a, "system.hardware.board_name"), str_at(b, "system.hardware.board_name"));
    check("BIOS", str_at(a, "system.hardware.bios_version"), str_at(b, "system.hardware.bios_version"));
    // Names differ between OSes (pci.ids vs Windows drivers), so compare stable keys
    // and only show the names.
    const bool sa = str_at(a, "system.hardware.details.memory.summary") != "-";
    const bool sb = str_at(b, "system.hardware.details.memory.summary") != "-";
    const auto ma = num_at(a, "system.hardware.memory_bytes"), mb = num_at(b, "system.hardware.memory_bytes");
    if (sa && sb) check("memory", memory_desc(a), memory_desc(b));
    else if (ma && mb && std::fabs(*ma - *mb) / std::max(*ma, *mb) >= 0.10)
        d.hardware.push_back({"memory", memory_desc(a), memory_desc(b)});
    auto keys = [](const json::Value& doc, const char* path, bool sizes) {
        std::vector<std::string> k;
        if (const auto* v = doc.at_path(path); v && v->is_array())
            for (const auto& x : v->as_array()) {
                if (sizes) {
                    const auto* s = x.find("size_bytes");
                    if (s && s->is_number() && s->as_number() >= 16e9)   // ignore tiny / virtual disks
                        k.push_back(std::to_string(static_cast<long long>(std::llround(s->as_number() / 1e10))));
                } else {
                    const auto* ven = x.find("vendor_id");
                    const auto* dev = x.find("device_id");
                    if (ven && dev && ven->is_string() && dev->is_string())
                        k.push_back(ven->as_string() + ":" + dev->as_string());
                }
            }
        std::sort(k.begin(), k.end());
        return k;
    };
    const auto ga = keys(a, "system.hardware.details.gpus", false), gb = keys(b, "system.hardware.details.gpus", false);
    if (!ga.empty() && !gb.empty() && ga != gb)
        d.hardware.push_back({"GPU", joined_names(a, "system.hardware.details.gpus", "name"),
                              joined_names(b, "system.hardware.details.gpus", "name")});
    const auto da = keys(a, "system.hardware.details.storage", true),
               db = keys(b, "system.hardware.details.storage", true);
    if (!da.empty() && !db.empty() && da != db)
        d.hardware.push_back({"storage", joined_names(a, "system.hardware.details.storage", "model"),
                              joined_names(b, "system.hardware.details.storage", "model")});
    d.os_family = str_at(a, "system.os.family") != str_at(b, "system.os.family") ||
                  str_at(a, "system.os.id") != str_at(b, "system.os.id") ||
                  str_at(a, "system.os.variant") != str_at(b, "system.os.variant");
    d.os_update = !d.os_family && str_at(a, "system.os.update_marker") != str_at(b, "system.os.update_marker");
    d.power_mode = str_at(a, "system.power.mode.name") != str_at(b, "system.power.mode.name") ||
                   str_at(a, "run.power_mode_label") != str_at(b, "run.power_mode_label");
    const bool hw = !d.hardware.empty();
    const bool os = d.os_family || d.os_update;
    d.kind = hw && os ? "mixed" : hw ? "hardware" : d.os_family ? "os" : d.os_update ? "update"
           : d.power_mode ? "power-mode" : "repeat";
    return d;
}

const char* kind_text(const std::string& k) {
    if (k == "os") return "OS vs OS on the same hardware";
    if (k == "hardware") return "hardware change, same OS";
    if (k == "update") return "same OS before / after an update";
    if (k == "power-mode") return "power modes on the same OS and hardware";
    if (k == "mixed") return "hardware AND OS changed";
    return "repeat run (nothing changed)";
}

}  // namespace

std::string compare_results(const json::Value& a, const json::Value& b, const CompareOptions& opt) {
    std::vector<std::string> warnings;
    const Diff diff = diff_runs(a, b);
    // "cli" and "gui-quiet" (the app launches the CLI and stops drawing) are the same measurement.
    auto drawing = [](const std::string& f) { return f == "gui" || f == "gui-live"; };
    if (drawing(str_at(a, "run.frontend")) != drawing(str_at(b, "run.frontend")))
        warnings.push_back("one run came from the GUI and one from the command line: the GUI adds a little load");
    if (diff.kind == "mixed")
        warnings.push_back("both hardware and OS changed: differences cannot be pinned on either");
    if (diff.kind == "hardware" && diff.power_mode)
        warnings.push_back("the power mode changed too");
    if (diff.kind == "os" && diff.power_mode)
        warnings.push_back("power modes differ between the two OSes (" + str_at(a, "system.power.mode.name") + " vs " +
                           str_at(b, "system.power.mode.name") + ")");
    if (str_at(a, "run.profile") != str_at(b, "run.profile"))
        warnings.push_back("different profiles (" + str_at(a, "run.profile") + " vs " + str_at(b, "run.profile") + ")");
    if (str_at(a, "system.power.source") != str_at(b, "system.power.source"))
        warnings.push_back("different power source (" + str_at(a, "system.power.source") + " vs " +
                           str_at(b, "system.power.source") + ")");
    if (str_at(a, "tool.version") != str_at(b, "tool.version"))
        warnings.push_back("different Tenbin versions (" + str_at(a, "tool.version") + " vs " +
                           str_at(b, "tool.version") + ")");
    if (str_at(a, "scores.scoring_version") != str_at(b, "scores.scoring_version"))
        warnings.push_back("different scoring versions: scores are not comparable");
    auto comp_family = [](const std::string& c) { return c.substr(0, c.find(' ')); };
    if (comp_family(str_at(a, "tool.compiler")) != comp_family(str_at(b, "tool.compiler")))
        warnings.push_back("built with different compilers (" + str_at(a, "tool.compiler") + " / " +
                           str_at(b, "tool.compiler") + "): CPU throughput partly reflects the compiler");
    const auto ma = num_at(a, "system.hardware.memory_bytes"), mb = num_at(b, "system.hardware.memory_bytes");
    if (ma && mb && std::fabs(*ma - *mb) / std::max(*ma, *mb) > 0.10)
        warnings.push_back("installed memory differs by more than 10 %");

    struct Row {
        std::string id, title, unit, verdict;
        std::optional<double> va, vb, change_pct;
    };
    std::vector<Row> rows;
    std::vector<std::string> ids;
    for (const auto* doc : {&a, &b})
        if (const auto* ts = doc->find("tests"); ts && ts->is_array())
            for (const auto& t : ts->as_array()) {
                std::string id = t.find("id") ? t.find("id")->string_or("") : "";
                if (!id.empty() && std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
            }

    int better = 0, worse = 0, same = 0;
    for (const auto& id : ids) {
        const auto* ta = find_test(a, id);
        const auto* tb = find_test(b, id);
        Row r;
        r.id = id;
        const auto* any = ta ? ta : tb;
        r.title = any->find("title") ? any->find("title")->string_or("") : "";
        r.unit = any->find("unit") ? any->find("unit")->string_or("") : "";
        const bool higher = any->find("direction") && any->find("direction")->string_or("") == "higher_is_better";
        if (ta && ta->find("value") && ta->find("value")->is_number()) r.va = ta->find("value")->as_number();
        if (tb && tb->find("value") && tb->find("value")->is_number()) r.vb = tb->find("value")->as_number();
        if (r.va && r.vb && *r.va != 0) {
            r.change_pct = 100.0 * (*r.vb - *r.va) / std::fabs(*r.va);
            // Noise band: twice the larger coefficient of variation, at least 2 %.
            double cv = 0;
            for (const auto* t : {ta, tb})
                if (const auto* st = t->find("stats"))
                    if (const auto* c = st->find("cv"); c && c->is_number()) cv = std::max(cv, c->as_number());
            const double band = std::clamp(200.0 * cv, 2.0, 20.0);
            const double gain = higher ? *r.change_pct : -*r.change_pct;
            if (std::fabs(*r.change_pct) <= band) {
                r.verdict = "same";
                ++same;
            } else if (gain > 0) {
                r.verdict = "better";
                ++better;
            } else {
                r.verdict = "worse";
                ++worse;
            }
        } else {
            r.verdict = "n/a";
        }
        rows.push_back(r);
    }

    if (opt.as_json) {
        json::Value o = json::Value::object();
        o["format"] = "tenbin-compare";
        o["format_version"] = 1;
        json::Value base = json::Value::object(), other = json::Value::object();
        base["run_id"] = str_at(a, "run.id");
        base["title"] = run_title(a);
        other["run_id"] = str_at(b, "run.id");
        other["title"] = run_title(b);
        o["base"] = base;
        o["other"] = other;
        o["kind"] = diff.kind;
        json::Value ch = json::Value::array();
        for (const auto& c : diff.hardware) {
            json::Value x = json::Value::object();
            x["what"] = c.what;
            x["base"] = c.from;
            x["other"] = c.to;
            ch.push_back(x);
        }
        o["hardware_changes"] = ch;
        json::Value w = json::Value::array();
        for (const auto& s : warnings) w.push_back(s);
        o["warnings"] = w;
        json::Value sc = json::Value::object();
        for (const char* c : {"performance", "efficiency", "responsiveness"}) {
            json::Value x = json::Value::object();
            x["base"] = num_at(a, std::string("scores.") + c + ".value");
            x["other"] = num_at(b, std::string("scores.") + c + ".value");
            sc[c] = x;
        }
        o["scores"] = sc;
        json::Value tr = json::Value::array();
        for (const auto& r : rows) {
            json::Value x = json::Value::object();
            x["id"] = r.id;
            x["unit"] = r.unit;
            x["base"] = r.va;
            x["other"] = r.vb;
            x["change_percent"] = r.change_pct;
            x["verdict"] = r.verdict;
            tr.push_back(x);
        }
        o["tests"] = tr;
        json::Value sum = json::Value::object();
        sum["better"] = better;
        sum["worse"] = worse;
        sum["same"] = same;
        o["summary"] = sum;
        return o.dump();
    }

    std::ostringstream out;
    out << "A (base):  " << run_title(a) << "  |  power: " << str_at(a, "system.power.mode.name") << " / "
        << str_at(a, "system.power.source") << "  |  " << str_at(a, "run.started_at") << "\n";
    out << "B (other): " << run_title(b) << "  |  power: " << str_at(b, "system.power.mode.name") << " / "
        << str_at(b, "system.power.source") << "  |  " << str_at(b, "run.started_at") << "\n\n";
    out << "comparison: " << kind_text(diff.kind) << "\n";
    for (const auto& c : diff.hardware) out << "  changed " << c.what << ": " << c.from << "  ->  " << c.to << "\n";
    out << "\n";
    for (const auto& w : warnings) out << "warning: " << w << "\n";
    if (!warnings.empty()) out << "\n";

    out << pad("score", 18) << pad("A", 10) << pad("B", 10) << "change\n";
    for (const char* c : {"performance", "efficiency", "responsiveness"}) {
        auto sa = num_at(a, std::string("scores.") + c + ".value");
        auto sb = num_at(b, std::string("scores.") + c + ".value");
        out << pad(c, 18) << pad(sa ? format_value(*sa) : "-", 10) << pad(sb ? format_value(*sb) : "-", 10);
        if (sa && sb && *sa > 0) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%+.1f %%", 100.0 * (*sb - *sa) / *sa);
            out << buf;
        }
        out << "\n";
    }
    auto pa = num_at(a, "scores.performance.peak"), pb = num_at(b, "scores.performance.peak");
    if (pa || pb)
        out << pad("  (peak)", 18) << pad(pa ? format_value(*pa) : "-", 10) << pad(pb ? format_value(*pb) : "-", 10)
            << "\n";
    out << "\n";

    out << pad("test", 26) << pad("A", 12) << pad("B", 12) << pad("unit", 9) << pad("change", 10) << "verdict\n";
    for (const auto& r : rows) {
        out << pad(r.id, 26) << pad(r.va ? format_value(*r.va) : "-", 12) << pad(r.vb ? format_value(*r.vb) : "-", 12)
            << pad(r.unit, 9);
        if (r.change_pct) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%+.1f %%", *r.change_pct);
            out << pad(buf, 10);
        } else {
            out << pad("-", 10);
        }
        out << r.verdict << "\n";
    }
    out << "\nB vs A: " << better << " better, " << worse << " worse, " << same << " within noise\n";
    return out.str();
}

}  // namespace tenbin

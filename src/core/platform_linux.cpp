// Linux implementation (Fedora Kinoite / Hiyori OS, Debian / Kokage OS, others).
// Reads /proc and /sys only: no root needed except for RAPL energy on most kernels.
// SPDX-License-Identifier: MIT
#include <pwd.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <signal.h>
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

#include "platform.hpp"

extern char** environ;

namespace fs = std::filesystem;

namespace tenbin::platform {
namespace {

std::optional<std::string> read_text(const fs::path& p) {
    std::ifstream f(p);
    if (!f) return std::nullopt;
    std::stringstream ss;
    ss << f.rdbuf();
    if (f.bad()) return std::nullopt;
    return ss.str();
}

std::optional<std::string> read_line(const fs::path& p) {
    auto t = read_text(p);
    if (!t) return std::nullopt;
    auto nl = t->find('\n');
    if (nl != std::string::npos) t->resize(nl);
    return trim(*t);
}

std::optional<double> read_number(const fs::path& p) {
    auto l = read_line(p);
    if (!l || l->empty()) return std::nullopt;
    char* end = nullptr;
    double d = std::strtod(l->c_str(), &end);
    if (end == l->c_str()) return std::nullopt;
    return d;
}

json::Value str_or_null(const std::optional<std::string>& s) {
    if (s && !s->empty()) return json::Value(*s);
    return json::Value();
}

std::map<std::string, std::string> parse_os_release() {
    std::map<std::string, std::string> kv;
    auto t = read_text("/etc/os-release");
    if (!t) t = read_text("/usr/lib/os-release");
    if (!t) return kv;
    std::istringstream in(*t);
    std::string line;
    while (std::getline(in, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos || line.empty() || line[0] == '#') continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (v.size() >= 2 && (v.front() == '"' || v.front() == '\'') && v.back() == v.front())
            v = v.substr(1, v.size() - 2);
        kv[k] = v;
    }
    return kv;
}

std::string iso_time(std::time_t t) {
    char buf[32];
    std::tm tm{};
    gmtime_r(&t, &tm);
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}

const char* getenv_or_null(const char* k) {
    const char* v = std::getenv(k);
    return (v && *v) ? v : nullptr;
}

}  // namespace

// ================================================================ static info
json::Value os_info() {
    auto rel = parse_os_release();
    auto get = [&](const char* k) -> std::optional<std::string> {
        auto it = rel.find(k);
        if (it == rel.end()) return std::nullopt;
        return it->second;
    };
    json::Value o = json::Value::object();
    o["family"] = "linux";
    o["name"] = str_or_null(get("NAME"));
    o["pretty_name"] = str_or_null(get("PRETTY_NAME"));
    o["id"] = str_or_null(get("ID"));
    o["id_like"] = str_or_null(get("ID_LIKE"));
    o["version"] = str_or_null(get("VERSION_ID"));
    o["variant"] = str_or_null(get("VARIANT_ID"));

    // Image / build identifiers: these change when the OS is updated.
    std::optional<std::string> build = get("BUILD_ID");
    if (!build) build = get("IMAGE_VERSION");
    if (!build) build = get("OSTREE_VERSION");
    o["build"] = str_or_null(build);

    utsname u{};
    if (uname(&u) == 0) {
        o["kernel"] = std::string(u.release);
        o["kernel_version"] = std::string(u.version);
        o["arch"] = std::string(u.machine);
    }
    o["desktop"] = getenv_or_null("XDG_CURRENT_DESKTOP") ? json::Value(getenv_or_null("XDG_CURRENT_DESKTOP")) : json::Value();
    o["session_type"] = getenv_or_null("XDG_SESSION_TYPE") ? json::Value(getenv_or_null("XDG_SESSION_TYPE")) : json::Value();

    json::Value details = json::Value::object();
    // rpm-ostree / bootc (Fedora Kinoite, Hiyori OS): booted deployment checksum.
    if (fs::exists("/run/ostree-booted")) {
        details["ostree"] = true;
        if (auto cmd = read_line("/proc/cmdline")) {
            auto pos = cmd->find("ostree=");
            if (pos != std::string::npos) {
                auto end = cmd->find(' ', pos);
                details["ostree_deployment"] = cmd->substr(pos + 7, end == std::string::npos ? std::string::npos : end - pos - 7);
            }
        }
    }
    // Debian family (Kokage OS): debian_version and last package database change.
    if (auto dv = read_line("/etc/debian_version")) details["debian_version"] = *dv;
    struct stat st{};
    if (stat("/var/lib/dpkg/status", &st) == 0) details["packages_changed_at"] = iso_time(st.st_mtime);
    else if (stat("/var/lib/rpm", &st) == 0 && !fs::exists("/run/ostree-booted"))
        details["packages_changed_at"] = iso_time(st.st_mtime);
    o["details"] = details;

    // One string that changes whenever the OS image, kernel or packages change.
    auto field = [](const json::Value& v, const char* k) {
        const json::Value* f = v.find(k);
        return f ? f->string_or("") : std::string();
    };
    std::string marker = field(o, "kernel") + "|" + get("VERSION_ID").value_or("") + "|" +
                         build.value_or("") + "|" + field(details, "ostree_deployment") + "|" +
                         field(details, "debian_version") + "|" + field(details, "packages_changed_at");
    o["update_marker"] = fnv1a_hex(marker);
    return o;
}

json::Value hardware_info() {
    json::Value hw = json::Value::object();
    json::Value cpu = json::Value::object();

    std::string model = cpuid_brand();
    std::string vendor;
    int logical = 0;
    std::set<std::pair<std::string, std::string>> cores;
    std::string phys_id, core_id;
    if (auto t = read_text("/proc/cpuinfo")) {
        std::istringstream in(*t);
        std::string line;
        while (std::getline(in, line)) {
            auto colon = line.find(':');
            if (colon == std::string::npos) {
                if (!core_id.empty()) cores.insert({phys_id, core_id});
                phys_id.clear();
                core_id.clear();
                continue;
            }
            std::string k = trim(line.substr(0, colon)), v = trim(line.substr(colon + 1));
            if (k == "processor") ++logical;
            else if (k == "model name" && model.empty()) model = v;
            else if (k == "vendor_id" && vendor.empty()) vendor = v;
            else if (k == "physical id") phys_id = v;
            else if (k == "core id") core_id = v;
        }
        if (!core_id.empty()) cores.insert({phys_id, core_id});
    }
    if (logical == 0) logical = static_cast<int>(sysconf(_SC_NPROCESSORS_ONLN));
    cpu["model"] = model.empty() ? json::Value() : json::Value(model);
    cpu["vendor"] = vendor.empty() ? json::Value() : json::Value(vendor);
    cpu["logical_cores"] = logical;
    cpu["physical_cores"] = cores.empty() ? json::Value() : json::Value(static_cast<int>(cores.size()));
    hw["cpu"] = cpu;

    if (auto t = read_text("/proc/meminfo")) {
        std::istringstream in(*t);
        std::string k;
        unsigned long long kb = 0;
        std::string unit;
        while (in >> k >> kb >> unit) {
            if (k == "MemTotal:") {
                hw["memory_bytes"] = kb * 1024ULL;
                break;
            }
        }
    }

    const fs::path dmi = "/sys/class/dmi/id";
    hw["system_vendor"] = str_or_null(read_line(dmi / "sys_vendor"));
    hw["product_name"] = str_or_null(read_line(dmi / "product_name"));
    hw["board_vendor"] = str_or_null(read_line(dmi / "board_vendor"));
    hw["board_name"] = str_or_null(read_line(dmi / "board_name"));
    hw["bios_version"] = str_or_null(read_line(dmi / "bios_version"));

    // Same inputs as the Windows build so that both OSes on one machine match.
    auto field = [&](const char* k) {
        const json::Value* f = hw.find(k);
        return f ? f->string_or("") : std::string();
    };
    std::string fp = model + "|" + std::to_string(logical) + "|" + field("board_vendor") + "|" +
                     field("board_name") + "|" + field("product_name");
    hw["fingerprint"] = fnv1a_hex(fp);
    return hw;
}

json::Value power_state() {
    json::Value o = json::Value::object();
    bool have_mains = false, mains_online = false, have_battery = false, discharging = false;
    std::optional<double> percent;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator("/sys/class/power_supply", ec)) {
        auto type = read_line(e.path() / "type").value_or("");
        if (type == "Mains") {
            have_mains = true;
            if (read_number(e.path() / "online").value_or(0) > 0) mains_online = true;
        } else if (type == "Battery") {
            // Skip peripheral batteries (mice, headsets).
            if (read_line(e.path() / "scope").value_or("") == "Device") continue;
            have_battery = true;
            if (auto c = read_number(e.path() / "capacity")) percent = c;
            if (read_line(e.path() / "status").value_or("") == "Discharging") discharging = true;
        }
    }
    std::string source = "unknown";
    if (have_battery && discharging) source = "battery";
    else if (mains_online) source = "ac";
    else if (!have_battery) source = "ac";  // desktops usually expose nothing
    else if (have_mains) source = "battery";
    o["source"] = source;
    o["has_battery"] = have_battery;
    o["battery_percent"] = percent;
    return o;
}

json::Value power_mode() {
    json::Value o = json::Value::object();
    json::Value d = json::Value::object();
    auto profile = read_line("/sys/firmware/acpi/platform_profile");
    auto governor = read_line("/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor");
    auto epp = read_line("/sys/devices/system/cpu/cpu0/cpufreq/energy_performance_preference");
    auto driver = read_line("/sys/devices/system/cpu/cpu0/cpufreq/scaling_driver");
    auto amd = read_line("/sys/devices/system/cpu/amd_pstate/status");
    auto boost = read_line("/sys/devices/system/cpu/cpufreq/boost");
    d["platform_profile"] = str_or_null(profile);
    d["governor"] = str_or_null(governor);
    d["energy_performance_preference"] = str_or_null(epp);
    d["scaling_driver"] = str_or_null(driver);
    d["amd_pstate"] = str_or_null(amd);
    d["boost"] = str_or_null(boost);

    std::string name = "unknown";
    if (profile) {
        if (*profile == "low-power" || *profile == "quiet" || *profile == "cool") name = "power-saver";
        else if (*profile == "balanced" || *profile == "balanced-performance") name = "balanced";
        else if (*profile == "performance") name = "performance";
    } else if (epp) {
        if (*epp == "performance") name = "performance";
        else if (*epp == "balance_performance" || *epp == "default") name = "balanced";
        else if (*epp == "balance_power" || *epp == "power") name = "power-saver";
    } else if (governor) {
        if (*governor == "performance") name = "performance";
        else if (*governor == "schedutil" || *governor == "ondemand") name = "balanced";
    }
    o["name"] = name;
    o["details"] = d;
    return o;
}

// ================================================================ sensors
std::optional<CpuTimes> read_cpu_times() {
    std::ifstream f("/proc/stat");
    std::string cpu;
    unsigned long long v[10] = {};
    if (!(f >> cpu) || cpu != "cpu") return std::nullopt;
    for (auto& x : v)
        if (!(f >> x)) break;
    // user nice system idle iowait irq softirq steal guest guest_nice
    const unsigned long long idle = v[3] + v[4];
    const unsigned long long total = v[0] + v[1] + v[2] + v[3] + v[4] + v[5] + v[6] + v[7];
    return CpuTimes{total - idle, total};
}

std::optional<double> cpu_freq_mhz() {
    double sum = 0;
    int n = 0;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator("/sys/devices/system/cpu", ec)) {
        auto name = e.path().filename().string();
        if (name.rfind("cpu", 0) != 0 || name.size() < 4 || !std::isdigit(static_cast<unsigned char>(name[3])))
            continue;
        if (auto khz = read_number(e.path() / "cpufreq/scaling_cur_freq")) {
            sum += *khz / 1000.0;
            ++n;
        }
    }
    if (n > 0) return sum / n;
    // Fallback (VMs, some ARM boards): /proc/cpuinfo "cpu MHz".
    if (auto t = read_text("/proc/cpuinfo")) {
        std::istringstream in(*t);
        std::string line;
        while (std::getline(in, line)) {
            if (line.rfind("cpu MHz", 0) == 0) {
                auto c = line.find(':');
                if (c != std::string::npos) {
                    sum += std::strtod(line.c_str() + c + 1, nullptr);
                    ++n;
                }
            }
        }
    }
    if (n > 0) return sum / n;
    return std::nullopt;
}

std::string cpu_freq_source() {
    if (fs::exists("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq")) return "cpufreq/scaling_cur_freq";
    return "/proc/cpuinfo";
}

namespace {
struct TempPath {
    fs::path path;
    std::string source;
};

const TempPath& find_temp_path() {
    static TempPath tp;
    static std::once_flag once;
    std::call_once(once, [] {
        // Preferred hwmon drivers, in order.
        const std::vector<std::pair<std::string, std::string>> wanted = {
            {"k10temp", "Tctl"}, {"zenpower", "Tdie"}, {"coretemp", "Package id 0"},
            {"cpu_thermal", ""}, {"acpitz", ""}};
        std::error_code ec;
        for (const auto& [drv, label] : wanted) {
            for (const auto& e : fs::directory_iterator("/sys/class/hwmon", ec)) {
                if (read_line(e.path() / "name").value_or("") != drv) continue;
                for (int i = 1; i <= 16; ++i) {
                    auto input = e.path() / ("temp" + std::to_string(i) + "_input");
                    if (!fs::exists(input)) continue;
                    auto lbl = read_line(e.path() / ("temp" + std::to_string(i) + "_label")).value_or("");
                    if (label.empty() || lbl == label || i == 1) {
                        tp = {input, "hwmon/" + drv + (lbl.empty() ? "" : "/" + lbl)};
                        if (label.empty() || lbl == label) return;
                    }
                }
                if (!tp.path.empty()) return;
            }
        }
        for (const auto& e : fs::directory_iterator("/sys/class/thermal", ec)) {
            if (read_line(e.path() / "type").value_or("") == "x86_pkg_temp") {
                tp = {e.path() / "temp", "thermal/x86_pkg_temp"};
                return;
            }
        }
    });
    return tp;
}
}  // namespace

std::optional<double> cpu_temp_c() {
    const auto& tp = find_temp_path();
    if (tp.path.empty()) return std::nullopt;
    if (auto v = read_number(tp.path)) return *v / 1000.0;
    return std::nullopt;
}

std::string cpu_temp_source() { return find_temp_path().source; }

// ================================================================ power sensors
namespace {

class RaplSensor final : public PowerSensor {
public:
    RaplSensor(fs::path energy, double max_range_uj) : energy_(std::move(energy)), max_uj_(max_range_uj) {}
    std::string method() const override { return "rapl"; }
    std::string scope() const override { return "cpu-package"; }
    bool cumulative() const override { return true; }
    std::optional<double> read_energy_j() override {
        auto uj = read_number(energy_);
        if (!uj) return std::nullopt;
        std::lock_guard lk(m_);
        if (last_ >= 0) {
            double d = *uj - last_;
            if (d < 0) d += max_uj_;  // counter wrapped
            acc_uj_ += d;
        }
        last_ = *uj;
        return acc_uj_ / 1e6;
    }

private:
    fs::path energy_;
    double max_uj_;
    double last_ = -1, acc_uj_ = 0;
    std::mutex m_;
};

class BatterySensor final : public PowerSensor {
public:
    explicit BatterySensor(fs::path dir) : dir_(std::move(dir)) {}
    std::string method() const override { return "battery"; }
    std::string scope() const override { return "system-battery"; }
    bool cumulative() const override { return false; }
    std::optional<double> read_power_w() override {
        if (read_line(dir_ / "status").value_or("") != "Discharging") return std::nullopt;
        if (auto p = read_number(dir_ / "power_now")) return std::fabs(*p) / 1e6;
        auto i = read_number(dir_ / "current_now");
        auto v = read_number(dir_ / "voltage_now");
        if (i && v) return std::fabs(*i) * *v / 1e12;
        return std::nullopt;
    }

private:
    fs::path dir_;
};

std::unique_ptr<PowerSensor> try_rapl(std::vector<std::string>& notes) {
    std::error_code ec;
    for (const auto& e : fs::directory_iterator("/sys/class/powercap", ec)) {
        auto name = read_line(e.path() / "name").value_or("");
        if (name.rfind("package", 0) != 0) continue;
        auto energy = e.path() / "energy_uj";
        if (!read_number(energy)) {
            notes.push_back("RAPL found at " + e.path().string() +
                            " but energy_uj is not readable (run as root or add a udev rule; see docs/power.md)");
            return nullptr;
        }
        double range = read_number(e.path() / "max_energy_range_uj").value_or(262143328850.0);
        notes.push_back("using RAPL " + e.path().string() + " (CPU package energy)");
        return std::make_unique<RaplSensor>(energy, range);
    }
    notes.push_back("no RAPL package domain in /sys/class/powercap");
    return nullptr;
}

std::unique_ptr<PowerSensor> try_battery(std::vector<std::string>& notes) {
    std::error_code ec;
    for (const auto& e : fs::directory_iterator("/sys/class/power_supply", ec)) {
        if (read_line(e.path() / "type").value_or("") != "Battery") continue;
        if (read_line(e.path() / "scope").value_or("") == "Device") continue;
        if (read_line(e.path() / "status").value_or("") != "Discharging") {
            notes.push_back("battery " + e.path().filename().string() +
                            " is not discharging (unplug AC to measure whole-system power)");
            return nullptr;
        }
        auto s = std::make_unique<BatterySensor>(e.path());
        if (!s->read_power_w()) {
            notes.push_back("battery " + e.path().filename().string() + " reports no power_now/current_now");
            return nullptr;
        }
        notes.push_back("using battery discharge rate " + e.path().string() + " (whole system)");
        return s;
    }
    notes.push_back("no system battery");
    return nullptr;
}

}  // namespace

SensorProbe open_power_sensor(const std::string& pref) {
    SensorProbe p;
    if (pref == "none") {
        p.notes.push_back("power sensor disabled by --power-sensor none");
        return p;
    }
    // On battery the discharge rate covers the whole system, which is what an
    // OS comparison wants; RAPL only sees the CPU package.
    if (pref == "auto" || pref == "battery") p.sensor = try_battery(p.notes);
    if (!p.sensor && (pref == "auto" || pref == "rapl")) p.sensor = try_rapl(p.notes);
    return p;
}

// ================================================================ hardware details
bool read_smbios(std::vector<std::uint8_t>& table, std::string* note) {
    std::ifstream f("/sys/firmware/dmi/tables/DMI", std::ios::binary);
    if (!f) {
        if (note)
            *note = fs::exists("/sys/firmware/dmi/tables/DMI")
                        ? "memory modules need root on Linux: run 'sudo tenbin hwinfo' to see them"
                        : "no SMBIOS table (virtual machine or non-PC hardware)";
        return false;
    }
    table.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return !table.empty();
}

json::Value dmi_fallback() {
    const fs::path dmi = "/sys/class/dmi/id";
    json::Value o = json::Value::object();
    json::Value bios = json::Value::object(), sys = json::Value::object(), board = json::Value::object();
    bios["vendor"] = str_or_null(read_line(dmi / "bios_vendor"));
    bios["version"] = str_or_null(read_line(dmi / "bios_version"));
    bios["date"] = str_or_null(read_line(dmi / "bios_date"));
    sys["vendor"] = str_or_null(read_line(dmi / "sys_vendor"));
    sys["product"] = str_or_null(read_line(dmi / "product_name"));
    sys["version"] = str_or_null(read_line(dmi / "product_version"));
    board["vendor"] = str_or_null(read_line(dmi / "board_vendor"));
    board["name"] = str_or_null(read_line(dmi / "board_name"));
    board["version"] = str_or_null(read_line(dmi / "board_version"));
    o["bios"] = bios;
    o["system"] = sys;
    o["board"] = board;
    return o;
}

json::Value cpu_caches() {
    json::Value out = json::Value::array();
    const unsigned logical = std::max(1u, static_cast<unsigned>(sysconf(_SC_NPROCESSORS_ONLN)));
    std::error_code ec;
    std::vector<fs::path> dirs;
    for (const auto& e : fs::directory_iterator("/sys/devices/system/cpu/cpu0/cache", ec))
        if (e.path().filename().string().rfind("index", 0) == 0) dirs.push_back(e.path());
    std::sort(dirs.begin(), dirs.end());
    for (const auto& d : dirs) {
        auto level = read_number(d / "level");
        auto type = read_line(d / "type");
        auto size = read_line(d / "size");   // e.g. "32K", "16384K"
        if (!level || !type || !size || size->empty()) continue;
        double kb = std::strtod(size->c_str(), nullptr);
        if (size->back() == 'M') kb *= 1024;
        // How many CPUs share one instance -> number of instances.
        unsigned sharing = 1;
        if (auto list = read_line(d / "shared_cpu_list")) {
            sharing = 0;
            std::stringstream ss(*list);
            std::string part;
            while (std::getline(ss, part, ',')) {
                auto dash = part.find('-');
                if (dash == std::string::npos) sharing += 1;
                else sharing += static_cast<unsigned>(std::stoul(part.substr(dash + 1)) - std::stoul(part.substr(0, dash)) + 1);
            }
            sharing = std::max(1u, sharing);
        }
        json::Value c = json::Value::object();
        c["level"] = *level;
        c["type"] = *type == "Data" ? "data" : *type == "Instruction" ? "instruction" : "unified";
        c["size_kb"] = kb;
        c["count"] = std::max(1u, logical / sharing);
        out.push_back(c);
    }
    return out;
}

std::optional<double> cpu_max_mhz() {
    if (auto khz = read_number("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq")) return *khz / 1000.0;
    return std::nullopt;
}

std::optional<std::string> cpu_microcode() {
    if (auto t = read_text("/proc/cpuinfo")) {
        std::istringstream in(*t);
        std::string line;
        while (std::getline(in, line))
            if (line.rfind("microcode", 0) == 0) {
                auto c = line.find(':');
                if (c != std::string::npos) return trim(line.substr(c + 1));
            }
    }
    return std::nullopt;
}

namespace {
// Names from the pci.ids database shipped by most distributions (hwdata / pciutils).
std::string pci_name(const std::string& vendor, const std::string& device) {
    for (const char* path : {"/usr/share/hwdata/pci.ids", "/usr/share/misc/pci.ids", "/usr/share/pci.ids"}) {
        std::ifstream f(path);
        if (!f) continue;
        std::string line, vname;
        bool in_vendor = false;
        while (std::getline(f, line)) {
            if (line.empty() || line[0] == '#') continue;
            if (line[0] != '\t') {
                if (in_vendor) break;
                if (line.rfind(vendor, 0) == 0) {
                    in_vendor = true;
                    vname = trim(line.substr(vendor.size()));
                }
            } else if (in_vendor && line.size() > 1 && line[1] != '\t' && line.compare(1, device.size(), device) == 0) {
                return vname + " " + trim(line.substr(1 + device.size()));
            }
        }
        if (in_vendor) return vname + " device " + device;
    }
    return {};
}
}  // namespace

json::Value gpu_list() {
    json::Value out = json::Value::array();
    std::error_code ec;
    std::set<std::string> seen;
    for (const auto& e : fs::directory_iterator("/sys/class/drm", ec)) {
        const auto name = e.path().filename().string();
        if (name.rfind("card", 0) != 0 || name.find('-') != std::string::npos) continue;
        const auto dev = e.path() / "device";
        auto vendor = read_line(dev / "vendor");
        auto device = read_line(dev / "device");
        if (!vendor || !device) continue;
        std::string v = vendor->substr(vendor->rfind('x') + 1), d = device->substr(device->rfind('x') + 1);
        if (!seen.insert(v + ":" + d + ":" + fs::canonical(dev, ec).string()).second) continue;
        std::string driver;
        if (auto ue = read_text(dev / "uevent")) {
            auto pos = ue->find("DRIVER=");
            if (pos != std::string::npos) driver = ue->substr(pos + 7, ue->find('\n', pos) - pos - 7);
        }
        json::Value g = json::Value::object();
        std::string nm = pci_name(v, d);
        g["name"] = nm.empty() ? json::Value("PCI " + v + ":" + d) : json::Value(nm);
        g["vendor_id"] = v;
        g["device_id"] = d;
        g["driver"] = driver.empty() ? json::Value() : json::Value(driver);
        out.push_back(g);
    }
    return out;
}

json::Value storage_list() {
    json::Value out = json::Value::array();
    std::error_code ec;
    for (const auto& e : fs::directory_iterator("/sys/block", ec)) {
        const auto name = e.path().filename().string();
        for (const char* skip : {"loop", "ram", "zram", "dm-", "sr", "md", "nbd"})
            if (name.rfind(skip, 0) == 0) goto next;
        {
            auto sectors = read_number(e.path() / "size");
            if (!sectors || *sectors <= 0) continue;
            auto model = read_line(e.path() / "device/model");
            const bool rot = read_number(e.path() / "queue/rotational").value_or(0) > 0;
            const bool nvme = name.rfind("nvme", 0) == 0;
            const bool removable = read_number(e.path() / "removable").value_or(0) > 0;
            json::Value s = json::Value::object();
            s["model"] = model ? json::Value(*model) : json::Value(name);
            s["size_bytes"] = *sectors * 512.0;
            s["kind"] = nvme ? "nvme-ssd" : rot ? "hdd" : "ssd";
            s["bus"] = nvme ? "NVMe" : removable ? "removable" : "SATA/other";
            out.push_back(s);
        }
    next:;
    }
    return out;
}

// ================================================================ process / io
std::string self_exe_path() {
    std::error_code ec;
    auto p = fs::read_symlink("/proc/self/exe", ec);
    return ec ? std::string() : p.string();
}

bool spawn_and_wait(const std::string& exe, const std::vector<std::string>& args) {
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>(exe.c_str()));
    for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    pid_t pid = 0;
    if (posix_spawn(&pid, exe.c_str(), nullptr, nullptr, argv.data(), environ) != 0) return false;
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return false;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

bool flush_to_disk(std::FILE* f) {
    if (std::fflush(f) != 0) return false;
    return fsync(fileno(f)) == 0;
}

void prepare_console() {}

KeepAwake::KeepAwake() {
    // Blocks sleep and idle actions (dimming, locking, screen off where the
    // desktop honours logind idle inhibitors) until this object is destroyed.
    std::vector<std::string> args = {"systemd-inhibit", "--what=sleep:idle", "--who=Tenbin",
                                     "--why=benchmark running", "--mode=block", "sleep", "infinity"};
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    pid_t pid = 0;
    if (posix_spawnp(&pid, "systemd-inhibit", &fa, nullptr, argv.data(), environ) == 0) {
        // If it exits at once (no logind), there is nothing to hold.
        usleep(100000);
        int status = 0;
        if (waitpid(pid, &status, WNOHANG) == 0) {
            handle_ = pid;
            active_ = true;
        }
    }
    posix_spawn_file_actions_destroy(&fa);
}

KeepAwake::~KeepAwake() {
    if (!active_) return;
    kill(static_cast<pid_t>(handle_), SIGTERM);
    int status = 0;
    waitpid(static_cast<pid_t>(handle_), &status, 0);
}

std::string home_dir() {
    if (const char* h = getenv_or_null("HOME")) return h;
    if (passwd* pw = getpwuid(getuid())) return pw->pw_dir;
    return ".";
}

std::string config_dir() {
    if (const char* x = getenv_or_null("XDG_CONFIG_HOME")) return (fs::path(x) / "tenbin").string();
    return (fs::path(home_dir()) / ".config" / "tenbin").string();
}

std::string data_dir() {
    if (const char* x = getenv_or_null("XDG_DATA_HOME")) return (fs::path(x) / "tenbin").string();
    return (fs::path(home_dir()) / ".local" / "share" / "tenbin").string();
}

namespace {
int spawn_path(const std::string& program, const std::vector<std::string>& args, int out_fd) {
    std::vector<std::string> all{program};
    all.insert(all.end(), args.begin(), args.end());
    std::vector<char*> argv;
    for (auto& a : all) argv.push_back(a.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    if (out_fd >= 0) posix_spawn_file_actions_adddup2(&fa, out_fd, 1);
    pid_t pid = 0;
    const int rc = posix_spawnp(&pid, program.c_str(), &fa, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    if (rc != 0) return -1;
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
}  // namespace

int run_command(const std::string& program, const std::vector<std::string>& args) {
    return spawn_path(program, args, -1);
}

int run_capture(const std::string& program, const std::vector<std::string>& args, std::string& out) {
    int fds[2];
    if (pipe(fds) != 0) return -1;
    out.clear();
    std::thread reader([&] {
        char buf[4096];
        ssize_t n;
        while ((n = read(fds[0], buf, sizeof buf)) > 0) out.append(buf, static_cast<std::size_t>(n));
    });
    const int rc = spawn_path(program, args, fds[1]);
    close(fds[1]);
    reader.join();
    close(fds[0]);
    return rc;
}

void* os_alloc(std::size_t bytes) {
    void* p = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return p == MAP_FAILED ? nullptr : p;
}

void os_free(void* p, std::size_t bytes) {
    if (p) munmap(p, bytes);
}

std::string default_work_dir() {
    fs::path base;
    if (const char* x = getenv_or_null("XDG_CACHE_HOME")) base = x;
    else if (const char* h = getenv_or_null("HOME")) base = fs::path(h) / ".cache";
    else base = ".";
    return (base / "tenbin").string();
}

std::string filesystem_type(const std::string& path) {
    struct statfs sf{};
    if (statfs(path.c_str(), &sf) != 0) return "unknown";
    switch (static_cast<unsigned long>(sf.f_type)) {
        case 0xEF53UL: return "ext4";
        case 0x9123683EUL: return "btrfs";
        case 0x58465342UL: return "xfs";
        case 0x01021994UL: return "tmpfs";
        case 0x2FC12FC1UL: return "zfs";
        case 0xF2F52010UL: return "f2fs";
        case 0x794C7630UL: return "overlayfs";
        case 0x5346544EUL: return "ntfs";
        case 0x4D44UL: return "vfat";
        case 0x2011BAB0UL: return "exfat";
        case 0x65735546UL: return "fuse";
        case 0xCA451A4EUL: return "bcachefs";
        default: {
            char buf[32];
            std::snprintf(buf, sizeof buf, "0x%lx", static_cast<unsigned long>(sf.f_type));
            return buf;
        }
    }
}

}  // namespace tenbin::platform

// Windows 10 / 11 implementation. Uses only documented Win32 APIs that work
// without administrator rights.
// SPDX-License-Identifier: MIT
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// windows.h must come first
#include <winioctl.h>
#include <batclass.h>
#include <io.h>
#include <intrin.h>
#include <powrprof.h>
#include <powerbase.h>
#include <setupapi.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <thread>
#include <tuple>
#include <cwchar>
#include <vector>

#include "platform.hpp"

#pragma comment(lib, "powrprof.lib")
#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "advapi32.lib")

namespace tenbin::platform {
namespace {

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::optional<std::string> reg_string(HKEY root, const wchar_t* key, const wchar_t* name) {
    DWORD size = 0;
    if (RegGetValueW(root, key, name, RRF_RT_REG_SZ, nullptr, nullptr, &size) != ERROR_SUCCESS || size == 0)
        return std::nullopt;
    std::wstring buf(size / sizeof(wchar_t), L'\0');
    if (RegGetValueW(root, key, name, RRF_RT_REG_SZ, nullptr, buf.data(), &size) != ERROR_SUCCESS)
        return std::nullopt;
    buf.resize(wcsnlen(buf.c_str(), buf.size()));
    return trim(narrow(buf));
}

std::optional<DWORD> reg_dword(HKEY root, const wchar_t* key, const wchar_t* name) {
    DWORD v = 0, size = sizeof v;
    if (RegGetValueW(root, key, name, RRF_RT_REG_DWORD, nullptr, &v, &size) != ERROR_SUCCESS) return std::nullopt;
    return v;
}

json::Value str_or_null(const std::optional<std::string>& s) {
    if (s && !s->empty()) return json::Value(*s);
    return json::Value();
}

std::string guid_string(const GUID& g) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                  static_cast<unsigned long>(g.Data1), g.Data2, g.Data3, g.Data4[0], g.Data4[1], g.Data4[2],
                  g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
    return buf;
}

std::string cpuid_vendor() {
    int info[4] = {};
    __cpuid(info, 0);
    char v[13] = {};
    std::memcpy(v + 0, &info[1], 4);
    std::memcpy(v + 4, &info[3], 4);
    std::memcpy(v + 8, &info[2], 4);
    return v;
}

const wchar_t* kCurrentVersion = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
const wchar_t* kBios = L"HARDWARE\\DESCRIPTION\\System\\BIOS";

}  // namespace

// ================================================================ static info
json::Value os_info() {
    json::Value o = json::Value::object();
    o["family"] = "windows";

    RTL_OSVERSIONINFOEXW vi{};
    vi.dwOSVersionInfoSize = sizeof vi;
    using RtlGetVersionFn = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
    if (auto fn = reinterpret_cast<RtlGetVersionFn>(
            reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"))))
        fn(reinterpret_cast<PRTL_OSVERSIONINFOW>(&vi));
    const DWORD build = vi.dwBuildNumber;
    const auto ubr = reg_dword(HKEY_LOCAL_MACHINE, kCurrentVersion, L"UBR");
    const auto display = reg_string(HKEY_LOCAL_MACHINE, kCurrentVersion, L"DisplayVersion");
    const auto edition = reg_string(HKEY_LOCAL_MACHINE, kCurrentVersion, L"EditionID");

    // ProductName still says "Windows 10" on Windows 11, so use the build number.
    std::string name = build >= 22000 ? "Windows 11" : "Windows 10";
    if (vi.wProductType != VER_NT_WORKSTATION)
        name = reg_string(HKEY_LOCAL_MACHINE, kCurrentVersion, L"ProductName").value_or("Windows Server");
    o["name"] = name;
    o["pretty_name"] = name + (edition ? " " + *edition : "") + (display ? " " + *display : "");
    o["id"] = "windows";
    o["id_like"] = json::Value();
    o["version"] = str_or_null(display);
    o["variant"] = str_or_null(edition);
    const std::string build_str = std::to_string(build) + "." + std::to_string(ubr.value_or(0));
    o["build"] = build_str;
    o["kernel"] = std::to_string(vi.dwMajorVersion) + "." + std::to_string(vi.dwMinorVersion) + "." + build_str;
    o["kernel_version"] = json::Value();
#if defined(_M_ARM64)
    o["arch"] = "arm64";
#else
    o["arch"] = "x86_64";
#endif
    o["desktop"] = "explorer";
    o["session_type"] = json::Value();
    o["details"] = json::Value::object();
    o["update_marker"] = fnv1a_hex(build_str + "|" + display.value_or(""));
    return o;
}

json::Value hardware_info() {
    json::Value hw = json::Value::object();
    json::Value cpu = json::Value::object();
    std::string model = cpuid_brand();
    if (model.empty())
        model = reg_string(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                           L"ProcessorNameString")
                    .value_or("");
    const int logical = static_cast<int>(GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    int physical = 0;
    DWORD len = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &len);
    if (len) {
        std::vector<char> buf(len);
        auto* p = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data());
        if (GetLogicalProcessorInformationEx(RelationProcessorCore, p, &len)) {
            for (DWORD off = 0; off < len;) {
                auto* e = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data() + off);
                ++physical;
                off += e->Size;
            }
        }
    }
    cpu["model"] = model.empty() ? json::Value() : json::Value(model);
    cpu["vendor"] = cpuid_vendor();
    cpu["logical_cores"] = logical;
    cpu["physical_cores"] = physical ? json::Value(physical) : json::Value();
    hw["cpu"] = cpu;

    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof ms;
    if (GlobalMemoryStatusEx(&ms)) hw["memory_bytes"] = static_cast<unsigned long long>(ms.ullTotalPhys);

    hw["system_vendor"] = str_or_null(reg_string(HKEY_LOCAL_MACHINE, kBios, L"SystemManufacturer"));
    hw["product_name"] = str_or_null(reg_string(HKEY_LOCAL_MACHINE, kBios, L"SystemProductName"));
    hw["board_vendor"] = str_or_null(reg_string(HKEY_LOCAL_MACHINE, kBios, L"BaseBoardManufacturer"));
    hw["board_name"] = str_or_null(reg_string(HKEY_LOCAL_MACHINE, kBios, L"BaseBoardProduct"));
    hw["bios_version"] = str_or_null(reg_string(HKEY_LOCAL_MACHINE, kBios, L"BIOSVersion"));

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
    SYSTEM_POWER_STATUS s{};
    std::string source = "unknown";
    bool has_battery = false;
    if (GetSystemPowerStatus(&s)) {
        has_battery = (s.BatteryFlag & 128) == 0 && s.BatteryFlag != 255;
        if (s.ACLineStatus == 1) source = "ac";
        else if (s.ACLineStatus == 0) source = "battery";
        if (has_battery && s.BatteryLifePercent <= 100) o["battery_percent"] = static_cast<int>(s.BatteryLifePercent);
    }
    o["source"] = source;
    o["has_battery"] = has_battery;
    if (!o.find("battery_percent")) o["battery_percent"] = json::Value();
    return o;
}

json::Value power_mode() {
    json::Value o = json::Value::object();
    json::Value d = json::Value::object();
    std::string name = "unknown";

    GUID* scheme = nullptr;
    if (PowerGetActiveScheme(nullptr, &scheme) == ERROR_SUCCESS && scheme) {
        const std::string g = guid_string(*scheme);
        d["scheme_guid"] = g;
        DWORD size = 0;
        PowerReadFriendlyName(nullptr, scheme, nullptr, nullptr, nullptr, &size);
        if (size) {
            std::vector<UCHAR> buf(size);
            if (PowerReadFriendlyName(nullptr, scheme, nullptr, nullptr, buf.data(), &size) == ERROR_SUCCESS)
                d["scheme_name"] = narrow(reinterpret_cast<wchar_t*>(buf.data()));
        }
        if (g == "a1841308-3541-4fab-bc81-f71556f20b4a") name = "power-saver";
        else if (g == "381b4222-f694-41f0-9685-ff5bb260df2e") name = "balanced";
        else if (g == "8c5e7fda-e8bf-4a96-9a85-a6e23a8c635c") name = "performance";
        else if (g == "e9a42b02-d5df-448d-aa00-03f14749eb61") name = "performance";  // Ultimate
        LocalFree(scheme);
    }

    // Windows 10 1709+ / 11 "Power mode" slider (overlay on top of the plan).
    using OverlayFn = DWORD(WINAPI*)(GUID*);
    if (HMODULE m = LoadLibraryW(L"powrprof.dll")) {
        if (auto fn = reinterpret_cast<OverlayFn>(
                reinterpret_cast<void*>(GetProcAddress(m, "PowerGetEffectiveOverlayScheme")))) {
            GUID ov{};
            if (fn(&ov) == ERROR_SUCCESS) {
                const std::string g = guid_string(ov);
                d["overlay_guid"] = g;
                if (name == "balanced" || name == "unknown") {
                    if (g == "961cc777-2547-4f9d-8174-7d86181b8a7a") name = "power-saver";
                    else if (g == "ded574b5-45a0-4f42-8737-46345c09c238") name = "performance";
                    else if (g == "00000000-0000-0000-0000-000000000000") name = "balanced";
                }
            }
        }
        FreeLibrary(m);
    }
    o["name"] = name;
    o["details"] = d;
    return o;
}

// ================================================================ sensors
std::optional<CpuTimes> read_cpu_times() {
    FILETIME idle, kernel, user;
    if (!GetSystemTimes(&idle, &kernel, &user)) return std::nullopt;
    auto u64 = [](const FILETIME& f) {
        return (static_cast<std::uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime;
    };
    const std::uint64_t total = u64(kernel) + u64(user);  // kernel includes idle
    return CpuTimes{total - u64(idle), total};
}

namespace {
struct ProcessorPowerInformation {  // PROCESSOR_POWER_INFORMATION (not in SDK headers)
    ULONG Number, MaxMhz, CurrentMhz, MhzLimit, MaxIdleState, CurrentIdleState;
};
}  // namespace

std::optional<double> cpu_freq_mhz() {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    std::vector<ProcessorPowerInformation> ppi(si.dwNumberOfProcessors);
    const auto bytes = static_cast<ULONG>(ppi.size() * sizeof(ProcessorPowerInformation));
    if (CallNtPowerInformation(ProcessorInformation, nullptr, 0, ppi.data(), bytes) != 0) return std::nullopt;
    double sum = 0;
    for (const auto& p : ppi) sum += p.CurrentMhz;
    return ppi.empty() ? std::nullopt : std::optional<double>(sum / static_cast<double>(ppi.size()));
}

std::string cpu_freq_source() { return "CallNtPowerInformation (approximate, often capped at base clock)"; }

// Package temperature needs a kernel driver on Windows; not available in Phase 1.
std::optional<double> cpu_temp_c() { return std::nullopt; }
std::string cpu_temp_source() { return ""; }

// ================================================================ power sensors
namespace {

// GUID_DEVCLASS_BATTERY
const GUID kBatteryClass = {0x72631e54, 0x78A4, 0x11d0, {0xbc, 0xf7, 0x00, 0xaa, 0x00, 0xb7, 0xb3, 0x2a}};

class BatterySensor final : public PowerSensor {
public:
    BatterySensor(HANDLE h, ULONG tag) : h_(h), tag_(tag) {}
    ~BatterySensor() override { CloseHandle(h_); }
    std::string method() const override { return "battery"; }
    std::string scope() const override { return "system-battery"; }
    bool cumulative() const override { return false; }
    std::optional<double> read_power_w() override {
        BATTERY_WAIT_STATUS ws{};
        ws.BatteryTag = tag_;
        BATTERY_STATUS bs{};
        DWORD out = 0;
        if (!DeviceIoControl(h_, IOCTL_BATTERY_QUERY_STATUS, &ws, sizeof ws, &bs, sizeof bs, &out, nullptr))
            return std::nullopt;
        if (!(bs.PowerState & BATTERY_DISCHARGING)) return std::nullopt;
        if (static_cast<ULONG>(bs.Rate) == BATTERY_UNKNOWN_RATE || bs.Rate == 0) return std::nullopt;
        return std::fabs(static_cast<double>(bs.Rate)) / 1000.0;  // mW -> W
    }

private:
    HANDLE h_;
    ULONG tag_;
};

std::unique_ptr<PowerSensor> try_battery(std::vector<std::string>& notes) {
    HDEVINFO dev = SetupDiGetClassDevsW(&kBatteryClass, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (dev == INVALID_HANDLE_VALUE) {
        notes.push_back("no battery device class");
        return nullptr;
    }
    std::unique_ptr<PowerSensor> result;
    for (DWORD i = 0; i < 4 && !result; ++i) {
        SP_DEVICE_INTERFACE_DATA did{};
        did.cbSize = sizeof did;
        if (!SetupDiEnumDeviceInterfaces(dev, nullptr, &kBatteryClass, i, &did)) break;
        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailW(dev, &did, nullptr, 0, &need, nullptr);
        if (!need) continue;
        std::vector<char> buf(need);
        auto* detail = reinterpret_cast<PSP_DEVICE_INTERFACE_DETAIL_DATA_W>(buf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(dev, &did, detail, need, &need, nullptr)) continue;
        HANDLE h = CreateFileW(detail->DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        DWORD wait = 0, out = 0;
        ULONG tag = 0;
        if (!DeviceIoControl(h, IOCTL_BATTERY_QUERY_TAG, &wait, sizeof wait, &tag, sizeof tag, &out, nullptr) ||
            tag == 0) {
            CloseHandle(h);
            continue;
        }
        auto s = std::make_unique<BatterySensor>(h, tag);
        if (!s->read_power_w()) {
            notes.push_back("battery is not discharging (unplug AC to measure whole-system power)");
            continue;  // destructor closes the handle
        }
        notes.push_back("using battery discharge rate (whole system)");
        result = std::move(s);
    }
    SetupDiDestroyDeviceInfoList(dev);
    if (!result && notes.empty()) notes.push_back("no system battery");
    return result;
}

}  // namespace

SensorProbe open_power_sensor(const std::string& pref) {
    SensorProbe p;
    if (pref == "none") {
        p.notes.push_back("power sensor disabled by --power-sensor none");
        return p;
    }
    if (pref == "auto" || pref == "battery") p.sensor = try_battery(p.notes);
    if (!p.sensor && pref == "rapl")
        p.notes.push_back("RAPL needs a kernel driver on Windows; not supported in this version");
    return p;
}

// ================================================================ hardware details
bool read_smbios(std::vector<std::uint8_t>& table, std::string* note) {
    const DWORD sig = 0x52534D42;  // 'RSMB'
    const UINT size = GetSystemFirmwareTable(sig, 0, nullptr, 0);
    if (size <= 8) {
        if (note) *note = "Windows did not return an SMBIOS table";
        return false;
    }
    std::vector<std::uint8_t> raw(size);
    if (GetSystemFirmwareTable(sig, 0, raw.data(), size) != size) {
        if (note) *note = "reading the SMBIOS table failed";
        return false;
    }
    // RawSMBIOSData: 4 version bytes, DWORD length, then the structures.
    DWORD len = 0;
    std::memcpy(&len, raw.data() + 4, sizeof len);
    if (len > size - 8) len = size - 8;
    table.assign(raw.begin() + 8, raw.begin() + 8 + len);
    return true;
}

json::Value dmi_fallback() { return json::Value(); }

json::Value cpu_caches() {
    json::Value out = json::Value::array();
    DWORD len = 0;
    GetLogicalProcessorInformationEx(RelationCache, nullptr, &len);
    if (!len) return out;
    std::vector<char> buf(len);
    if (!GetLogicalProcessorInformationEx(RelationCache,
                                          reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data()), &len))
        return out;
    struct Key {
        int level, type;
        double kb;
        bool operator<(const Key& o) const {
            return std::tie(level, type, kb) < std::tie(o.level, o.type, o.kb);
        }
    };
    std::map<Key, int> counts;
    for (DWORD off = 0; off < len;) {
        auto* e = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data() + off);
        const auto& c = e->Cache;
        if (c.Type != CacheTrace) counts[{c.Level, static_cast<int>(c.Type), c.CacheSize / 1024.0}]++;
        off += e->Size;
    }
    // Order: L1 data, L1 instruction, L2, L3.
    std::vector<std::pair<Key, int>> v(counts.begin(), counts.end());
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) {
        auto rank = [](int t) { return t == CacheData ? 0 : t == CacheInstruction ? 1 : 2; };
        return std::make_pair(a.first.level, rank(a.first.type)) < std::make_pair(b.first.level, rank(b.first.type));
    });
    for (const auto& [k, n] : v) {
        json::Value c = json::Value::object();
        c["level"] = k.level;
        c["type"] = k.type == CacheData ? "data" : k.type == CacheInstruction ? "instruction" : "unified";
        c["size_kb"] = k.kb;
        c["count"] = n;
        out.push_back(c);
    }
    return out;
}

std::optional<double> cpu_max_mhz() {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    std::vector<ProcessorPowerInformation> ppi(si.dwNumberOfProcessors);
    const auto bytes = static_cast<ULONG>(ppi.size() * sizeof(ProcessorPowerInformation));
    if (ppi.empty() || CallNtPowerInformation(ProcessorInformation, nullptr, 0, ppi.data(), bytes) != 0)
        return std::nullopt;
    return static_cast<double>(ppi[0].MaxMhz);
}

std::optional<std::string> cpu_microcode() {
    std::uint8_t rev[8] = {};
    DWORD size = sizeof rev;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"Update Revision",
                     RRF_RT_REG_BINARY, nullptr, rev, &size) != ERROR_SUCCESS || size < 8)
        return std::nullopt;
    std::uint32_t hi = 0;
    std::memcpy(&hi, rev + 4, 4);
    char buf[16];
    std::snprintf(buf, sizeof buf, "0x%x", hi);
    return std::string(buf);
}

json::Value gpu_list() {
    json::Value out = json::Value::array();
    std::vector<std::wstring> seen;
    DISPLAY_DEVICEW dd{};
    dd.cb = sizeof dd;
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &dd, 0); ++i, dd.cb = sizeof dd) {
        std::wstring nm = dd.DeviceString;
        if (nm.empty() || std::find(seen.begin(), seen.end(), nm) != seen.end()) continue;
        seen.push_back(nm);
        std::string id = narrow(dd.DeviceID), v, d;
        if (auto p = id.find("VEN_"); p != std::string::npos) v = id.substr(p + 4, 4);
        if (auto p = id.find("DEV_"); p != std::string::npos) d = id.substr(p + 4, 4);
        for (auto* s : {&v, &d})
            for (auto& ch : *s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        json::Value g = json::Value::object();
        g["name"] = trim(narrow(nm));
        g["vendor_id"] = v.empty() ? json::Value() : json::Value(v);
        g["device_id"] = d.empty() ? json::Value() : json::Value(d);
        g["driver"] = json::Value();
        out.push_back(g);
    }
    return out;
}

json::Value storage_list() {
    json::Value out = json::Value::array();
    for (int n = 0; n < 16; ++n) {
        const std::wstring path = L"\\\\.\\PhysicalDrive" + std::to_wstring(n);
        HANDLE h = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        STORAGE_PROPERTY_QUERY q{};
        q.PropertyId = StorageDeviceProperty;
        q.QueryType = PropertyStandardQuery;
        std::vector<char> buf(4096);
        DWORD got = 0;
        json::Value s = json::Value::object();
        std::string bus = "other";
        if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof q, buf.data(), static_cast<DWORD>(buf.size()),
                            &got, nullptr) &&
            got >= sizeof(STORAGE_DEVICE_DESCRIPTOR)) {
            auto* desc = reinterpret_cast<STORAGE_DEVICE_DESCRIPTOR*>(buf.data());
            auto field = [&](DWORD off) {
                return off && off < got ? trim(std::string(buf.data() + off, strnlen(buf.data() + off, got - off)))
                                        : std::string();
            };
            std::string model = trim(field(desc->VendorIdOffset) + " " + field(desc->ProductIdOffset));
            s["model"] = model.empty() ? json::Value("PhysicalDrive" + std::to_string(n)) : json::Value(model);
            switch (desc->BusType) {
                case BusTypeNvme: bus = "NVMe"; break;
                case BusTypeSata: bus = "SATA"; break;
                case BusTypeUsb: bus = "USB"; break;
                case BusTypeSd: bus = "SD"; break;
                default: break;
            }
        } else {
            s["model"] = "PhysicalDrive" + std::to_string(n);
        }
        DISK_GEOMETRY_EX geo{};
        s["size_bytes"] = DeviceIoControl(h, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, nullptr, 0, &geo, sizeof geo, &got, nullptr)
                              ? json::Value(static_cast<double>(geo.DiskSize.QuadPart))
                              : json::Value();
        STORAGE_PROPERTY_QUERY sq{};
        sq.PropertyId = StorageDeviceSeekPenaltyProperty;
        sq.QueryType = PropertyStandardQuery;
        DEVICE_SEEK_PENALTY_DESCRIPTOR sp{};
        bool hdd = false;
        if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &sq, sizeof sq, &sp, sizeof sp, &got, nullptr))
            hdd = sp.IncursSeekPenalty != FALSE;
        s["kind"] = bus == "NVMe" ? "nvme-ssd" : hdd ? "hdd" : "ssd";
        s["bus"] = bus;
        CloseHandle(h);
        out.push_back(s);
    }
    return out;
}

KeepAwake::KeepAwake() {
    // No sleep and no display power-off while the run lasts.
    active_ = SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED) != 0;
}

KeepAwake::~KeepAwake() {
    if (active_) SetThreadExecutionState(ES_CONTINUOUS);
}

std::string home_dir() {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"USERPROFILE", buf, MAX_PATH);
    return n && n < MAX_PATH ? narrow(buf) : std::string(".");
}

namespace {
std::string env_dir(const wchar_t* var, const char* fallback_sub) {
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(var, buf, MAX_PATH);
    std::string base = n && n < MAX_PATH ? narrow(buf) : home_dir() + "\\" + fallback_sub;
    return base + "\\tenbin";
}

std::wstring quote_arg(const std::string& a) {
    // CommandLineToArgvW rules: quote, double backslashes before a quote.
    std::wstring w = widen(a), out = L"\"";
    std::size_t bs = 0;
    for (wchar_t c : w) {
        if (c == L'\\') {
            ++bs;
            continue;
        }
        if (c == L'"') out.append(bs * 2 + 1, L'\\');
        else out.append(bs, L'\\');
        bs = 0;
        out += c;
    }
    out.append(bs * 2, L'\\');
    return out + L"\"";
}

int spawn_path(const std::string& program, const std::vector<std::string>& args, HANDLE out_write) {
    std::wstring cmd = quote_arg(program);
    for (const auto& a : args) cmd += L" " + quote_arg(a);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    // A GUI process has no console: hide the child's window and capture its errors too.
    const bool no_console = GetConsoleWindow() == nullptr;
    if (out_write) {
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdOutput = out_write;
        si.hStdError = no_console ? out_write : GetStdHandle(STD_ERROR_HANDLE);
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    }
    PROCESS_INFORMATION pi{};
    // lpApplicationName = null: the program is searched on PATH (git.exe).
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, out_write ? TRUE : FALSE,
                        no_console ? CREATE_NO_WINDOW : 0, nullptr, nullptr, &si, &pi))
        return -1;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
}
}  // namespace

std::string config_dir() { return env_dir(L"APPDATA", "AppData\\Roaming"); }
std::string data_dir() { return env_dir(L"LOCALAPPDATA", "AppData\\Local"); }

int run_command(const std::string& program, const std::vector<std::string>& args) {
    return spawn_path(program, args, nullptr);
}

int run_capture(const std::string& program, const std::vector<std::string>& args, std::string& out) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return -1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    out.clear();
    std::thread reader([&] {
        char buf[4096];
        DWORD n = 0;
        while (ReadFile(rd, buf, sizeof buf, &n, nullptr) && n) out.append(buf, n);
    });
    const int rc = spawn_path(program, args, wr);
    CloseHandle(wr);
    reader.join();
    CloseHandle(rd);
    return rc;
}

// ================================================================ process / io
std::string self_exe_path() {
    std::wstring buf(32768, L'\0');
    DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    buf.resize(n);
    return narrow(buf);
}

bool spawn_and_wait(const std::string& exe, const std::vector<std::string>& args) {
    std::wstring cmd = L"\"" + widen(exe) + L"\"";
    for (const auto& a : args) cmd += L" \"" + widen(a) + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

bool flush_to_disk(std::FILE* f) {
    if (std::fflush(f) != 0) return false;
    return _commit(_fileno(f)) == 0;
}

void prepare_console() {
    SetConsoleOutputCP(CP_UTF8);
}

void* os_alloc(std::size_t bytes) {
    return VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
}

void os_free(void* p, std::size_t) {
    if (p) VirtualFree(p, 0, MEM_RELEASE);
}

std::string default_work_dir() {
    return temp_dir() + "\\tenbin";
}

std::string filesystem_type(const std::string& path) {
    std::wstring w = widen(path);
    wchar_t root[MAX_PATH] = {};
    if (!GetVolumePathNameW(w.c_str(), root, MAX_PATH)) return "unknown";
    wchar_t fsname[MAX_PATH + 1] = {};
    if (!GetVolumeInformationW(root, nullptr, 0, nullptr, nullptr, nullptr, fsname, MAX_PATH + 1)) return "unknown";
    return narrow(fsname);
}

}  // namespace tenbin::platform

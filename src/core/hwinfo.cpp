// CPU-Z style hardware report: CPUID decoding, SMBIOS parsing and assembly of
// the per-OS pieces. Serial numbers and asset tags are deliberately skipped.
// SPDX-License-Identifier: MIT
#include <cstring>
#include <map>
#include <thread>

#include "platform.hpp"

#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86)
#define TENBIN_X86 1
#if defined(_MSC_VER)
#include <intrin.h>
#else
#include <cpuid.h>
#endif
#endif

namespace tenbin::platform {
namespace {

// ------------------------------------------------------------------ CPUID
#ifdef TENBIN_X86
void cpuid(unsigned leaf, unsigned sub, unsigned r[4]) {
#if defined(_MSC_VER)
    int info[4];
    __cpuidex(info, static_cast<int>(leaf), static_cast<int>(sub));
    for (int i = 0; i < 4; ++i) r[i] = static_cast<unsigned>(info[i]);
#else
    __cpuid_count(leaf, sub, r[0], r[1], r[2], r[3]);
#endif
}
#endif

json::Value cpuid_info() {
    json::Value o = json::Value::object();
#ifdef TENBIN_X86
    unsigned r[4];
    cpuid(0, 0, r);
    const unsigned max_leaf = r[0];
    char vendor[13] = {};
    std::memcpy(vendor + 0, &r[1], 4);
    std::memcpy(vendor + 4, &r[3], 4);
    std::memcpy(vendor + 8, &r[2], 4);
    o["vendor"] = std::string(vendor);

    cpuid(1, 0, r);
    const unsigned eax = r[0], ecx1 = r[2], edx1 = r[3];
    const unsigned base_family = (eax >> 8) & 0xF, ext_family = (eax >> 20) & 0xFF;
    const unsigned base_model = (eax >> 4) & 0xF, ext_model = (eax >> 16) & 0xF;
    const unsigned family = base_family == 0xF ? base_family + ext_family : base_family;
    const unsigned model = (base_family == 0x6 || base_family == 0xF) ? (ext_model << 4) | base_model : base_model;
    o["family"] = family;
    o["model_id"] = model;
    o["stepping"] = eax & 0xF;
    char sig[16];
    std::snprintf(sig, sizeof sig, "%X.%X.%X", family, model, eax & 0xF);
    o["signature"] = std::string(sig);

    unsigned ebx7 = 0, ecx7 = 0;
    if (max_leaf >= 7) {
        cpuid(7, 0, r);
        ebx7 = r[1];
        ecx7 = r[2];
    }
    cpuid(0x80000000, 0, r);
    unsigned ecx_ext = 0;
    if (r[0] >= 0x80000001) {
        cpuid(0x80000001, 0, r);
        ecx_ext = r[2];
    }
    auto bit = [](unsigned v, int b) { return ((v >> b) & 1u) != 0; };
    struct F { const char* name; bool on; };
    const F flags[] = {
        {"SSE", bit(edx1, 25)},     {"SSE2", bit(edx1, 26)},     {"SSE3", bit(ecx1, 0)},
        {"SSSE3", bit(ecx1, 9)},    {"SSE4.1", bit(ecx1, 19)},   {"SSE4.2", bit(ecx1, 20)},
        {"SSE4A", bit(ecx_ext, 6)}, {"AES", bit(ecx1, 25)},      {"AVX", bit(ecx1, 28)},
        {"FMA3", bit(ecx1, 12)},    {"F16C", bit(ecx1, 29)},     {"AVX2", bit(ebx7, 5)},
        {"BMI1", bit(ebx7, 3)},     {"BMI2", bit(ebx7, 8)},      {"SHA", bit(ebx7, 29)},
        {"VAES", bit(ecx7, 9)},     {"AVX-512F", bit(ebx7, 16)}, {"AVX-512DQ", bit(ebx7, 17)},
        {"AVX-512CD", bit(ebx7, 28)}, {"AVX-512BW", bit(ebx7, 30)}, {"AVX-512VL", bit(ebx7, 31)},
    };
    json::Value list = json::Value::array();
    for (const auto& f : flags)
        if (f.on) list.push_back(f.name);
    o["features"] = list;
    // x86-64 micro-architecture level (psABI), the quick summary CPU-Z users look for.
    const bool v2 = bit(ecx1, 0) && bit(ecx1, 9) && bit(ecx1, 19) && bit(ecx1, 20) && bit(ecx1, 23);
    const bool v3 = v2 && bit(ecx1, 28) && bit(ecx1, 12) && bit(ebx7, 5) && bit(ebx7, 3) && bit(ebx7, 8) &&
                    bit(ecx1, 29);
    const bool v4 = v3 && bit(ebx7, 16) && bit(ebx7, 17) && bit(ebx7, 28) && bit(ebx7, 30) && bit(ebx7, 31);
    o["isa_level"] = v4 ? "x86-64-v4" : v3 ? "x86-64-v3" : v2 ? "x86-64-v2" : "x86-64";
#endif
    return o;
}

// ------------------------------------------------------------------ SMBIOS
struct Smbios {
    json::Value bios, system, board, processor;
    json::Value modules = json::Value::array();
    int slots = 0;
};

std::string sm_string(const std::uint8_t* s, std::size_t len, const std::uint8_t* end, std::uint8_t index) {
    if (index == 0) return {};
    const char* p = reinterpret_cast<const char*>(s + len);
    for (std::uint8_t i = 1; reinterpret_cast<const std::uint8_t*>(p) < end && *p; ++i) {
        const std::size_t n = strnlen(p, static_cast<std::size_t>(end - reinterpret_cast<const std::uint8_t*>(p)));
        if (i == index) return trim(std::string(p, n));
        p += n + 1;
    }
    return {};
}

json::Value str_or_null(const std::string& s) {
    // Firmware often fills unused fields with placeholders.
    static const char* junk[] = {"To Be Filled By O.E.M.", "To be filled by O.E.M.", "Default string",
                                 "Not Specified", "Unknown", "None", "System Product Name", "System manufacturer",
                                 "Undefined", "NO DIMM", "Not Available"};
    for (const char* j : junk)
        if (s == j) return json::Value();
    return s.empty() ? json::Value() : json::Value(s);
}

const char* memory_type(std::uint8_t t) {
    switch (t) {
        case 0x12: return "DDR";
        case 0x13: return "DDR2";
        case 0x18: return "DDR3";
        case 0x1A: return "DDR4";
        case 0x1B: return "LPDDR";
        case 0x1C: return "LPDDR2";
        case 0x1D: return "LPDDR3";
        case 0x1E: return "LPDDR4";
        case 0x22: return "DDR5";
        case 0x23: return "LPDDR5";
        default: return nullptr;
    }
}

Smbios parse_smbios(const std::vector<std::uint8_t>& t) {
    Smbios out;
    const std::uint8_t* p = t.data();
    const std::uint8_t* end = t.data() + t.size();
    auto u8 = [](const std::uint8_t* s, std::size_t off) { return s[off]; };
    auto u16 = [](const std::uint8_t* s, std::size_t off) {
        return static_cast<unsigned>(s[off] | (s[off + 1] << 8));
    };
    auto u32 = [](const std::uint8_t* s, std::size_t off) {
        return static_cast<std::uint32_t>(s[off]) | (static_cast<std::uint32_t>(s[off + 1]) << 8) |
               (static_cast<std::uint32_t>(s[off + 2]) << 16) | (static_cast<std::uint32_t>(s[off + 3]) << 24);
    };
    while (p + 4 <= end) {
        const std::uint8_t type = p[0];
        const std::size_t len = p[1];
        if (len < 4 || p + len > end) break;
        auto str = [&](std::size_t off) { return off < len ? sm_string(p, len, end, p[off]) : std::string(); };
        switch (type) {
            case 0:
                out.bios = json::Value::object();
                out.bios["vendor"] = str_or_null(str(0x04));
                out.bios["version"] = str_or_null(str(0x05));
                out.bios["date"] = str_or_null(str(0x08));
                break;
            case 1:
                out.system = json::Value::object();
                out.system["vendor"] = str_or_null(str(0x04));
                out.system["product"] = str_or_null(str(0x05));
                out.system["version"] = str_or_null(str(0x06));
                break;
            case 2:
                if (!out.board.is_null()) break;
                out.board = json::Value::object();
                out.board["vendor"] = str_or_null(str(0x04));
                out.board["name"] = str_or_null(str(0x05));
                out.board["version"] = str_or_null(str(0x06));
                break;
            case 4:
                if (!out.processor.is_null() || len < 0x1A) break;
                out.processor = json::Value::object();
                out.processor["socket"] = str_or_null(str(0x04));
                out.processor["bus_mhz"] = u16(p, 0x12) ? json::Value(u16(p, 0x12)) : json::Value();
                out.processor["max_mhz"] = u16(p, 0x14) ? json::Value(u16(p, 0x14)) : json::Value();
                out.processor["boot_mhz"] = u16(p, 0x16) ? json::Value(u16(p, 0x16)) : json::Value();
                break;
            case 17: {
                if (len < 0x15) break;
                ++out.slots;
                const unsigned size_field = u16(p, 0x0C);
                if (size_field == 0 || size_field == 0xFFFF) break;  // empty slot / unknown
                double size_mb = 0;
                if (size_field == 0x7FFF && len >= 0x20) size_mb = u32(p, 0x1C) & 0x7FFFFFFF;
                else if (size_field & 0x8000) size_mb = (size_field & 0x7FFF) / 1024.0;  // KB units
                else size_mb = size_field;
                json::Value m = json::Value::object();
                m["locator"] = str_or_null(str(0x10));
                m["bank"] = str_or_null(str(0x11));
                m["size_mb"] = size_mb;
                const char* mt = memory_type(u8(p, 0x12));
                m["type"] = mt ? json::Value(mt) : json::Value();
                unsigned speed = len >= 0x17 ? u16(p, 0x15) : 0;
                if (speed == 0xFFFF && len >= 0x58) speed = u32(p, 0x54);
                m["speed_mts"] = speed ? json::Value(speed) : json::Value();
                unsigned conf = len >= 0x22 ? u16(p, 0x20) : 0;
                if (conf == 0xFFFF && len >= 0x5C) conf = u32(p, 0x58);
                m["configured_mts"] = conf ? json::Value(conf) : json::Value();
                m["manufacturer"] = str_or_null(len > 0x17 ? str(0x17) : "");
                m["part_number"] = str_or_null(len > 0x1A ? str(0x1A) : "");
                out.modules.push_back(m);
                break;
            }
            default: break;
        }
        if (type == 127) break;
        // Skip the formatted area and the string set (ends with two zero bytes).
        const std::uint8_t* q = p + len;
        while (q + 1 < end && !(q[0] == 0 && q[1] == 0)) ++q;
        p = q + 2;
    }
    return out;
}

std::string gib(double bytes) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f GiB", bytes / 1073741824.0);
    return buf;
}

}  // namespace

json::Value smbios_to_json(const std::vector<std::uint8_t>& table) {
    Smbios s = parse_smbios(table);
    json::Value o = json::Value::object();
    o["bios"] = s.bios;
    o["system"] = s.system;
    o["board"] = s.board;
    o["processor"] = s.processor;
    o["modules"] = s.modules;
    o["slots"] = s.slots;
    return o;
}

json::Value hardware_details() {
    json::Value d = json::Value::object();

    // ---------------------------------------------------------- CPU
    json::Value cpu = cpuid_info();
    cpu["name"] = cpuid_brand().empty() ? json::Value() : json::Value(cpuid_brand());
    const json::Value hw = hardware_info();
    if (const auto* c = hw.find("cpu")) {
        if (cpu["name"].is_null() && c->find("model")) cpu["name"] = *c->find("model");
        if (!cpu.find("vendor") && c->find("vendor")) cpu["vendor"] = *c->find("vendor");
        cpu["cores"] = c->find("physical_cores") ? *c->find("physical_cores") : json::Value();
        cpu["threads"] = c->find("logical_cores") ? *c->find("logical_cores") : json::Value();
    }
    cpu["max_mhz"] = cpu_max_mhz();
    cpu["current_mhz"] = cpu_freq_mhz();
    cpu["microcode"] = cpu_microcode();
    cpu["caches"] = cpu_caches();

    // ---------------------------------------------------------- SMBIOS
    std::vector<std::uint8_t> table;
    std::string note;
    json::Value smb = json::Value::object();
    const bool have = read_smbios(table, &note) && !table.empty();
    smb["available"] = have;
    smb["note"] = note.empty() ? json::Value() : json::Value(note);
    d["smbios"] = smb;

    json::Value memory = json::Value::object();
    memory["total_bytes"] = hw.find("memory_bytes") ? *hw.find("memory_bytes") : json::Value();
    if (have) {
        Smbios s = parse_smbios(table);
        d["bios"] = s.bios;
        d["system"] = s.system;
        d["board"] = s.board;
        if (s.processor.is_object()) {
            cpu["socket"] = *s.processor.find("socket");
            if (cpu["max_mhz"].is_null()) cpu["max_mhz"] = *s.processor.find("max_mhz");
        }
        memory["modules"] = s.modules;
        memory["slots_total"] = s.slots ? json::Value(s.slots) : json::Value();
        memory["slots_used"] = static_cast<int>(s.modules.as_array().size());
    } else {
        json::Value fb = dmi_fallback();
        d["bios"] = fb.find("bios") ? *fb.find("bios") : json::Value();
        d["system"] = fb.find("system") ? *fb.find("system") : json::Value();
        d["board"] = fb.find("board") ? *fb.find("board") : json::Value();
        memory["modules"] = json::Value::array();
        memory["slots_total"] = json::Value();
        memory["slots_used"] = json::Value();
    }
    // One-line summary such as "2 x 16 GiB DDR5-6000", used by compare.
    {
        std::map<std::string, int> groups;
        for (const auto& m : memory["modules"].as_array()) {
            std::string g = gib((m.find("size_mb")->number_or_none().value_or(0)) * 1048576.0);
            if (g.size() > 6 && g.compare(g.size() - 6, 6, ".0 GiB") == 0) g = g.substr(0, g.size() - 6) + " GiB";
            if (const auto* t = m.find("type"); t && t->is_string()) g += " " + t->as_string();
            const auto* sp = m.find("configured_mts");
            if (!sp || !sp->is_number()) sp = m.find("speed_mts");
            if (sp && sp->is_number()) g += "-" + std::to_string(static_cast<long long>(sp->as_number()));
            groups[g]++;
        }
        std::string sum;
        for (const auto& [g, n] : groups) sum += (sum.empty() ? "" : " + ") + std::to_string(n) + " x " + g;
        memory["summary"] = sum.empty() ? json::Value() : json::Value(sum);
    }
    d["cpu"] = cpu;
    d["memory"] = memory;
    d["gpus"] = gpu_list();
    d["storage"] = storage_list();
    return d;
}

}  // namespace tenbin::platform

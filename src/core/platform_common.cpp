// Shared helpers for every platform.
// SPDX-License-Identifier: MIT
#include <cctype>
#include <cstring>
#include <chrono>
#include <ctime>
#include <filesystem>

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

std::string trim(std::string s) {
    auto not_space = [](unsigned char c) { return !std::isspace(c); };
    while (!s.empty() && !not_space(static_cast<unsigned char>(s.back()))) s.pop_back();
    std::size_t i = 0;
    while (i < s.size() && !not_space(static_cast<unsigned char>(s[i]))) ++i;
    s.erase(0, i);
    // Collapse internal runs of spaces (CPUID brand strings are padded).
    std::string out;
    bool prev_space = false;
    for (char c : s) {
        bool sp = std::isspace(static_cast<unsigned char>(c)) != 0;
        if (sp && prev_space) continue;
        out += sp ? ' ' : c;
        prev_space = sp;
    }
    return out;
}

std::string fnv1a_hex(const std::string& s) {
    std::uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    char buf[17];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(h));
    return buf;
}

std::string cpuid_brand() {
#ifdef TENBIN_X86
    unsigned int regs[12] = {};
#if defined(_MSC_VER)
    int info[4];
    __cpuid(info, static_cast<int>(0x80000000));
    if (static_cast<unsigned int>(info[0]) < 0x80000004) return {};
    for (int i = 0; i < 3; ++i) {
        __cpuid(info, static_cast<int>(0x80000002 + i));
        std::memcpy(&regs[i * 4], info, sizeof info);
    }
#else
    unsigned int a, b, c, d;
    if (!__get_cpuid(0x80000000, &a, &b, &c, &d) || a < 0x80000004) return {};
    for (unsigned int i = 0; i < 3; ++i) {
        __get_cpuid(0x80000002 + i, &a, &b, &c, &d);
        regs[i * 4 + 0] = a;
        regs[i * 4 + 1] = b;
        regs[i * 4 + 2] = c;
        regs[i * 4 + 3] = d;
    }
#endif
    char brand[49] = {};
    std::memcpy(brand, regs, 48);
    return trim(brand);
#else
    return {};
#endif
}

double cpu_busy_percent(const CpuTimes& a, const CpuTimes& b) {
    if (b.total <= a.total || b.busy < a.busy) return 0.0;
    const double busy = static_cast<double>(b.busy - a.busy);
    const double total = static_cast<double>(b.total - a.total);
    double p = 100.0 * busy / total;
    return p < 0 ? 0 : (p > 100 ? 100 : p);
}

std::string temp_dir() {
    std::error_code ec;
    auto p = std::filesystem::temp_directory_path(ec);
    return ec ? std::string(".") : p.string();
}

std::string now_iso_utc() {
    const std::time_t t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buf;
}

}  // namespace tenbin::platform

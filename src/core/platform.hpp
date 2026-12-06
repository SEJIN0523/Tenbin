// Tenbin - thin OS abstraction. One implementation per OS:
// platform_linux.cpp and platform_windows.cpp.
// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <cstdio>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "json.hpp"

namespace tenbin::platform {

// ------------------------------------------------------------ static info
json::Value os_info();         // family, name, version, build, kernel, desktop ...
json::Value hardware_info();   // cpu, memory, board, product, fingerprint
json::Value power_state();     // source (ac / battery / unknown), battery_percent
json::Value power_mode();      // normalized name + raw OS details

// x86 CPUID brand string, trimmed; empty on other architectures.
std::string cpuid_brand();

// CPU-Z style detail: CPU identity, caches, instruction sets, memory modules,
// board / BIOS, GPUs and drives. Implemented in hwinfo.cpp on top of the
// per-OS hooks below. Serial numbers are never read.
json::Value hardware_details();
// Decodes raw SMBIOS structures: {bios, system, board, processor, modules[], slots}.
json::Value smbios_to_json(const std::vector<std::uint8_t>& table);

// Per-OS hooks used by hardware_details().
bool read_smbios(std::vector<std::uint8_t>& table, std::string* note);  // raw SMBIOS structures
json::Value dmi_fallback();          // board / BIOS without raw SMBIOS (Linux sysfs); null elsewhere
json::Value cpu_caches();            // [{level, type, size_kb, count}]
std::optional<double> cpu_max_mhz();
std::optional<std::string> cpu_microcode();
json::Value gpu_list();              // [{name, vendor_id, device_id, driver}]
json::Value storage_list();          // [{model, size_bytes, kind, bus}]

// ------------------------------------------------------------ live sensors
struct CpuTimes {
    std::uint64_t busy = 0;   // platform units; only ratios are meaningful
    std::uint64_t total = 0;
};
std::optional<CpuTimes> read_cpu_times();
// System-wide busy percentage between two readings.
double cpu_busy_percent(const CpuTimes& a, const CpuTimes& b);

std::optional<double> cpu_freq_mhz();     // average of current core clocks
std::optional<double> cpu_temp_c();       // package / Tctl temperature
std::string cpu_temp_source();            // where the temperature comes from, or ""
std::string cpu_freq_source();

// Power sensors are optional: everything else works without one.
class PowerSensor {
public:
    virtual ~PowerSensor() = default;
    virtual std::string method() const = 0;   // "rapl", "battery", ...
    virtual std::string scope() const = 0;    // "cpu-package", "system-battery"
    // True when the sensor is a cumulative energy counter (exact integration).
    virtual bool cumulative() const = 0;
    // Cumulative energy in joules (monotonic; wrap handled by the sensor).
    virtual std::optional<double> read_energy_j() { return std::nullopt; }
    // Instantaneous power in watts.
    virtual std::optional<double> read_power_w() { return std::nullopt; }
};

struct SensorProbe {
    std::unique_ptr<PowerSensor> sensor;   // nullptr: no usable sensor
    std::vector<std::string> notes;        // why a sensor was or was not used
};
// preference: "auto", "none", "rapl", "battery"
SensorProbe open_power_sensor(const std::string& preference);

// ------------------------------------------------------------ process / io
std::string self_exe_path();
// Starts `exe args...`, waits for it, returns true on exit code 0.
bool spawn_and_wait(const std::string& exe, const std::vector<std::string>& args);
// fflush + fsync / _commit so the data reaches the device.
bool flush_to_disk(std::FILE* f);
void prepare_console();   // UTF-8 output on Windows; no-op elsewhere
std::string temp_dir();
// Directory for file-system tests: on real storage, not tmpfs
// (Fedora and Debian 13 mount /tmp as tmpfs).
std::string default_work_dir();
std::string filesystem_type(const std::string& path);   // "ext4", "btrfs", "NTFS", ...
std::string now_iso_utc();

// Per-user folders: home, settings (config.json), data (results clone).
std::string home_dir();
std::string config_dir();   // ~/.config/tenbin, %APPDATA%\tenbin
std::string data_dir();     // ~/.local/share/tenbin, %LOCALAPPDATA%\tenbin
// Runs a program found on PATH with the console attached; returns its exit code
// (-1 if it could not be started).
int run_command(const std::string& program, const std::vector<std::string>& args);
// Same, but captures standard output.
int run_capture(const std::string& program, const std::vector<std::string>& args, std::string& out);
// Memory straight from the OS (mmap / VirtualAlloc), bypassing the C heap,
// so that first-touch page faults are really measured.
void* os_alloc(std::size_t bytes);
void os_free(void* p, std::size_t bytes);

// Keeps the computer awake with the screen on while a run is in progress, so
// every run happens in the same state (no sleep, no screen-off power drop).
// Windows: SetThreadExecutionState. Linux: a systemd-inhibit child process.
class KeepAwake {
public:
    KeepAwake();
    ~KeepAwake();
    KeepAwake(const KeepAwake&) = delete;
    KeepAwake& operator=(const KeepAwake&) = delete;
    bool active() const { return active_; }

private:
    bool active_ = false;
    long long handle_ = 0;
};

// ------------------------------------------------------------ helpers
std::string fnv1a_hex(const std::string& s);
std::string trim(std::string s);

}  // namespace tenbin::platform

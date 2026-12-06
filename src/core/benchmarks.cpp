// The Tenbin test set (scoring v1). Every test uses only the C++ standard
// library plus the platform layer, so the same source runs on every OS.
// SPDX-License-Identifier: MIT
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <numeric>
#include <random>
#include <stdexcept>
#include <thread>

#include "benchmark.hpp"
#include "stats.hpp"

namespace fs = std::filesystem;

namespace tenbin {

// ================================================================ enums
const char* to_string(Category c) {
    switch (c) {
        case Category::performance: return "performance";
        case Category::efficiency: return "efficiency";
        case Category::responsiveness: return "responsiveness";
        case Category::stress: return "stress";
    }
    return "?";
}
const char* to_string(Direction d) {
    return d == Direction::higher_is_better ? "higher_is_better" : "lower_is_better";
}
std::optional<Category> category_from_string(const std::string& s) {
    if (s == "performance" || s == "perf") return Category::performance;
    if (s == "efficiency" || s == "eff") return Category::efficiency;
    if (s == "responsiveness" || s == "resp") return Category::responsiveness;
    if (s == "stress") return Category::stress;
    return std::nullopt;
}

// ================================================================ profiles
const std::vector<Profile>& profiles() {
    //                        sample  n  lat  settle idle  sust  cool  mem  files  seq
    static const std::vector<Profile> p = {
        {"smoke",               30,  3,   50,   0,    2,    3,  0.0,  32,  200,  16},
        {"quick",              150,  5,  300,   5,   15,   30,  1.0, 128, 1000, 128},
        {"standard",           300,  7, 1000,  10,   60,  120,  3.0, 256, 2000, 512},
        {"full",               500, 11, 3000,  20,  180,  600,  5.0, 512, 5000, 1024},
        // High load for hardware changes: sustained_s is the stress length (--minutes).
        {"stress",             300,  5,    0,  10,    0,  600,  0.0, 256,    0,    0},
    };
    return p;
}

std::optional<Profile> profile_by_name(const std::string& name) {
    for (const auto& p : profiles())
        if (p.name == name) return p;
    return std::nullopt;
}

// ================================================================ helpers
namespace {

using Clock = std::chrono::steady_clock;

double seconds_since(Clock::time_point t0) {
    return std::chrono::duration<double>(Clock::now() - t0).count();
}

std::atomic<std::uint64_t> g_sink{0};   // keeps results observable to the optimizer
void sink(std::uint64_t v) { g_sink.fetch_xor(v, std::memory_order_relaxed); }

// Integer work unit: xorshift + multiply + a data-dependent branch.
// A serial dependency chain, so no compiler can vectorize it away.
std::uint64_t int_kernel(std::uint64_t iters, std::uint64_t seed) {
    std::uint64_t x = seed | 1, acc = 0;
    for (std::uint64_t i = 0; i < iters; ++i) {
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        const std::uint64_t m = x * 0x9E3779B97F4A7C15ULL;
        acc += (m >> 29) ^ (acc << 1);
        if ((m & 7) == 0) acc ^= i;
    }
    return acc ^ x;
}

// Floating-point work unit: 64x64 double matrix multiply-accumulate.
constexpr int kN = 64;
struct Matrices {
    std::vector<double> a, b, c;
    Matrices() : a(kN * kN), b(kN * kN), c(kN * kN, 0.0) {
        for (int i = 0; i < kN * kN; ++i) {
            a[static_cast<std::size_t>(i)] = 1.0 + (i % 17) * 0.001;
            b[static_cast<std::size_t>(i)] = 1.0 - (i % 13) * 0.001;
        }
    }
};
constexpr double kFlopsPerMatmul = 2.0 * kN * kN * kN;

void matmul(Matrices& m, std::uint64_t reps) {
    for (std::uint64_t r = 0; r < reps; ++r) {
        for (int i = 0; i < kN; ++i)
            for (int k = 0; k < kN; ++k) {
                const double aik = m.a[static_cast<std::size_t>(i * kN + k)];
                for (int j = 0; j < kN; ++j)
                    m.c[static_cast<std::size_t>(i * kN + j)] += aik * m.b[static_cast<std::size_t>(k * kN + j)];
            }
        m.c[0] *= 0.5;  // keep values bounded
    }
}

// Finds an iteration count so that fn(iters) takes about target_s.
template <typename Fn>
std::uint64_t calibrate(Fn&& fn, double target_s, std::uint64_t start = 1024) {
    std::uint64_t iters = start;
    for (;;) {
        auto t0 = Clock::now();
        fn(iters);
        const double t = seconds_since(t0);
        if (t >= 0.02 || iters > (1ULL << 40)) {
            const double scaled = static_cast<double>(iters) * target_s / std::max(t, 1e-6);
            return std::max<std::uint64_t>(1, static_cast<std::uint64_t>(scaled));
        }
        iters *= 4;
    }
}

// Runs fn(thread_index) on n threads released together; returns wall time.
template <typename Fn>
double run_parallel(unsigned n, Fn&& fn) {
    std::atomic<bool> go{false};
    std::atomic<unsigned> ready{0};
    std::vector<std::thread> ts;
    ts.reserve(n);
    for (unsigned t = 0; t < n; ++t)
        ts.emplace_back([&, t] {
            ready.fetch_add(1);
            while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
            fn(t);
        });
    while (ready.load() < n) std::this_thread::yield();
    auto t0 = Clock::now();
    go.store(true, std::memory_order_release);
    for (auto& th : ts) th.join();
    return seconds_since(t0);
}

// Keeps all logical CPUs busy until destroyed (for "under load" tests).
class BusyLoad {
public:
    explicit BusyLoad(unsigned n) {
        for (unsigned t = 0; t < n; ++t)
            ts_.emplace_back([this, t] {
                std::uint64_t acc = 0;
                while (!stop_.load(std::memory_order_relaxed)) acc += int_kernel(20000, t + 1);
                sink(acc);
            });
    }
    ~BusyLoad() {
        stop_ = true;
        for (auto& t : ts_) t.join();
    }

private:
    std::atomic<bool> stop_{false};
    std::vector<std::thread> ts_;
};

void log(Context& ctx, const std::string& s) {
    if (ctx.log) ctx.log(s);
}

TestResult skipped(std::string why) {
    TestResult r;
    r.status = "skipped";
    r.message = std::move(why);
    return r;
}

std::vector<double> sleep_latencies_us(int n) {
    std::vector<double> v;
    v.reserve(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        auto t0 = Clock::now();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        v.push_back(seconds_since(t0) * 1e6);
    }
    return v;
}

// ================================================================ performance
TestResult cpu_int(Context& ctx, unsigned threads) {
    TestResult r;
    const double target = ctx.profile.sample_ms / 1000.0;
    const auto iters = calibrate([](std::uint64_t n) { sink(int_kernel(n, 42)); }, target);
    for (int s = 0; s < ctx.profile.samples; ++s) {
        const double t = run_parallel(threads, [&](unsigned i) { sink(int_kernel(iters, 42 + i)); });
        r.samples.push_back(static_cast<double>(iters) * threads / t / 1e6);
    }
    r.extra["threads"] = threads;
    r.extra["iterations_per_thread"] = iters;
    return r;
}

TestResult cpu_float(Context& ctx, unsigned threads) {
    TestResult r;
    const double target = ctx.profile.sample_ms / 1000.0;
    Matrices probe;
    const auto reps = calibrate([&](std::uint64_t n) { matmul(probe, n); }, target, 4);
    std::vector<Matrices> mats(threads);
    for (int s = 0; s < ctx.profile.samples; ++s) {
        const double t = run_parallel(threads, [&](unsigned i) { matmul(mats[i], reps); });
        r.samples.push_back(kFlopsPerMatmul * static_cast<double>(reps) * threads / t / 1e9);
    }
    double check = 0;
    for (auto& m : mats) check += m.c[1];
    sink(static_cast<std::uint64_t>(std::fabs(check)));
    r.extra["threads"] = threads;
    r.extra["matrix_size"] = kN;
    return r;
}

TestResult mem_bandwidth(Context& ctx) {
    TestResult r;
    const std::size_t bytes = ctx.profile.mem_mb * 1024 * 1024 / 2;
    std::vector<char> src(bytes, 1), dst(bytes, 0);   // touched up front: no page faults in timing
    const unsigned n = ctx.threads;
    const std::size_t chunk = bytes / n;
    auto copy_once = [&]() {
        return run_parallel(n, [&](unsigned i) {
            const std::size_t off = i * chunk;
            const std::size_t len = (i == n - 1) ? bytes - off : chunk;
            std::memcpy(dst.data() + off, src.data() + off, len);
        });
    };
    copy_once();  // warm-up
    const double one = copy_once();
    const int reps = std::max(1, static_cast<int>(ctx.profile.sample_ms / 1000.0 / std::max(one, 1e-6)));
    for (int s = 0; s < ctx.profile.samples; ++s) {
        double t = 0;
        for (int k = 0; k < reps; ++k) t += copy_once();
        r.samples.push_back(static_cast<double>(bytes) * reps / t / 1e9);
    }
    sink(static_cast<std::uint64_t>(dst[bytes / 2]));
    r.extra["buffer_mb"] = static_cast<double>(bytes) / (1024 * 1024);
    r.extra["threads"] = n;
    r.extra["note"] = "memcpy GB/s counted once per byte copied (read + write traffic is 2x)";
    return r;
}

TestResult mem_latency(Context& ctx) {
    TestResult r;
    struct alignas(64) Node {
        std::size_t next;
        char pad[64 - sizeof(std::size_t)];
    };
    const std::size_t bytes = std::min<std::size_t>(ctx.profile.mem_mb, 128) * 1024 * 1024;
    const std::size_t n = bytes / sizeof(Node);
    std::vector<Node> nodes(n);
    // Sattolo's algorithm: one random cycle through every node.
    std::vector<std::size_t> order(n);
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::mt19937_64 rng(12345);
    for (std::size_t i = n - 1; i > 0; --i) {
        std::uniform_int_distribution<std::size_t> d(0, i - 1);
        std::swap(order[i], order[d(rng)]);
    }
    for (std::size_t i = 0; i < n; ++i) nodes[order[i]].next = order[(i + 1) % n];

    auto chase = [&](std::uint64_t steps) {
        std::size_t p = 0;
        for (std::uint64_t i = 0; i < steps; ++i) p = nodes[p].next;
        sink(p);
    };
    const auto steps = calibrate(chase, ctx.profile.sample_ms / 1000.0, 1 << 14);
    for (int s = 0; s < ctx.profile.samples; ++s) {
        auto t0 = Clock::now();
        chase(steps);
        r.samples.push_back(seconds_since(t0) * 1e9 / static_cast<double>(steps));
    }
    r.extra["buffer_mb"] = static_cast<double>(bytes) / (1024 * 1024);
    return r;
}

// First touch of freshly allocated memory: page-fault handling, zeroing,
// transparent huge pages. Pure OS work.
TestResult mem_page_fault(Context& ctx) {
    TestResult r;
    const std::size_t bytes = ctx.profile.mem_mb * 1024 * 1024;
    const std::size_t page = 4096;
    for (int s = 0; s < ctx.profile.samples; ++s) {
        auto t0 = Clock::now();
        auto* buf = static_cast<volatile char*>(platform::os_alloc(bytes));  // not yet backed by RAM
        if (!buf) throw std::runtime_error("out of memory");
        for (std::size_t off = 0; off < bytes; off += page) buf[off] = static_cast<char>(off);
        sink(static_cast<std::uint64_t>(buf[bytes / 2]));
        platform::os_free(const_cast<char*>(buf), bytes);
        r.samples.push_back(static_cast<double>(bytes) / seconds_since(t0) / 1e9);
    }
    r.extra["buffer_mb"] = static_cast<double>(ctx.profile.mem_mb);
    return r;
}

struct WorkDir {
    fs::path path;
    explicit WorkDir(const std::string& base, const std::string& name) {
        std::random_device rd;
        path = fs::path(base) / (name + "-" + std::to_string(rd()));
        fs::create_directories(path);
    }
    ~WorkDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

TestResult fs_small_files(Context& ctx) {
    TestResult r;
    WorkDir wd(ctx.work_dir, "small");
    const int n = ctx.profile.small_files;
    std::vector<char> data(4096, 'T'), back(4096);
    std::vector<double> create_rate, read_rate, delete_rate;
    for (int s = 0; s < ctx.profile.samples; ++s) {
        std::vector<fs::path> names;
        names.reserve(static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i) names.push_back(wd.path / ("f" + std::to_string(i) + ".bin"));

        auto t0 = Clock::now();
        for (const auto& p : names) {
            std::FILE* f = std::fopen(p.string().c_str(), "wb");
            if (!f) throw std::runtime_error("cannot create " + p.string());
            std::fwrite(data.data(), 1, data.size(), f);
            std::fclose(f);
        }
        const double tc = seconds_since(t0);
        auto t1 = Clock::now();
        for (const auto& p : names) {
            std::FILE* f = std::fopen(p.string().c_str(), "rb");
            if (!f) throw std::runtime_error("cannot open " + p.string());
            sink(std::fread(back.data(), 1, back.size(), f));
            std::fclose(f);
        }
        const double tr = seconds_since(t1);
        auto t2 = Clock::now();
        for (const auto& p : names) fs::remove(p);
        const double td = seconds_since(t2);
        create_rate.push_back(n / tc);
        read_rate.push_back(n / tr);
        delete_rate.push_back(n / td);
        r.samples.push_back(n / (tc + tr + td));
    }
    r.extra["files_per_sample"] = n;
    r.extra["file_size_bytes"] = 4096;
    r.extra["create_files_per_s"] = summarize(create_rate).median;
    r.extra["read_files_per_s"] = summarize(read_rate).median;
    r.extra["delete_files_per_s"] = summarize(delete_rate).median;
    r.extra["filesystem"] = platform::filesystem_type(wd.path.string());
    r.extra["work_dir"] = ctx.work_dir;
    return r;
}

TestResult fs_seq_write(Context& ctx) {
    TestResult r;
    WorkDir wd(ctx.work_dir, "seq");
    const std::size_t total = ctx.profile.seq_mb * 1024 * 1024;
    std::vector<char> block(1024 * 1024);
    for (std::size_t i = 0; i < block.size(); ++i) block[i] = static_cast<char>(i * 31 + 7);  // not zeros
    const int reps = std::min(ctx.profile.samples, 3);
    for (int s = 0; s < reps; ++s) {
        const auto p = (wd.path / "seq.bin").string();
        auto t0 = Clock::now();
        std::FILE* f = std::fopen(p.c_str(), "wb");
        if (!f) throw std::runtime_error("cannot create " + p);
        for (std::size_t done = 0; done < total; done += block.size()) std::fwrite(block.data(), 1, block.size(), f);
        const bool ok = platform::flush_to_disk(f);
        std::fclose(f);
        const double t = seconds_since(t0);
        if (!ok) throw std::runtime_error("flush to disk failed");
        r.samples.push_back(static_cast<double>(total) / t / 1e6);
        fs::remove(p);
    }
    r.extra["size_mb"] = static_cast<double>(ctx.profile.seq_mb);
    r.extra["filesystem"] = platform::filesystem_type(wd.path.string());
    r.extra["note"] = "includes fsync/_commit; compression or encryption of the file system affects this";
    return r;
}

// ================================================================ responsiveness
TestResult resp_timer(Context& ctx) {
    TestResult r;
    r.samples = sleep_latencies_us(ctx.profile.latency_samples);
    r.extra["requested_us"] = 1000;
    r.extra["note"] = "std::this_thread::sleep_for(1 ms) with the OS default timer resolution";
    return r;
}

TestResult resp_wake_under_load(Context& ctx) {
    TestResult r;
    {
        BusyLoad load(ctx.threads);
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        r.samples = sleep_latencies_us(ctx.profile.latency_samples);
    }
    r.value = percentile(r.samples, 0.95);
    r.value_stat = "p95";
    r.extra["busy_threads"] = ctx.threads;
    return r;
}

TestResult resp_pingpong(Context& ctx) {
    TestResult r;
    const int trips = 2000;
    for (int s = 0; s < ctx.profile.samples; ++s) {
        std::atomic<int> turn{0};
        std::thread other([&] {
            for (int i = 0; i < trips; ++i) {
                turn.wait(0);
                turn.store(0);
                turn.notify_one();
            }
        });
        auto t0 = Clock::now();
        for (int i = 0; i < trips; ++i) {
            turn.store(1);
            turn.notify_one();
            turn.wait(1);
        }
        const double t = seconds_since(t0);
        other.join();
        r.samples.push_back(t * 1e6 / trips);
    }
    r.extra["round_trips_per_sample"] = trips;
    r.extra["primitive"] = "std::atomic wait/notify (futex / WaitOnAddress)";
    return r;
}

TestResult resp_thread_spawn(Context& ctx) {
    TestResult r;
    const int per = 200;
    for (int s = 0; s < ctx.profile.samples; ++s) {
        auto t0 = Clock::now();
        for (int i = 0; i < per; ++i) {
            std::thread t([] { sink(1); });
            t.join();
        }
        r.samples.push_back(seconds_since(t0) * 1e6 / per);
    }
    r.extra["threads_per_sample"] = per;
    return r;
}

TestResult resp_process_spawn(Context& ctx) {
    if (ctx.self_exe.empty()) return skipped("cannot locate own executable");
    TestResult r;
    // Warm-up: the first launches pay for virus scanning and disk cache.
    for (int i = 0; i < 2; ++i) platform::spawn_and_wait(ctx.self_exe, {"__noop"});
    const int n = std::max(10, ctx.profile.samples * 3);
    for (int i = 0; i < n; ++i) {
        auto t0 = Clock::now();
        if (!platform::spawn_and_wait(ctx.self_exe, {"__noop"})) throw std::runtime_error("child process failed");
        r.samples.push_back(seconds_since(t0) * 1e3);
    }
    r.extra["note"] = "start + exit of the tenbin executable itself with a no-op command";
    return r;
}

// ================================================================ efficiency
const TelemetryResult& run_idle(Context& ctx) {
    if (!ctx.shared.idle) {
        log(ctx, "  measuring idle for " + std::to_string(static_cast<int>(ctx.profile.idle_s)) +
                     " s - please do not touch the computer");
        Telemetry tel(ctx.sensor, 1.0);
        tel.start();
        std::this_thread::sleep_for(std::chrono::duration<double>(ctx.profile.idle_s));
        ctx.shared.idle = tel.stop();
    }
    return *ctx.shared.idle;
}

TestResult eff_idle_cpu(Context& ctx) {
    TestResult r;
    const auto& t = run_idle(ctx);
    if (t.cpu_busy.empty()) return skipped("system CPU time is not readable");
    r.samples = t.cpu_busy;
    r.value = t.mean_cpu_busy();
    r.value_stat = "mean";
    r.extra["mean_freq_mhz"] = t.mean_freq();
    r.extra["mean_temp_c"] = t.mean_temp();
    r.extra["duration_s"] = t.duration_s;
    r.telemetry = t;
    r.include_traces = true;
    return r;
}

TestResult eff_idle_power(Context& ctx) {
    TestResult r;
    const auto& t = run_idle(ctx);
    if (!t.avg_power_w) return skipped("power sensor gave no readings during idle");
    r.samples = t.power_w;
    r.value = *t.avg_power_w;
    r.value_stat = "mean";
    r.extra["energy_j"] = t.energy_j;
    r.extra["duration_s"] = t.duration_s;
    return r;
}

const SharedRuns::Sustained& run_sustained(Context& ctx) {
    if (!ctx.shared.sustained) {
        log(ctx, "  sustained all-core load for " + std::to_string(static_cast<int>(ctx.profile.sustained_s)) + " s");
        const auto chunk = calibrate([](std::uint64_t n) { sink(int_kernel(n, 7)); }, 0.005);
        std::atomic<bool> stop{false};
        std::atomic<std::uint64_t> done{0};
        std::vector<std::thread> ts;
        Telemetry tel(ctx.sensor, 1.0);
        tel.start();
        for (unsigned t = 0; t < ctx.threads; ++t)
            ts.emplace_back([&, t] {
                std::uint64_t acc = 0;
                while (!stop.load(std::memory_order_relaxed)) {
                    acc += int_kernel(chunk, t + 11);
                    done.fetch_add(chunk, std::memory_order_relaxed);
                }
                sink(acc);
            });
        SharedRuns::Sustained s;
        auto t0 = Clock::now();
        auto last_t = t0;
        std::uint64_t last_done = 0;
        auto next = t0 + std::chrono::seconds(1);
        while (seconds_since(t0) < ctx.profile.sustained_s) {
            std::this_thread::sleep_until(next);
            next += std::chrono::seconds(1);
            const auto now = Clock::now();
            const std::uint64_t d = done.load(std::memory_order_relaxed);
            const double dt = std::chrono::duration<double>(now - last_t).count();
            s.throughput.push_back(static_cast<double>(d - last_done) / dt / 1e6);
            last_done = d;
            last_t = now;
        }
        stop = true;
        for (auto& t : ts) t.join();
        s.telemetry = tel.stop();
        s.total_mops = static_cast<double>(done.load()) / 1e6;
        ctx.shared.sustained = std::move(s);
    }
    return *ctx.shared.sustained;
}

TestResult eff_sustained(Context& ctx) {
    TestResult r;
    const auto& s = run_sustained(ctx);
    if (s.throughput.size() < 2) return skipped("run too short");
    const double first = slice_mean(s.throughput, 0.0, 0.10);
    const double last = slice_mean(s.throughput, 0.75, 1.0);
    r.samples = s.throughput;
    r.value = first > 0 ? 100.0 * last / first : 0.0;
    r.value_stat = "derived";
    r.extra["first_10pct_mops"] = first;
    r.extra["last_25pct_mops"] = last;
    r.extra["mean_mops"] = summarize(s.throughput).mean;
    r.extra["peak_mops"] = summarize(s.throughput).max;
    r.extra["threads"] = ctx.threads;
    r.extra["avg_power_w"] = s.telemetry.avg_power_w;
    r.extra["max_temp_c"] = s.telemetry.max_temp();
    r.extra["mean_freq_mhz"] = s.telemetry.mean_freq();
    r.telemetry = s.telemetry;
    r.include_traces = true;
    return r;
}

TestResult eff_work_per_joule(Context& ctx) {
    TestResult r;
    const auto& s = run_sustained(ctx);
    if (!s.telemetry.energy_j || *s.telemetry.energy_j <= 0) return skipped("power sensor gave no readings");
    const auto& pw = s.telemetry.power_w;
    const std::size_t n = std::min(pw.size(), s.throughput.size());
    for (std::size_t i = 0; i < n; ++i)
        if (pw[i] > 0) r.samples.push_back(s.throughput[i] / pw[i]);
    r.value = s.total_mops / *s.telemetry.energy_j;
    r.value_stat = "derived";
    r.extra["total_mops"] = s.total_mops;
    r.extra["energy_j"] = s.telemetry.energy_j;
    r.extra["avg_power_w"] = s.telemetry.avg_power_w;
    return r;
}


// ================================================================ stress
// Mixed all-core load (integer + floating point + memory traffic) for minutes,
// with a correctness check: unstable overclocks, undervolts or memory give
// wrong answers before they crash. A probe thread measures wake-up latency.
const SharedRuns::Stress& run_stress(Context& ctx) {
    if (ctx.shared.stress) return *ctx.shared.stress;
    const double len = ctx.profile.sustained_s;
    log(ctx, "  stress: mixed all-core load for " + std::to_string(static_cast<int>(len)) +
                 " s (integer + floating point + memory, results verified)");

    // Golden answers, computed once before the load starts.
    const std::uint64_t kVerifyIters = 200000;
    const std::uint64_t golden_int = int_kernel(kVerifyIters, 0xC0FFEE);
    auto mat_checksum = [] {
        Matrices m;
        matmul(m, 3);
        double s = 0;
        for (double x : m.c) s += x;
        return s;
    };
    const double golden_fp = mat_checksum();

    const auto chunk = calibrate([](std::uint64_t n) { sink(int_kernel(n, 5)); }, 0.004);
    std::atomic<bool> stop{false};
    std::atomic<std::uint64_t> units{0}, checks{0}, errors{0};
    std::vector<std::thread> ts;
    SharedRuns::Stress st;

    Telemetry tel(ctx.sensor, 1.0);
    tel.start();
    for (unsigned t = 0; t < ctx.threads; ++t)
        ts.emplace_back([&, t] {
            Matrices m;
            std::vector<char> a(8 << 20, static_cast<char>(t)), b(8 << 20);
            std::uint64_t acc = 0, loop = 0;
            while (!stop.load(std::memory_order_relaxed)) {
                acc += int_kernel(chunk, t + 3);
                matmul(m, 2);
                std::memcpy(b.data(), a.data(), a.size());
                acc += static_cast<std::uint64_t>(b[loop % b.size()]);
                if (++loop % 16 == 0) {
                    const bool ok_int = int_kernel(kVerifyIters, 0xC0FFEE) == golden_int;
                    const double fp = mat_checksum();
                    const bool ok_fp = std::memcmp(&fp, &golden_fp, sizeof fp) == 0;
                    checks.fetch_add(2, std::memory_order_relaxed);
                    if (!ok_int) errors.fetch_add(1, std::memory_order_relaxed);
                    if (!ok_fp) errors.fetch_add(1, std::memory_order_relaxed);
                }
                units.fetch_add(1, std::memory_order_relaxed);
            }
            sink(acc + static_cast<std::uint64_t>(m.c[1]));
        });

    std::mutex lat_m;
    std::vector<double> lat_window;
    std::thread probe([&] {
        while (!stop.load(std::memory_order_relaxed)) {
            auto t0 = Clock::now();
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            const double us = seconds_since(t0) * 1e6;
            std::lock_guard lk(lat_m);
            lat_window.push_back(us);
        }
    });

    auto t0 = Clock::now();
    auto last_t = t0;
    std::uint64_t last_units = 0;
    auto next = t0 + std::chrono::seconds(1);
    while (seconds_since(t0) < len) {
        std::this_thread::sleep_until(next);
        next += std::chrono::seconds(1);
        const auto now = Clock::now();
        const std::uint64_t u = units.load(std::memory_order_relaxed);
        st.throughput.push_back(static_cast<double>(u - last_units) /
                                std::chrono::duration<double>(now - last_t).count());
        last_units = u;
        last_t = now;
        std::vector<double> w;
        {
            std::lock_guard lk(lat_m);
            w.swap(lat_window);
        }
        if (!w.empty()) {
            st.latency_p99.push_back(percentile(w, 0.99));
            st.latency_all.insert(st.latency_all.end(), w.begin(), w.end());
        }
        const int done = static_cast<int>(seconds_since(t0));
        if (done > 0 && done % 60 == 0)
            log(ctx, "    " + std::to_string(done / 60) + " min, " + std::to_string(errors.load()) + " errors");
    }
    stop = true;
    for (auto& t : ts) t.join();
    probe.join();
    st.telemetry = tel.stop();
    st.checks = checks.load();
    st.errors = errors.load();
    st.total_units = static_cast<double>(units.load());
    ctx.shared.stress = std::move(st);
    return *ctx.shared.stress;
}

std::optional<double> tail_mean(const std::vector<double>& v) {
    if (v.empty()) return std::nullopt;
    return slice_mean(v, 0.75, 1.0);
}

TestResult stress_retention(Context& ctx) {
    TestResult r;
    const auto& s = run_stress(ctx);
    if (s.throughput.size() < 3) return skipped("stress run too short (use --minutes 1 or more)");
    // Skip the first second: threads are still allocating and touching buffers.
    const std::vector<double> body(s.throughput.begin() + 1, s.throughput.end());
    const double first = slice_mean(body, 0.0, 0.10);
    const double last = slice_mean(s.throughput, 0.75, 1.0);
    r.samples = s.throughput;
    r.value = first > 0 ? 100.0 * last / first : 0.0;
    r.value_stat = "derived";
    // First second at which the 3-second moving average drops below 95 % of the start.
    std::optional<double> throttle_at;
    for (std::size_t i = 2; i < s.throughput.size(); ++i) {
        const double avg = (s.throughput[i] + s.throughput[i - 1] + s.throughput[i - 2]) / 3.0;
        if (avg < 0.95 * first) {
            throttle_at = static_cast<double>(i + 1);
            break;
        }
    }
    const auto& t = s.telemetry;
    r.extra["threads"] = ctx.threads;
    r.extra["duration_s"] = t.duration_s;
    r.extra["start_units_per_s"] = first;
    r.extra["steady_units_per_s"] = last;
    r.extra["throttle_after_s"] = throttle_at;
    r.extra["steady_freq_mhz"] = tail_mean(t.freq_mhz);
    r.extra["steady_temp_c"] = tail_mean(t.temp_c);
    r.extra["max_temp_c"] = t.max_temp();
    r.extra["steady_power_w"] = tail_mean(t.power_w);
    r.extra["avg_power_w"] = t.avg_power_w;
    r.extra["note"] = "1 unit = integer chunk + 64x64 matmul x2 + 8 MiB memcpy per thread";
    r.telemetry = t;
    r.include_traces = true;
    return r;
}

TestResult stress_errors(Context& ctx) {
    TestResult r;
    const auto& s = run_stress(ctx);
    if (s.checks == 0) return skipped("no verification finished (run longer)");
    r.samples = {static_cast<double>(s.errors)};
    r.value = static_cast<double>(s.errors);
    r.value_stat = "derived";
    r.extra["checks"] = s.checks;
    r.extra["verdict"] = s.errors == 0 ? "stable" : "UNSTABLE: wrong results under load";
    if (s.errors) r.message = "wrong results under load: check overclock, undervolt (Curve Optimizer), memory (EXPO/XMP) or cooling";
    return r;
}

TestResult stress_latency(Context& ctx) {
    TestResult r;
    const auto& s = run_stress(ctx);
    if (s.latency_all.empty()) return skipped("no latency samples");
    const Summary all = summarize(s.latency_all);
    r.samples = s.latency_p99;
    r.value = all.p99;
    r.value_stat = "p99";
    r.extra["sleeps"] = all.n;
    r.extra["p50_us"] = all.median;
    r.extra["max_us"] = all.max;
    r.extra["note"] = "samples are per-second p99; value is p99 over the whole stress run";
    return r;
}

TestResult stress_work_per_joule(Context& ctx) {
    TestResult r;
    const auto& s = run_stress(ctx);
    if (!s.telemetry.energy_j || *s.telemetry.energy_j <= 0) return skipped("power sensor gave no readings");
    const auto& pw = s.telemetry.power_w;
    const std::size_t n = std::min(pw.size(), s.throughput.size());
    for (std::size_t i = 0; i < n; ++i)
        if (pw[i] > 0) r.samples.push_back(s.throughput[i] / pw[i]);
    r.value = s.total_units / *s.telemetry.energy_j;
    r.value_stat = "derived";
    r.extra["energy_j"] = s.telemetry.energy_j;
    return r;
}

}  // namespace

// ================================================================ registry
// Reference values: score 1000 means "equal to the reference". They are fixed
// constants for scoring v1 so scores stay comparable between versions.
const std::vector<TestDef>& all_tests() {
    using C = Category;
    using D = Direction;
    static const std::vector<TestDef> tests = {
        {"cpu.int.single", C::performance, "Integer, 1 thread", "Mops/s", D::higher_is_better, 400, false,
         "Serial integer dependency chain on one thread.",
         [](Context& c) { return cpu_int(c, 1); }},
        {"cpu.int.multi", C::performance, "Integer, all threads", "Mops/s", D::higher_is_better, 4000, false,
         "Same integer work on every logical CPU at once; includes scheduler spreading.",
         [](Context& c) { return cpu_int(c, c.threads); }},
        {"cpu.float.single", C::performance, "Floating point, 1 thread", "GFLOP/s", D::higher_is_better, 4, false,
         "64x64 double matrix multiply-accumulate on one thread.",
         [](Context& c) { return cpu_float(c, 1); }},
        {"cpu.float.multi", C::performance, "Floating point, all threads", "GFLOP/s", D::higher_is_better, 40,
         false, "Matrix multiply on every logical CPU.",
         [](Context& c) { return cpu_float(c, c.threads); }},
        {"mem.bandwidth", C::performance, "Memory copy bandwidth", "GB/s", D::higher_is_better, 15, false,
         "Multi-threaded memcpy of a buffer far larger than the caches.", mem_bandwidth},
        {"mem.latency", C::performance, "Memory latency", "ns", D::lower_is_better, 90, false,
         "Random pointer chase through up to 128 MB.", mem_latency},
        {"mem.page_fault", C::performance, "Fresh memory first touch", "GB/s", D::higher_is_better, 4, false,
         "Map fresh memory from the OS and touch it page by page: page faults, zeroing, huge pages.", mem_page_fault},
        {"fs.small_files", C::performance, "Small files create/read/delete", "files/s", D::higher_is_better, 20000,
         false, "4 KiB files in the work directory; file system, cache and antivirus overhead.", fs_small_files},
        {"fs.seq_write", C::performance, "Sequential write + flush", "MB/s", D::higher_is_better, 500, false,
         "1 MiB blocks then fsync/_commit.", fs_seq_write},
        {"resp.timer_sleep", C::responsiveness, "1 ms sleep, actual", "us", D::lower_is_better, 1100, false,
         "How long a 1 ms sleep really takes with the OS default timer.", resp_timer},
        {"resp.wake_under_load", C::responsiveness, "1 ms sleep under full load (p95)", "us", D::lower_is_better,
         2000, false, "Wake-up delay while every logical CPU is busy: scheduler responsiveness.",
         resp_wake_under_load},
        {"resp.thread_pingpong", C::responsiveness, "Thread ping-pong round trip", "us", D::lower_is_better, 10,
         false, "Two threads waking each other through the OS wait primitive.", resp_pingpong},
        {"resp.thread_spawn", C::responsiveness, "Thread create + join", "us", D::lower_is_better, 50, false,
         "Cost of starting and finishing a thread.", resp_thread_spawn},
        {"resp.process_spawn", C::responsiveness, "Process launch + exit", "ms", D::lower_is_better, 5, false,
         "Start of a small native program: loader, security scanning, process setup.", resp_process_spawn},
        {"eff.idle_cpu", C::efficiency, "Idle background CPU use", "%", D::lower_is_better, 2, false,
         "System-wide CPU busy time while nothing is running: background services.", eff_idle_cpu},
        {"eff.idle_power", C::efficiency, "Idle power", "W", D::lower_is_better, 10, true,
         "Average power while idle (needs a power sensor).", eff_idle_power},
        {"eff.sustained_retention", C::efficiency, "Sustained load retention", "%", D::higher_is_better, 95,
         false, "Throughput in the last quarter of a long all-core load vs. the first 10 %.", eff_sustained},
        {"eff.work_per_joule", C::efficiency, "Work per joule under load", "Mops/J", D::higher_is_better, 100,
         true, "Integer work done per joule during the sustained load (needs a power sensor).",
         eff_work_per_joule},
        {"stress.retention", C::stress, "Mixed stress: throughput retention", "%", D::higher_is_better, 95, false,
         "Throughput at the end of the stress run vs. its start; also throttle time, steady clock, temperature, power.",
         stress_retention, true},
        {"stress.errors", C::stress, "Mixed stress: wrong results", "errors", D::lower_is_better, 1, false,
         "Verified calculations during the load; anything above 0 means the hardware is not stable.",
         stress_errors, true},
        {"stress.latency_p99", C::stress, "Wake-up latency during stress (p99)", "us", D::lower_is_better, 3000,
         false, "1 ms sleeps measured all through the stress run.", stress_latency, true},
        {"stress.work_per_joule", C::stress, "Stress work per joule", "units/J", D::higher_is_better, 10, true,
         "Stress work units per joule (needs a power sensor).", stress_work_per_joule, true},
    };
    return tests;
}

const TestDef* find_test(const std::string& id) {
    for (const auto& t : all_tests())
        if (t.id == id) return &t;
    return nullptr;
}

}  // namespace tenbin

// @doc_ref: DOC-117 | @work_order: AL-DEV-1041
// ==============================================================================
// SPECULA-FLAME ENGINE (Zero-Dependency C++20)
//   - Linux perf_event_open(2) PMU hardware-counter wrapper (with clean
//     CLOCK_MONOTONIC + getrusage fallback on restricted containers / macOS)
//   - Live 1-second 8B vs 64B vs 128B multi-core false-sharing crucible
//   - Brendan Gregg folded-stack parser, Red/Blue zero-JS differential SVG
//     flamegraph renderer, SARIF 2.1.0 serializer, and Z3-verified Facility 331
//     regression gate binding.
//
// Strict Rule 6: Zero em-dashes and zero en-dashes.
// ==============================================================================

#ifndef SPECULA_FLAME_ENGINE_HPP_INCLUDED
#define SPECULA_FLAME_ENGINE_HPP_INCLUDED

#include "specula_flame_gate_kernel.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef __linux__
#include <linux/perf_event.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#endif

namespace Aegis::SpeculaFlame {

inline constexpr const char* kVersion = "0.1.0";

inline std::string json_escape(const std::string& s) {
    std::ostringstream oss;
    for (unsigned char c : s) {
        switch (c) {
            case '"': oss << "\\\""; break;
            case '\\': oss << "\\\\"; break;
            case '\n': oss << "\\n"; break;
            case '\r': oss << "\\r"; break;
            case '\t': oss << "\\t"; break;
            default:
                if (c < 0x20) oss << " ";
                else oss << static_cast<char>(c);
        }
    }
    return oss.str();
}

inline std::string xml_escape(const std::string& s) {
    std::ostringstream oss;
    for (char c : s) {
        switch (c) {
            case '&': oss << "&amp;"; break;
            case '<': oss << "&lt;"; break;
            case '>': oss << "&gt;"; break;
            case '"': oss << "&quot;"; break;
            case '\'': oss << "&#39;"; break;
            default: oss << c; break;
        }
    }
    return oss.str();
}

inline const char* gate_verdict_name(int64_t v) noexcept {
    switch (v) {
        case 1: return "PASS";
        case -331001: return "SF_ERR_PARSE_INVALID";
        case -331002: return "SF_ERR_EMPTY_BASELINE";
        case -331003: return "SF_ERR_TOTAL_REGRESSION";
        case -331004: return "SF_ERR_HOTFRAME_REGRESSION";
        case -331005: return "SF_ERR_FALSE_SHARING_DETECTED";
        default: return "SF_ERR_UNKNOWN";
    }
}

// ==============================================================================
// 1. HARDWARE PMU TELEMETRY & `stat` SUBPROCESS PROFILER
// ==============================================================================
struct PmuSample {
    bool pmu_available = false;
    std::string pmu_mode = "monotonic_clock_fallback";
    uint64_t wall_ns = 0;
    uint64_t user_us = 0;
    uint64_t sys_us = 0;
    int64_t max_rss_kb = 0;
    uint64_t cycles = 0;
    uint64_t instructions = 0;
    uint64_t cache_references = 0;
    uint64_t cache_misses = 0;
    uint64_t branch_instructions = 0;
    uint64_t branch_misses = 0;
    double ipc = 0.0;
    double cache_miss_pct = 0.0;
    double branch_miss_pct = 0.0;
    int child_exit_code = 0;
};

#ifdef __linux__
class LinuxPerfCounterSet {
public:
    static constexpr size_t kNumEvents = 6;
    int fds[kNumEvents] = {-1, -1, -1, -1, -1, -1};
    bool active = false;

    bool open_for_pid(pid_t pid, bool enable_on_exec) {
        close_all();
        const uint64_t configs[kNumEvents] = {
            PERF_COUNT_HW_CPU_CYCLES,
            PERF_COUNT_HW_INSTRUCTIONS,
            PERF_COUNT_HW_CACHE_REFERENCES,
            PERF_COUNT_HW_CACHE_MISSES,
            PERF_COUNT_HW_BRANCH_INSTRUCTIONS,
            PERF_COUNT_HW_BRANCH_MISSES
        };
        for (size_t i = 0; i < kNumEvents; ++i) {
            struct perf_event_attr pe{};
            pe.type = PERF_TYPE_HARDWARE;
            pe.size = sizeof(struct perf_event_attr);
            pe.config = configs[i];
            pe.disabled = 1;
            pe.exclude_kernel = 1;
            pe.exclude_hv = 1;
            pe.inherit = 1;
            if (enable_on_exec) pe.enable_on_exec = 1;
            const long fd = ::syscall(SYS_perf_event_open, &pe, pid, -1, -1, PERF_FLAG_FD_CLOEXEC);
            if (fd >= 0) {
                fds[i] = static_cast<int>(fd);
                active = true;
            }
        }
        return active;
    }

    void reset_and_enable() {
        for (int fd : fds) {
            if (fd >= 0) {
                ::ioctl(fd, PERF_EVENT_IOC_RESET, 0);
                ::ioctl(fd, PERF_EVENT_IOC_ENABLE, 0);
            }
        }
    }

    void disable() {
        for (int fd : fds) {
            if (fd >= 0) ::ioctl(fd, PERF_EVENT_IOC_DISABLE, 0);
        }
    }

    void read_into(PmuSample& out) {
        if (!active) return;
        uint64_t vals[kNumEvents] = {0, 0, 0, 0, 0, 0};
        for (size_t i = 0; i < kNumEvents; ++i) {
            if (fds[i] >= 0) {
                uint64_t v = 0;
                const ssize_t n = ::read(fds[i], &v, sizeof(v));
                if (n == static_cast<ssize_t>(sizeof(v))) vals[i] = v;
            }
        }
        out.pmu_available = true;
        out.pmu_mode = "hw_perf";
        out.cycles = vals[0];
        out.instructions = vals[1];
        out.cache_references = vals[2];
        out.cache_misses = vals[3];
        out.branch_instructions = vals[4];
        out.branch_misses = vals[5];
        if (out.cycles > 0) out.ipc = static_cast<double>(out.instructions) / static_cast<double>(out.cycles);
        if (out.cache_references > 0) {
            out.cache_miss_pct = 100.0 * static_cast<double>(out.cache_misses) / static_cast<double>(out.cache_references);
        }
        if (out.branch_instructions > 0) {
            out.branch_miss_pct = 100.0 * static_cast<double>(out.branch_misses) / static_cast<double>(out.branch_instructions);
        }
    }

    void close_all() {
        for (int& fd : fds) {
            if (fd >= 0) {
                ::close(fd);
                fd = -1;
            }
        }
        active = false;
    }

    ~LinuxPerfCounterSet() { close_all(); }
};
#endif

inline PmuSample profile_command_stat(const std::vector<std::string>& argv_vec) {
    PmuSample out{};
    if (argv_vec.empty()) {
        out.child_exit_code = 2;
        return out;
    }
    int sync_pipe[2] = {-1, -1};
    if (::pipe(sync_pipe) != 0) {
        out.child_exit_code = 127;
        return out;
    }

    const auto t0 = std::chrono::steady_clock::now();
    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(sync_pipe[0]);
        ::close(sync_pipe[1]);
        out.child_exit_code = 127;
        return out;
    }
    if (pid == 0) {
        ::close(sync_pipe[1]);
        char go_byte = 0;
        const ssize_t rr = ::read(sync_pipe[0], &go_byte, 1);
        (void)rr;
        ::close(sync_pipe[0]);
        std::vector<char*> cargv;
        cargv.reserve(argv_vec.size() + 1u);
        for (const auto& s : argv_vec) cargv.push_back(const_cast<char*>(s.c_str()));
        cargv.push_back(nullptr);
        ::execvp(cargv[0], cargv.data());
        ::_exit(127);
    }

    ::close(sync_pipe[0]);
#ifdef __linux__
    LinuxPerfCounterSet pmu;
    pmu.open_for_pid(pid, true);
#endif
    const char token = 'G';
    const ssize_t wr = ::write(sync_pipe[1], &token, 1);
    (void)wr;
    ::close(sync_pipe[1]);

    int status = 0;
    struct rusage ru{};
    ::wait4(pid, &status, 0, &ru);
    const auto t1 = std::chrono::steady_clock::now();

    out.wall_ns = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());
    out.user_us = static_cast<uint64_t>(ru.ru_utime.tv_sec) * 1000000ULL + static_cast<uint64_t>(ru.ru_utime.tv_usec);
    out.sys_us = static_cast<uint64_t>(ru.ru_stime.tv_sec) * 1000000ULL + static_cast<uint64_t>(ru.ru_stime.tv_usec);
#ifdef __APPLE__
    out.max_rss_kb = static_cast<int64_t>(ru.ru_maxrss / 1024);
#else
    out.max_rss_kb = static_cast<int64_t>(ru.ru_maxrss);
#endif
    out.child_exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : 128;

#ifdef __linux__
    pmu.disable();
    pmu.read_into(out);
#endif
    return out;
}

inline std::string serialize_stat_json(const PmuSample& s, const std::vector<std::string>& cmd) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(3);
    oss << "{\"ok\":" << (s.child_exit_code == 0 ? "true" : "false")
        << ",\"tool\":\"specula-flame\""
        << ",\"version\":\"" << kVersion << "\""
        << ",\"command\":[";
    for (size_t i = 0; i < cmd.size(); ++i) {
        if (i > 0) oss << ",";
        oss << "\"" << json_escape(cmd[i]) << "\"";
    }
    oss << "],\"exitCode\":" << s.child_exit_code
        << ",\"pmuMode\":\"" << s.pmu_mode << "\""
        << ",\"pmuAvailable\":" << (s.pmu_available ? "true" : "false")
        << ",\"wallNs\":" << s.wall_ns
        << ",\"wallMs\":" << (static_cast<double>(s.wall_ns) / 1e6)
        << ",\"userUs\":" << s.user_us
        << ",\"sysUs\":" << s.sys_us
        << ",\"maxRssKb\":" << s.max_rss_kb
        << ",\"cycles\":" << s.cycles
        << ",\"instructions\":" << s.instructions
        << ",\"ipc\":" << s.ipc
        << ",\"cacheReferences\":" << s.cache_references
        << ",\"cacheMisses\":" << s.cache_misses
        << ",\"cacheMissPct\":" << s.cache_miss_pct
        << ",\"branchInstructions\":" << s.branch_instructions
        << ",\"branchMisses\":" << s.branch_misses
        << ",\"branchMissPct\":" << s.branch_miss_pct << "}";
    return oss.str();
}

// ==============================================================================
// 2. LIVE 8B vs 64B vs 128B FALSE-SHARING CRUCIBLE
// ==============================================================================
struct CrucibleLayoutMetric {
    std::string layout;
    size_t stride_bytes = 0;
    uint64_t iterations_per_thread = 0;
    uint64_t wall_ns = 0;
    double ns_per_op = 0.0;
    uint64_t cycles = 0;
    uint64_t cache_misses = 0;
    bool pmu_available = false;
};

struct CrucibleReport {
    bool ok = true;
    int64_t gate_verdict = 1;
    std::string gate_verdict_name = "PASS";
    unsigned hw_threads = 1;
    std::string pmu_mode = "monotonic_clock_fallback";
    CrucibleLayoutMetric packed_8b{};
    CrucibleLayoutMetric padded_64b{};
    CrucibleLayoutMetric isolated_128b{};
    double speedup_128_over_8 = 1.0;
    double speedup_128_over_64 = 1.0;
    int64_t penalty_64_vs_128_bps = 0;
};

template <typename PairStruct>
inline CrucibleLayoutMetric run_two_thread_atomic_bench(
    const std::string& label,
    size_t stride_bytes,
    uint64_t iters
) {
    PairStruct slots{};
    std::atomic<int> ready{0};
    std::atomic<int> go{0};

    auto worker = [&](std::atomic<uint64_t>* target) {
        ready.fetch_add(1, std::memory_order_acq_rel);
        while (go.load(std::memory_order_acquire) == 0) {
            std::this_thread::yield();
        }
        for (uint64_t i = 0; i < iters; ++i) {
            target->fetch_add(1u, std::memory_order_relaxed);
        }
    };

#ifdef __linux__
    // Open PMU counters with inherit=1, disabled=1 BEFORE spawning worker threads so both
    // threads inherit the counter group across clone(), then reset+enable at the barrier.
    LinuxPerfCounterSet pmu;
    const bool pmu_ok = pmu.open_for_pid(0, false);
#endif

    std::thread t1(worker, &slots.a);
    std::thread t2(worker, &slots.b);
    while (ready.load(std::memory_order_acquire) < 2) {
        std::this_thread::yield();
    }

#ifdef __linux__
    if (pmu_ok) pmu.reset_and_enable();
#endif
    const auto ts0 = std::chrono::steady_clock::now();
    go.store(1, std::memory_order_release);
    t1.join();
    t2.join();
    const auto ts1 = std::chrono::steady_clock::now();

    PmuSample ps{};
#ifdef __linux__
    if (pmu_ok) {
        pmu.disable();
        pmu.read_into(ps);
    }
#endif

    // Prevent dead-store elimination
    volatile uint64_t sink = slots.a.load(std::memory_order_relaxed) + slots.b.load(std::memory_order_relaxed);
    (void)sink;

    CrucibleLayoutMetric m{};
    m.layout = label;
    m.stride_bytes = stride_bytes;
    m.iterations_per_thread = iters;
    m.wall_ns = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(ts1 - ts0).count());
    m.ns_per_op = (iters > 0u) ? (static_cast<double>(m.wall_ns) / static_cast<double>(iters)) : 0.0;
    m.cycles = ps.cycles;
    m.cache_misses = ps.cache_misses;
    m.pmu_available = ps.pmu_available;
    return m;
}

struct alignas(128) Packed8BSlots {
    std::atomic<uint64_t> a{0};
    std::atomic<uint64_t> b{0};
};

struct alignas(128) Padded64BSlots {
    std::atomic<uint64_t> a{0};
    char pad[64 - sizeof(std::atomic<uint64_t>)];
    std::atomic<uint64_t> b{0};
};

struct alignas(128) Isolated128BSlots {
    std::atomic<uint64_t> a{0};
    char pad[128 - sizeof(std::atomic<uint64_t>)];
    std::atomic<uint64_t> b{0};
};

inline CrucibleReport run_false_sharing_crucible(uint64_t iters = 2000000ULL, int64_t max_penalty_bps = 1500) {
    if (iters < 10000ULL) iters = 10000ULL;
    CrucibleReport rep{};
    rep.hw_threads = std::max(1u, std::thread::hardware_concurrency());

    rep.packed_8b = run_two_thread_atomic_bench<Packed8BSlots>("packed_8b", 8u, iters);
    rep.padded_64b = run_two_thread_atomic_bench<Padded64BSlots>("alignas_64b", 64u, iters);
    rep.isolated_128b = run_two_thread_atomic_bench<Isolated128BSlots>("alignas_128b", 128u, iters);

    rep.pmu_mode = rep.isolated_128b.pmu_available ? "hw_perf" : "monotonic_clock_fallback";
    if (rep.isolated_128b.ns_per_op > 0.0) {
        rep.speedup_128_over_8 = rep.packed_8b.ns_per_op / rep.isolated_128b.ns_per_op;
        rep.speedup_128_over_64 = rep.padded_64b.ns_per_op / rep.isolated_128b.ns_per_op;
    }

    auto clamp_x10 = [](double ns_op) -> int64_t {
        const int64_t v = static_cast<int64_t>(std::llround(ns_op * 10.0));
        return std::clamp<int64_t>(v, 1LL, 10000000000LL);
    };
    const int64_t p8 = clamp_x10(rep.packed_8b.ns_per_op);
    const int64_t p64 = clamp_x10(rep.padded_64b.ns_per_op);
    const int64_t p128 = clamp_x10(rep.isolated_128b.ns_per_op);
    const int64_t clamp_max = std::clamp<int64_t>(max_penalty_bps, 0LL, 100000LL);

    rep.penalty_64_vs_128_bps = ((p64 - p128) * 10000LL) / p128;
    rep.gate_verdict = Aegis::Quant::sf_eval_false_sharing_gate(p8, p64, p128, clamp_max);
    rep.gate_verdict_name = gate_verdict_name(rep.gate_verdict);
    rep.ok = true;
    return rep;
}

inline std::string serialize_crucible_json(const CrucibleReport& r) {
    auto emit_m = [](std::ostringstream& oss, const CrucibleLayoutMetric& m) {
        oss << "{\"layout\":\"" << m.layout << "\""
            << ",\"strideBytes\":" << m.stride_bytes
            << ",\"itersPerThread\":" << m.iterations_per_thread
            << ",\"wallNs\":" << m.wall_ns
            << ",\"nsPerOp\":" << m.ns_per_op
            << ",\"cycles\":" << m.cycles
            << ",\"cacheMisses\":" << m.cache_misses << "}";
    };
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2);
    oss << "{\"ok\":" << (r.ok ? "true" : "false")
        << ",\"tool\":\"specula-flame\""
        << ",\"version\":\"" << kVersion << "\""
        << ",\"hwThreads\":" << r.hw_threads
        << ",\"pmuMode\":\"" << r.pmu_mode << "\""
        << ",\"gateVerdict\":" << r.gate_verdict
        << ",\"gateVerdictName\":\"" << r.gate_verdict_name << "\""
        << ",\"speedup128Over8\":" << r.speedup_128_over_8
        << ",\"speedup128Over64\":" << r.speedup_128_over_64
        << ",\"adjacentLine64bPenaltyBps\":" << r.penalty_64_vs_128_bps
        << ",\"layouts\":[";
    emit_m(oss, r.packed_8b);
    oss << ",";
    emit_m(oss, r.padded_64b);
    oss << ",";
    emit_m(oss, r.isolated_128b);
    oss << "]}";
    return oss.str();
}

// ==============================================================================
// 3. FOLDED-STACK PARSER, DIFFERENTIAL FLAMEGRAPH SVG & SARIF 2.1.0 GATE
// ==============================================================================
struct FoldedProfile {
    bool ok = false;
    std::string error;
    int64_t total_samples = 0;
    std::map<std::string, int64_t> stacks;
    std::map<std::string, int64_t> inclusive_frames;
};

inline FoldedProfile parse_folded_stacks_text(const std::string& text) {
    FoldedProfile prof{};
    std::istringstream iss(text);
    std::string line;
    size_t line_no = 0;
    while (std::getline(iss, line)) {
        ++line_no;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.pop_back();
        }
        size_t first = 0;
        while (first < line.size() && (line[first] == ' ' || line[first] == '\t')) ++first;
        if (first >= line.size() || line[first] == '#') continue;
        const std::string clean = line.substr(first);
        const size_t sp = clean.rfind(' ');
        if (sp == std::string::npos || sp == 0u || sp + 1u >= clean.size()) {
            prof.ok = false;
            prof.error = "Malformed folded stack line " + std::to_string(line_no);
            return prof;
        }
        const std::string stack = clean.substr(0, sp);
        const std::string cnt_str = clean.substr(sp + 1u);
        for (char c : cnt_str) {
            if (c < '0' || c > '9') {
                prof.ok = false;
                prof.error = "Non-integer sample count on line " + std::to_string(line_no);
                return prof;
            }
        }
        const int64_t cnt = std::strtoll(cnt_str.c_str(), nullptr, 10);
        if (cnt <= 0 || cnt > 1000000000000LL) {
            prof.ok = false;
            prof.error = "Sample count out of bounds on line " + std::to_string(line_no);
            return prof;
        }
        prof.stacks[stack] += cnt;
        prof.total_samples += cnt;

        // Accumulate inclusive sample count per unique frame in stack
        std::map<std::string, bool> seen_in_stack;
        size_t start = 0;
        while (start <= stack.size()) {
            const size_t semi = stack.find(';', start);
            const std::string frame = (semi == std::string::npos)
                                          ? stack.substr(start)
                                          : stack.substr(start, semi - start);
            if (!frame.empty() && !seen_in_stack[frame]) {
                seen_in_stack[frame] = true;
                prof.inclusive_frames[frame] += cnt;
            }
            if (semi == std::string::npos) break;
            start = semi + 1u;
        }
    }
    if (prof.stacks.empty() || prof.total_samples <= 0) {
        prof.ok = false;
        prof.error = "Folded stack profile contains zero samples";
        return prof;
    }
    prof.ok = true;
    return prof;
}

struct FrameDelta {
    std::string frame;
    int64_t base_samples = 0;
    int64_t head_samples = 0;
    int64_t delta_samples = 0;
    int64_t delta_bps_of_base = 0;
};

struct DiffGateReport {
    bool ok = false;
    int64_t verdict = -331001;
    std::string verdict_name = "SF_ERR_PARSE_INVALID";
    int64_t base_total = 0;
    int64_t head_total = 0;
    int64_t total_delta = 0;
    int64_t total_delta_bps = 0;
    int64_t max_regression_bps = 500;
    int64_t worst_frame_delta_bps = 0;
    std::string worst_frame;
    std::string detail;
    std::vector<FrameDelta> top_deltas;
};

inline DiffGateReport evaluate_folded_diff(
    const std::string& base_text,
    const std::string& head_text,
    int64_t max_regression_bps
) {
    DiffGateReport rep{};
    rep.max_regression_bps = std::clamp<int64_t>(max_regression_bps, 0LL, 100000LL);

    const auto bp = parse_folded_stacks_text(base_text);
    const auto hp = parse_folded_stacks_text(head_text);
    if (!bp.ok || !hp.ok) {
        const int64_t parse_ok_flag = 0;
        rep.verdict = Aegis::Quant::sf_eval_diff_regression_gate(0, 0, rep.max_regression_bps, 0, parse_ok_flag);
        rep.verdict_name = gate_verdict_name(rep.verdict);
        rep.ok = false;
        rep.detail = !bp.ok ? ("Base profile error: " + bp.error) : ("Head profile error: " + hp.error);
        return rep;
    }

    rep.base_total = std::min<int64_t>(bp.total_samples, 1000000000000LL);
    rep.head_total = std::min<int64_t>(hp.total_samples, 1000000000000LL);
    rep.total_delta = rep.head_total - rep.base_total;
    rep.total_delta_bps = (rep.base_total > 0) ? ((rep.total_delta * 10000LL) / rep.base_total) : 0;

    std::map<std::string, bool> all_frames;
    for (const auto& [k, _] : bp.inclusive_frames) all_frames[k] = true;
    for (const auto& [k, _] : hp.inclusive_frames) all_frames[k] = true;

    std::vector<FrameDelta> deltas;
    deltas.reserve(all_frames.size());
    int64_t worst_bps = -1000000LL;
    std::string worst_name;
    for (const auto& [frame, _] : all_frames) {
        const int64_t bv = bp.inclusive_frames.count(frame) ? bp.inclusive_frames.at(frame) : 0;
        const int64_t hv = hp.inclusive_frames.count(frame) ? hp.inclusive_frames.at(frame) : 0;
        const int64_t dv = hv - bv;
        const int64_t dbps = std::clamp<int64_t>((dv * 10000LL) / rep.base_total, -1000000LL, 1000000LL);
        if (dbps > worst_bps) {
            worst_bps = dbps;
            worst_name = frame;
        }
        deltas.push_back({frame, bv, hv, dv, dbps});
    }
    if (worst_bps < -1000000LL) worst_bps = 0;

    std::sort(deltas.begin(), deltas.end(), [](const FrameDelta& a, const FrameDelta& b) {
        if (std::abs(a.delta_samples) != std::abs(b.delta_samples)) {
            return std::abs(a.delta_samples) > std::abs(b.delta_samples);
        }
        return a.frame < b.frame;
    });
    if (deltas.size() > 16u) deltas.resize(16u);

    rep.worst_frame_delta_bps = worst_bps;
    rep.worst_frame = worst_name;
    rep.top_deltas = std::move(deltas);

    rep.verdict = Aegis::Quant::sf_eval_diff_regression_gate(
        rep.base_total,
        rep.head_total,
        rep.max_regression_bps,
        rep.worst_frame_delta_bps,
        1
    );
    rep.verdict_name = gate_verdict_name(rep.verdict);
    rep.ok = (rep.verdict == 1);
    if (rep.ok) {
        rep.detail = "No CPU or hot-frame regression exceeding threshold";
    } else if (rep.verdict == -331003) {
        rep.detail = "Total sample count regressed above --max-regression-pct budget";
    } else if (rep.verdict == -331004) {
        rep.detail = "Hot frame '" + rep.worst_frame + "' regressed above --max-regression-pct budget";
    } else {
        rep.detail = "Differential gate failed closed";
    }
    return rep;
}

inline std::string render_flamegraph_svg(
    const FoldedProfile& prof,
    const std::string& title = "specula-flame Profile",
    const std::map<std::string, int64_t>* diff_base_frames = nullptr
) {
    // Build rectangular span tree sorted lexicographically by stack path
    struct RectSpan {
        size_t depth = 0;
        double x = 0.0;
        double w = 0.0;
        std::string frame;
        int64_t samples = 0;
        int64_t delta_samples = 0;
    };

    const double width = 1200.0;
    const double pad_x = 12.0;
    const double usable_w = width - 2.0 * pad_x;
    const double row_h = 18.0;
    size_t max_depth = 1;

    std::vector<std::pair<std::vector<std::string>, int64_t>> rows;
    rows.reserve(prof.stacks.size());
    for (const auto& [st, cnt] : prof.stacks) {
        std::vector<std::string> frames;
        size_t pos = 0;
        while (pos <= st.size()) {
            const size_t semi = st.find(';', pos);
            const std::string f = (semi == std::string::npos) ? st.substr(pos) : st.substr(pos, semi - pos);
            if (!f.empty()) frames.push_back(f);
            if (semi == std::string::npos) break;
            pos = semi + 1u;
        }
        if (frames.size() > max_depth) max_depth = frames.size();
        rows.push_back({std::move(frames), cnt});
    }

    // Merge adjacent identical frames at each depth
    std::vector<RectSpan> spans;
    double cur_x = pad_x;
    const double scale = (prof.total_samples > 0) ? (usable_w / static_cast<double>(prof.total_samples)) : 1.0;

    std::vector<RectSpan> active_by_depth;
    for (const auto& [frames, cnt] : rows) {
        const double sw = static_cast<double>(cnt) * scale;
        // Close any active spans that diverge from current stack prefix
        size_t common = 0;
        while (common < active_by_depth.size() && common < frames.size() &&
               active_by_depth[common].frame == frames[common]) {
            active_by_depth[common].w += sw;
            active_by_depth[common].samples += cnt;
            ++common;
        }
        for (size_t d = active_by_depth.size(); d > common; --d) {
            spans.push_back(active_by_depth[d - 1u]);
        }
        active_by_depth.resize(common);
        for (size_t d = common; d < frames.size(); ++d) {
            RectSpan rs{};
            rs.depth = d;
            rs.x = cur_x;
            rs.w = sw;
            rs.frame = frames[d];
            rs.samples = cnt;
            active_by_depth.push_back(std::move(rs));
        }
        cur_x += sw;
    }
    for (auto& rs : active_by_depth) spans.push_back(std::move(rs));

    const double top_header = 44.0;
    const double bottom_pad = 24.0;
    const double height = top_header + static_cast<double>(max_depth + 1u) * row_h + bottom_pad;

    std::ostringstream svg;
    svg << std::fixed << std::setprecision(1);
    svg << "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\"?>\n"
        << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << width << "\" height=\"" << height
        << "\" viewBox=\"0 0 " << width << " " << height << "\">\n"
        << "<rect x=\"0\" y=\"0\" width=\"" << width << "\" height=\"" << height << "\" fill=\"#0f1419\"/>\n"
        << "<text x=\"" << pad_x << "\" y=\"26\" fill=\"#e6edf3\" font-family=\"monospace\" font-size=\"15\" font-weight=\"bold\">"
        << xml_escape(title) << " (total=" << prof.total_samples << " samples)</text>\n";

    // Root bar
    const double root_y = height - bottom_pad - row_h;
    svg << "<g><title>all (" << prof.total_samples << " samples, 100.0%)</title>"
        << "<rect x=\"" << pad_x << "\" y=\"" << root_y << "\" width=\"" << usable_w << "\" height=\"" << (row_h - 1.0)
        << "\" rx=\"2\" fill=\"#30363d\"/>"
        << "<text x=\"" << (pad_x + 4.0) << "\" y=\"" << (root_y + 13.0)
        << "\" fill=\"#e6edf3\" font-family=\"monospace\" font-size=\"11\">all</text></g>\n";

    for (const auto& sp : spans) {
        if (sp.w < 0.8) continue;
        const double y = root_y - static_cast<double>(sp.depth + 1u) * row_h;
        std::string fill = "#e07a38";
        if (diff_base_frames != nullptr) {
            const int64_t head_inc = prof.inclusive_frames.count(sp.frame) ? prof.inclusive_frames.at(sp.frame) : sp.samples;
            const int64_t base_inc = diff_base_frames->count(sp.frame) ? diff_base_frames->at(sp.frame) : 0;
            const int64_t diff = head_inc - base_inc;
            if (diff > 0) {
                const double ratio = std::min(1.0, static_cast<double>(diff) / std::max(1.0, static_cast<double>(prof.total_samples) * 0.25));
                const int g = static_cast<int>(170.0 - 120.0 * ratio);
                const int b = static_cast<int>(170.0 - 125.0 * ratio);
                std::ostringstream col;
                col << "rgb(235," << g << "," << b << ")";
                fill = col.str();
            } else if (diff < 0) {
                const double ratio = std::min(1.0, static_cast<double>(-diff) / std::max(1.0, static_cast<double>(prof.total_samples) * 0.25));
                const int r = static_cast<int>(165.0 - 115.0 * ratio);
                const int g = static_cast<int>(190.0 - 70.0 * ratio);
                std::ostringstream col;
                col << "rgb(" << r << "," << g << ",240)";
                fill = col.str();
            } else {
                fill = "#6e7681";
            }
        } else {
            uint32_t h = 2166136261u;
            for (unsigned char c : sp.frame) h = (h ^ c) * 16777619u;
            const int r = 210 + static_cast<int>(h % 40u);
            const int g = 90 + static_cast<int>((h >> 8u) % 90u);
            const int b = 35 + static_cast<int>((h >> 16u) % 45u);
            std::ostringstream col;
            col << "rgb(" << r << "," << g << "," << b << ")";
            fill = col.str();
        }
        const double pct = (prof.total_samples > 0)
                               ? (100.0 * static_cast<double>(sp.samples) / static_cast<double>(prof.total_samples))
                               : 0.0;
        svg << "<g><title>" << xml_escape(sp.frame) << " (" << sp.samples << " samples, " << pct << "%)</title>"
            << "<rect x=\"" << sp.x << "\" y=\"" << y << "\" width=\"" << sp.w << "\" height=\"" << (row_h - 1.0)
            << "\" rx=\"2\" fill=\"" << fill << "\"/>";
        if (sp.w >= 36.0) {
            const size_t max_chars = static_cast<size_t>((sp.w - 6.0) / 6.8);
            std::string lbl = sp.frame;
            if (lbl.size() > max_chars && max_chars > 2u) {
                lbl = lbl.substr(0, max_chars - 2u) + "..";
            }
            svg << "<text x=\"" << (sp.x + 3.0) << "\" y=\"" << (y + 13.0)
                << "\" fill=\"#0d1117\" font-family=\"monospace\" font-size=\"11\">"
                << xml_escape(lbl) << "</text>";
        }
        svg << "</g>\n";
    }
    svg << "</svg>\n";
    return svg.str();
}

inline std::string serialize_diff_json(const DiffGateReport& r) {
    std::ostringstream oss;
    oss << "{\"ok\":" << (r.ok ? "true" : "false")
        << ",\"tool\":\"specula-flame\""
        << ",\"version\":\"" << kVersion << "\""
        << ",\"verdict\":" << r.verdict
        << ",\"verdictName\":\"" << r.verdict_name << "\""
        << ",\"baseTotalSamples\":" << r.base_total
        << ",\"headTotalSamples\":" << r.head_total
        << ",\"totalDeltaSamples\":" << r.total_delta
        << ",\"totalDeltaBps\":" << r.total_delta_bps
        << ",\"maxRegressionBps\":" << r.max_regression_bps
        << ",\"worstFrame\":\"" << json_escape(r.worst_frame) << "\""
        << ",\"worstFrameDeltaBps\":" << r.worst_frame_delta_bps
        << ",\"detail\":\"" << json_escape(r.detail) << "\""
        << ",\"topDeltas\":[";
    for (size_t i = 0; i < r.top_deltas.size(); ++i) {
        if (i > 0) oss << ",";
        const auto& d = r.top_deltas[i];
        oss << "{\"frame\":\"" << json_escape(d.frame) << "\""
            << ",\"baseSamples\":" << d.base_samples
            << ",\"headSamples\":" << d.head_samples
            << ",\"deltaSamples\":" << d.delta_samples
            << ",\"deltaBps\":" << d.delta_bps_of_base << "}";
    }
    oss << "]}";
    return oss.str();
}

inline std::string serialize_diff_sarif(const DiffGateReport& r, const std::string& head_path) {
    std::ostringstream oss;
    oss << "{\"$schema\":\"https://json.schemastore.org/sarif-2.1.0.json\",\"version\":\"2.1.0\",\"runs\":[{"
        << "\"tool\":{\"driver\":{\"name\":\"specula-flame\",\"version\":\"" << kVersion
        << "\",\"informationUri\":\"https://github.com/aventine-labs/specula-flame\",\"rules\":["
        << "{\"id\":\"SF-REG-TOTAL\",\"shortDescription\":{\"text\":\"Total CPU/sample profile regression exceeded PR budget\"}},"
        << "{\"id\":\"SF-REG-HOTFRAME\",\"shortDescription\":{\"text\":\"Single hot frame regressed above PR budget\"}},"
        << "{\"id\":\"SF-PARSE-ERR\",\"shortDescription\":{\"text\":\"Malformed or empty folded-stack profile\"}}"
        << "]}},\"results\":[";
    if (!r.ok) {
        const char* rule_id = (r.verdict == -331003) ? "SF-REG-TOTAL"
                            : (r.verdict == -331004 ? "SF-REG-HOTFRAME" : "SF-PARSE-ERR");
        oss << "{\"ruleId\":\"" << rule_id << "\",\"level\":\"error\",\"message\":{\"text\":\""
            << json_escape(r.detail + " (verdict=" + std::to_string(r.verdict) +
                           ", totalDeltaBps=" + std::to_string(r.total_delta_bps) +
                           ", worstFrameDeltaBps=" + std::to_string(r.worst_frame_delta_bps) + ")")
            << "\"},\"locations\":[{\"physicalLocation\":{\"artifactLocation\":{\"uri\":\""
            << json_escape(head_path) << "\"}}}]}";
    }
    oss << "]}]}\n";
    return oss.str();
}

} // namespace Aegis::SpeculaFlame

#endif // SPECULA_FLAME_ENGINE_HPP_INCLUDED

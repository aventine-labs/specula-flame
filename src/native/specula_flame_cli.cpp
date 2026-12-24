// @doc_ref: DOC-117 | @work_order: AL-DEV-1041
// ==============================================================================
// SPECULA-FLAME STANDALONE CLI (`bin/specula-flame`)
// Strict Rule 6: Zero em-dashes and zero en-dashes.
// ==============================================================================

#include "../../include/specula_flame_engine.hpp"

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

bool read_file_str(const std::string& p, std::string& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

bool write_file_str(const std::string& p, const std::string& data) {
    std::ofstream f(p, std::ios::binary);
    if (!f) return false;
    f << data;
    return f.good();
}

void print_usage() {
    std::cout << "specula-flame " << Aegis::SpeculaFlame::kVersion
              << " - Zero-Dependency Linux PMU Profiler, 128B False-Sharing Crucible & Differential Flamegraph Gate\n"
              << "Usage:\n"
              << "  specula-flame crucible [--iters <N>] [--max-penalty-pct <P>] [--strict] [--json]\n"
              << "  specula-flame stat [--json] -- <command> [args...]\n"
              << "  specula-flame diff --base <a.folded> --head <b.folded> [--max-regression-pct <P>] [--svg <diff.svg>] [--sarif <out.sarif>] [--json]\n"
              << "  specula-flame flamegraph <profile.folded> --svg <out.svg> [--title <text>] [--json]\n"
              << "  specula-flame --version\n";
}

} // namespace

int main(int argc, char** argv) {
    using namespace Aegis::SpeculaFlame;
    if (argc < 2) {
        print_usage();
        return 2;
    }
    const std::string cmd = argv[1];
    if (cmd == "--version" || cmd == "-v" || cmd == "version") {
        std::cout << "specula-flame " << kVersion << "\n";
        return 0;
    }
    if (cmd == "--help" || cmd == "-h" || cmd == "help") {
        print_usage();
        return 0;
    }

    if (cmd == "crucible") {
        uint64_t iters = 2000000ULL;
        double max_penalty_pct = 15.0;
        bool want_json = false;
        bool strict = false;
        for (int i = 2; i < argc; ++i) {
            const std::string a = argv[i];
            if (a == "--iters" && i + 1 < argc) iters = std::strtoull(argv[++i], nullptr, 10);
            else if (a == "--max-penalty-pct" && i + 1 < argc) max_penalty_pct = std::strtod(argv[++i], nullptr);
            else if (a == "--json") want_json = true;
            else if (a == "--strict") strict = true;
        }
        const int64_t max_bps = static_cast<int64_t>(std::llround(max_penalty_pct * 100.0));
        const auto rep = run_false_sharing_crucible(iters, max_bps);
        if (want_json) {
            std::cout << serialize_crucible_json(rep) << "\n";
        } else {
            std::cout << std::fixed << std::setprecision(2)
                      << "specula-flame 8B / 64B / 128B False-Sharing Crucible (hwThreads=" << rep.hw_threads
                      << ", pmuMode=" << rep.pmu_mode << ")\n"
                      << "  [1] packed_8b    (stride   8 B): " << rep.packed_8b.ns_per_op << " ns/op\n"
                      << "  [2] alignas_64b  (stride  64 B): " << rep.padded_64b.ns_per_op << " ns/op\n"
                      << "  [3] alignas_128b (stride 128 B): " << rep.isolated_128b.ns_per_op << " ns/op\n"
                      << "  Speedup (128B vs  8B): " << rep.speedup_128_over_8 << "x\n"
                      << "  Speedup (128B vs 64B): " << rep.speedup_128_over_64 << "x"
                      << " (64B penalty=" << rep.penalty_64_vs_128_bps << " bps, gate=" << rep.gate_verdict_name << ")\n";
        }
        if (strict && rep.gate_verdict != 1) return 2;
        return 0;
    }

    if (cmd == "stat") {
        bool want_json = false;
        std::vector<std::string> child_args;
        bool seen_sep = false;
        for (int i = 2; i < argc; ++i) {
            const std::string a = argv[i];
            if (!seen_sep && a == "--json") {
                want_json = true;
            } else if (!seen_sep && a == "--") {
                seen_sep = true;
            } else {
                seen_sep = true;
                child_args.push_back(a);
            }
        }
        if (child_args.empty()) {
            std::cerr << "Usage: specula-flame stat [--json] -- <command> [args...]\n";
            return 2;
        }
        const auto s = profile_command_stat(child_args);
        if (want_json) {
            std::cout << serialize_stat_json(s, child_args) << "\n";
        } else {
            std::cout << std::fixed << std::setprecision(3)
                      << "specula-flame stat (exit=" << s.child_exit_code << ", pmuMode=" << s.pmu_mode << ")\n"
                      << "  wall_ms=" << (static_cast<double>(s.wall_ns) / 1e6)
                      << " user_us=" << s.user_us << " sys_us=" << s.sys_us
                      << " max_rss_kb=" << s.max_rss_kb << "\n";
            if (s.pmu_available) {
                std::cout << "  cycles=" << s.cycles << " instructions=" << s.instructions
                          << " ipc=" << s.ipc << " cache_misses=" << s.cache_misses
                          << " (" << s.cache_miss_pct << "%)\n";
            }
        }
        return s.child_exit_code;
    }

    if (cmd == "diff") {
        std::string base_path, head_path, svg_out, sarif_out;
        double max_reg_pct = 5.0;
        bool want_json = false;
        for (int i = 2; i < argc; ++i) {
            const std::string a = argv[i];
            if (a == "--base" && i + 1 < argc) base_path = argv[++i];
            else if (a == "--head" && i + 1 < argc) head_path = argv[++i];
            else if (a == "--max-regression-pct" && i + 1 < argc) max_reg_pct = std::strtod(argv[++i], nullptr);
            else if (a == "--svg" && i + 1 < argc) svg_out = argv[++i];
            else if (a == "--sarif" && i + 1 < argc) sarif_out = argv[++i];
            else if (a == "--json") want_json = true;
        }
        if (base_path.empty() || head_path.empty()) {
            std::cerr << "Usage: specula-flame diff --base <a.folded> --head <b.folded> [--max-regression-pct <P>] [--svg <diff.svg>] [--sarif <out.sarif>] [--json]\n";
            return 2;
        }
        std::string base_txt, head_txt;
        if (!read_file_str(base_path, base_txt) || !read_file_str(head_path, head_txt)) {
            std::cout << "{\"ok\":false,\"verdict\":-331001,\"verdictName\":\"SF_ERR_PARSE_INVALID\",\"detail\":\"Cannot read --base or --head profile file\"}\n";
            return 2;
        }
        const int64_t max_bps = static_cast<int64_t>(std::llround(max_reg_pct * 100.0));
        const auto rep = evaluate_folded_diff(base_txt, head_txt, max_bps);
        if (!svg_out.empty()) {
            const auto bp = parse_folded_stacks_text(base_txt);
            const auto hp = parse_folded_stacks_text(head_txt);
            if (bp.ok && hp.ok) {
                const std::string svg = render_flamegraph_svg(
                    hp,
                    "specula-flame Differential Profile (Red=Regression, Blue=Faster)",
                    &bp.inclusive_frames
                );
                write_file_str(svg_out, svg);
            }
        }
        if (!sarif_out.empty()) {
            write_file_str(sarif_out, serialize_diff_sarif(rep, head_path));
        }
        if (want_json) {
            std::cout << serialize_diff_json(rep) << "\n";
        } else {
            std::cout << "specula-flame diff: " << rep.verdict_name << " (" << rep.verdict << ")\n"
                      << "  base=" << rep.base_total << " head=" << rep.head_total
                      << " totalDeltaBps=" << rep.total_delta_bps
                      << " worstFrame=" << rep.worst_frame
                      << " (" << rep.worst_frame_delta_bps << " bps, budget=" << rep.max_regression_bps << " bps)\n";
        }
        return rep.ok ? 0 : 2;
    }

    if (cmd == "flamegraph") {
        std::string in_path, svg_out;
        std::string title = "specula-flame Profile";
        bool want_json = false;
        for (int i = 2; i < argc; ++i) {
            const std::string a = argv[i];
            if (a == "--svg" && i + 1 < argc) svg_out = argv[++i];
            else if (a == "--title" && i + 1 < argc) title = argv[++i];
            else if (a == "--json") want_json = true;
            else if (!a.empty() && a[0] != '-' && in_path.empty()) in_path = a;
        }
        if (in_path.empty() || svg_out.empty()) {
            std::cerr << "Usage: specula-flame flamegraph <profile.folded> --svg <out.svg> [--title <text>] [--json]\n";
            return 2;
        }
        std::string txt;
        if (!read_file_str(in_path, txt)) {
            std::cout << "{\"ok\":false,\"verdict\":-331001,\"detail\":\"Cannot read folded profile\"}\n";
            return 2;
        }
        const auto prof = parse_folded_stacks_text(txt);
        if (!prof.ok) {
            std::cout << "{\"ok\":false,\"verdict\":-331001,\"detail\":\"" << json_escape(prof.error) << "\"}\n";
            return 2;
        }
        const std::string svg = render_flamegraph_svg(prof, title, nullptr);
        if (!write_file_str(svg_out, svg)) {
            std::cout << "{\"ok\":false,\"verdict\":-331001,\"detail\":\"Cannot write SVG output\"}\n";
            return 2;
        }
        if (want_json) {
            std::cout << "{\"ok\":true,\"tool\":\"specula-flame\",\"totalSamples\":" << prof.total_samples
                      << ",\"uniqueStacks\":" << prof.stacks.size()
                      << ",\"svgBytes\":" << svg.size()
                      << ",\"svgPath\":\"" << json_escape(svg_out) << "\"}\n";
        } else {
            std::cout << "Wrote zero-JS SVG flamegraph (" << svg.size() << " bytes) to " << svg_out << "\n";
        }
        return 0;
    }

    print_usage();
    return 2;
}

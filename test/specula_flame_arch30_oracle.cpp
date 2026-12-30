// @doc_ref: DOC-117 | @work_order: AL-DEV-1041
// ==============================================================================
// INDEPENDENT ARCH-30 6-MUTANT ORACLE FOR SPECULA-FLAME v0.1.0
// Zero shared parsing code for CLI invocations: runs `./bin/specula-flame` as a
// black-box process AND verifies 5,000 differential vectors against the
// Z3-verified Facility 331 `.aeg` gate kernel.
//
// Mutants verified:
//   M-SF-1: Clean improved folded stacks -> PASS (exit 0, valid zero-JS SVG & SARIF)
//   M-SF-2: Total sample regression (>5%) -> FAIL CLOSED (exit 2, -331003, SARIF error)
//   M-SF-3: Hidden hot-frame regression under flat total -> FAIL CLOSED (exit 2, -331004)
//   M-SF-4: Malformed folded stack input -> FAIL CLOSED (exit 2, -331001)
//   M-SF-5: Live 8B/64B/128B crucible + `stat -- /bin/true` real execution telemetry
//   M-SF-6: 5,000 differential vectors verifying bit-exact parity with Facility 331 kernel
//
// Strict Rule 6: Zero em-dashes and zero en-dashes.
// ==============================================================================

#include "../include/specula_flame_gate_kernel.hpp"

#include <sys/wait.h>
#include <unistd.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

struct CmdOut {
    int exit_code = -1;
    std::string stdout_text;
};

CmdOut run_cmd(const std::string& cmd) {
    CmdOut res{};
    FILE* fp = popen((cmd + " 2>&1").c_str(), "r");
    if (!fp) return res;
    char buf[4096];
    while (std::fgets(buf, sizeof(buf), fp) != nullptr) res.stdout_text.append(buf);
    const int st = pclose(fp);
    res.exit_code = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    return res;
}

void write_text(const std::filesystem::path& p, const std::string& s) {
    std::ofstream ofs(p, std::ios::binary);
    ofs << s;
}

std::string read_text(const std::filesystem::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return ss.str();
}

bool expect(bool cond, const std::string& msg, const std::string& detail = "") {
    if (!cond) {
        std::cerr << "[FAIL] " << msg;
        if (!detail.empty()) std::cerr << "\n  output: " << detail;
        std::cerr << "\n";
        return false;
    }
    return true;
}

int64_t ref_diff_gate(int64_t base_t, int64_t head_t, int64_t max_bps, int64_t worst_bps, int64_t parse_ok) {
    if (parse_ok != 1) return -331001;
    if (base_t <= 0) return -331002;
    if ((head_t - base_t) * 10000LL > base_t * max_bps) return -331003;
    if (worst_bps > max_bps) return -331004;
    return 1;
}

int64_t ref_fs_gate(int64_t p64, int64_t p128, int64_t max_bps) {
    if ((p64 - p128) * 10000LL > p128 * max_bps) return -331005;
    return 1;
}

} // namespace

int main(int argc, char** argv) {
    const std::string bin = (argc > 1) ? argv[1] : "./bin/specula-flame";
    const std::filesystem::path tmp =
        std::filesystem::temp_directory_path() /
        ("specula_flame_oracle_" + std::to_string(static_cast<long>(getpid())));
    std::error_code ec;
    std::filesystem::remove_all(tmp, ec);
    std::filesystem::create_directories(tmp, ec);

    const std::string base_folded =
        "main;parse_json;tokenize 400\n"
        "main;parse_json;decode_utf8 200\n"
        "main;crypto;sha256_block 400\n";

    const auto base_p = tmp / "base.folded";
    write_text(base_p, base_folded);

    bool ok = true;

    // M-SF-1: Clean improved head profile + zero-JS differential SVG + empty-results SARIF
    {
        const std::string faster_folded =
            "main;parse_json;tokenize 360\n"
            "main;parse_json;decode_utf8 190\n"
            "main;crypto;sha256_block 400\n";
        const auto head_p = tmp / "faster.folded";
        const auto svg_p = tmp / "diff_ok.svg";
        const auto sarif_p = tmp / "diff_ok.sarif";
        write_text(head_p, faster_folded);

        const auto r = run_cmd(
            bin + " diff --base " + base_p.string() + " --head " + head_p.string() +
            " --max-regression-pct 5.0 --svg " + svg_p.string() +
            " --sarif " + sarif_p.string() + " --json"
        );
        const std::string svg_txt = read_text(svg_p);
        const std::string sarif_txt = read_text(sarif_p);
        const bool pass =
            expect(r.exit_code == 0, "M-SF-1 exit == 0", r.stdout_text) &&
            expect(r.stdout_text.find("\"ok\":true") != std::string::npos, "M-SF-1 ok:true", r.stdout_text) &&
            expect(r.stdout_text.find("\"verdict\":1") != std::string::npos, "M-SF-1 verdict:1", r.stdout_text) &&
            expect(svg_txt.find("<svg ") != std::string::npos, "M-SF-1 valid SVG", svg_txt) &&
            expect(svg_txt.find("<script") == std::string::npos, "M-SF-1 zero-JS SVG", svg_txt) &&
            expect(sarif_txt.find("\"version\":\"2.1.0\"") != std::string::npos, "M-SF-1 SARIF 2.1.0", sarif_txt) &&
            expect(sarif_txt.find("\"results\":[]") != std::string::npos, "M-SF-1 zero SARIF errors", sarif_txt);
        ok = ok && pass;
        if (pass) std::cout << "[PASS] M-SF-1: Clean differential profile + zero-JS SVG + SARIF 2.1.0 verified\n";
    }

    // M-SF-2: Total regression (+15% > 5%) fails closed (-331003) + SARIF SF-REG-TOTAL
    {
        const std::string slower_folded =
            "main;parse_json;tokenize 550\n"
            "main;parse_json;decode_utf8 200\n"
            "main;crypto;sha256_block 400\n";
        const auto head_p = tmp / "slower.folded";
        const auto sarif_p = tmp / "diff_reg.sarif";
        write_text(head_p, slower_folded);

        const auto r = run_cmd(
            bin + " diff --base " + base_p.string() + " --head " + head_p.string() +
            " --max-regression-pct 5.0 --sarif " + sarif_p.string() + " --json"
        );
        const std::string sarif_txt = read_text(sarif_p);
        const bool pass =
            expect(r.exit_code == 2, "M-SF-2 exit == 2", r.stdout_text) &&
            expect(r.stdout_text.find("\"verdict\":-331003") != std::string::npos, "M-SF-2 verdict:-331003", r.stdout_text) &&
            expect(sarif_txt.find("\"SF-REG-TOTAL\"") != std::string::npos, "M-SF-2 SARIF SF-REG-TOTAL", sarif_txt);
        ok = ok && pass;
        if (pass) std::cout << "[PASS] M-SF-2: Total sample regression failed closed (-331003) + SARIF error\n";
    }

    // M-SF-3: Hidden hot-frame regression (+12% on sha256_block while total stays flat 1000->1000)
    {
        const std::string hidden_reg =
            "main;parse_json;tokenize 280\n"
            "main;parse_json;decode_utf8 200\n"
            "main;crypto;sha256_block 520\n";
        const auto head_p = tmp / "hidden_reg.folded";
        write_text(head_p, hidden_reg);

        const auto r = run_cmd(
            bin + " diff --base " + base_p.string() + " --head " + head_p.string() +
            " --max-regression-pct 5.0 --json"
        );
        const bool pass =
            expect(r.exit_code == 2, "M-SF-3 exit == 2", r.stdout_text) &&
            expect(r.stdout_text.find("\"verdict\":-331004") != std::string::npos, "M-SF-3 verdict:-331004", r.stdout_text);
        ok = ok && pass;
        if (pass) std::cout << "[PASS] M-SF-3: Hidden hot-frame regression under flat total failed closed (-331004)\n";
    }

    // M-SF-4: Malformed folded stack fails closed (-331001)
    {
        const auto bad_p = tmp / "corrupt.folded";
        write_text(bad_p, "main;broken_stack not_a_number\n");
        const auto r = run_cmd(
            bin + " diff --base " + base_p.string() + " --head " + bad_p.string() + " --json"
        );
        const bool pass =
            expect(r.exit_code == 2, "M-SF-4 exit == 2", r.stdout_text) &&
            expect(r.stdout_text.find("\"verdict\":-331001") != std::string::npos, "M-SF-4 verdict:-331001", r.stdout_text);
        ok = ok && pass;
        if (pass) std::cout << "[PASS] M-SF-4: Malformed folded stack failed closed (-331001)\n";
    }

    // M-SF-5: Live 8B/64B/128B false-sharing crucible + `stat -- /usr/bin/true` + `flamegraph` SVG
    {
        const auto rc = run_cmd(bin + " crucible --iters 200000 --json");
        const auto rs = run_cmd(bin + " stat --json -- /usr/bin/true");
        const auto fg_svg = tmp / "single.svg";
        const auto rf = run_cmd(bin + " flamegraph " + base_p.string() + " --svg " + fg_svg.string() + " --json");
        const std::string fg_txt = read_text(fg_svg);
        const bool pass =
            expect(rc.exit_code == 0, "M-SF-5a crucible exit == 0", rc.stdout_text) &&
            expect(rc.stdout_text.find("\"packed_8b\"") != std::string::npos, "M-SF-5a packed_8b", rc.stdout_text) &&
            expect(rc.stdout_text.find("\"alignas_64b\"") != std::string::npos, "M-SF-5a alignas_64b", rc.stdout_text) &&
            expect(rc.stdout_text.find("\"alignas_128b\"") != std::string::npos, "M-SF-5a alignas_128b", rc.stdout_text) &&
            expect(rs.exit_code == 0, "M-SF-5b stat exit == 0", rs.stdout_text) &&
            expect(rs.stdout_text.find("\"wallNs\":") != std::string::npos, "M-SF-5b wallNs", rs.stdout_text) &&
            expect(rf.exit_code == 0, "M-SF-5c flamegraph exit == 0", rf.stdout_text) &&
            expect(fg_txt.find("<svg ") != std::string::npos && fg_txt.find("<script") == std::string::npos, "M-SF-5c zero-JS SVG", fg_txt);
        ok = ok && pass;
        if (pass) std::cout << "[PASS] M-SF-5: Live 8B/64B/128B crucible, stat subprocess profiler, and flamegraph SVG verified\n";
    }

    // M-SF-6: 5,000 differential vectors verifying bit-exact parity against Z3-proved Facility 331 kernel
    {
        uint64_t rng = 0x51EC01AF1A3E2026ULL;
        auto next_u64 = [&]() -> uint64_t {
            rng ^= rng >> 12;
            rng ^= rng << 25;
            rng ^= rng >> 27;
            return rng * 2685821657736338717ULL;
        };
        size_t mismatches = 0;
        for (size_t i = 0; i < 5000u; ++i) {
            const int64_t parse_ok = (i % 19u == 0u) ? 0 : 1;
            const int64_t base_t = (i % 23u == 0u) ? 0 : static_cast<int64_t>(1 + (next_u64() % 1000000ULL));
            const int64_t head_t = static_cast<int64_t>(next_u64() % 1200000ULL);
            const int64_t max_bps = static_cast<int64_t>(next_u64() % 3000ULL);
            const int64_t worst_bps = static_cast<int64_t>(next_u64() % 5000ULL) - 1000LL;
            const int64_t got1 = Aegis::Quant::sf_eval_diff_regression_gate(base_t, head_t, max_bps, worst_bps, parse_ok);
            const int64_t exp1 = ref_diff_gate(base_t, head_t, max_bps, worst_bps, parse_ok);
            if (got1 != exp1) ++mismatches;

            const int64_t p8 = static_cast<int64_t>(1 + (next_u64() % 10000ULL));
            const int64_t p64 = static_cast<int64_t>(1 + (next_u64() % 10000ULL));
            const int64_t p128 = static_cast<int64_t>(1 + (next_u64() % 10000ULL));
            const int64_t got2 = Aegis::Quant::sf_eval_false_sharing_gate(p8, p64, p128, max_bps);
            const int64_t exp2 = ref_fs_gate(p64, p128, max_bps);
            if (got2 != exp2) ++mismatches;
        }
        const bool pass = expect(mismatches == 0u, "M-SF-6 zero differential mismatches");
        ok = ok && pass;
        if (pass) std::cout << "[PASS] M-SF-6: 5,000 differential vectors matched Z3-verified Facility 331 kernel 100%\n";
    }

    std::filesystem::remove_all(tmp, ec);
    if (!ok) {
        std::cerr << "SPECULA-FLAME v0.1.0 ORACLE FAILED.\n";
        return 1;
    }
    std::cout << "ALL 6/6 SPECULA-FLAME v0.1.0 MUTANT ORACLES PASSED.\n";
    return 0;
}

#!/usr/bin/env python3
"""Generate Figures 1 and 2 of paper/main.tex as pure vector PDFs.

Run from the repository root:

    python3 paper/make_figures.py          # writes paper/figures/*.pdf
    python3 paper/make_figures.py --png    # also writes 300-DPI PNG previews

Every plotted value is read from the repository receipts:

    validation/validation_25draw_results.json   25 fixed-seed KVM draws (Figure 1a)
    validation/validation_25draw_seeds.json     seed manifest for the same 25 draws
    patches/new_files/leapfrog_data/a2_hard_steps.txt   138-tick width table (Figure 2a)
    patches/new_files/leapfrog_data/a2_hard_anch.txt    138-tick anchor table (Figure 2a)
    SHA256SUMS                                  digests of the four files above

The check functions recompute every count, statistic, score, and binomial limit that the
paper prints and stop the run on any disagreement. Figures are drawn at their placed width
(6.50 in) with 8.5 pt Liberation Sans text, so labels print at true size.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
from matplotlib import font_manager  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "paper" / "figures"
RESULTS_PATH = ROOT / "validation" / "validation_25draw_results.json"
SEEDS_PATH = ROOT / "validation" / "validation_25draw_seeds.json"
STEPS_PATH = ROOT / "patches" / "new_files" / "leapfrog_data" / "a2_hard_steps.txt"
ANCH_PATH = ROOT / "patches" / "new_files" / "leapfrog_data" / "a2_hard_anch.txt"
SUMS_PATH = ROOT / "SHA256SUMS"

WIDTH = 6.50  # inches: US Letter with 1 in side margins

BLACK = "#000000"
GRID = "#5a6772"
# Okabe-Ito colors
BLUE = "#0072B2"
SKY = "#56B4E9"
ORANGE = "#E69F00"
VERMILLION = "#D55E00"
GREEN = "#009E73"
PURPLE = "#CC79A7"

# Numbers printed in paper/main.tex (Tables 1, 3, 5, 6 and the text of Sections 4.1 and 6).
OPS_SHA256 = "620f32334ba86293fcd755f66d555b2496893a30538783312f6cf6be56910579"
PAPER_QUBITS = 1306
PAPER_BITS = 2015
PAPER_OPS = 12_756_958
PAPER_SHOTS_PER_DRAW = 102_400
PAPER_DRAWS = 25
PAPER_KVM_SHOTS = 2_560_000
PAPER_DRAW00 = 829_597.153
PAPER_DRAW00_SCORE = 1_083_453_682
PAPER_MIN = 829_582.500
PAPER_MAX = 829_597.153
PAPER_MEAN = 829_592.570
PAPER_STDEV = 3.181
PAPER_MEAN_SCORE = 1_083_448_458
PAPER_MEAN_OF_ROUNDED_SCORES_RAW = 1_083_447_883.36   # draw_15 raw 829,582.500430 rounds up
PAPER_MEAN_OF_ROUNDED_SCORES_V100 = 1_083_447_831.12  # v1.0.0 half-to-even on 829,582.500
PAPER_OFFICIAL_T = 829_590
PAPER_OFFICIAL_SCORE = 1_083_444_540
PAPER_LEADER_SCORE = 1_174_723_120
PAPER_TOTAL_DISTINCT_SHOTS = 7_693_120

# Build stages: name -> (qubits, average executed CCX+CCZ, score, percent change vs leader)
PAPER_STAGES = {
    "gnuchev (prior #1)": (1360, 863_767, 1_174_723_120, 0.0),
    "opt1 fallback": (1353, 864_512, 1_169_684_736, -0.429),
    "v1": (1302, 821_168, 1_069_160_736, -8.986),
    "v2": (1304, 824_343, 1_074_943_272, -8.494),
    "v3": (1304, 824_640, 1_075_330_560, -8.461),
    "v4": (1306, 829_593, 1_083_448_458, -7.770),
    "finalist (Draw 00)": (1306, 829_597, 1_083_453_682, -7.769),
    "official": (1306, 829_590, 1_083_444_540, -7.770),
}

# Walk census (AUDIT.md Section 4): schedule -> (overflows, walks, tick range)
PAPER_R = 138
PAPER_TRAIN_WALKS = 50_000_000
PAPER_HOLDOUT_WALKS = 100_000_000
PAPER_MARGIN = 4
PAPER_Q62_HI = 126
PAPER_DIV_OVF = 0
PAPER_MUL_OVF = 2
PAPER_MUL_OVF_TICKS = (64, 70)
PAPER_DIV_UB = 3.00e-8
PAPER_MUL_CI = (2.42e-9, 7.22e-8)
PAPER_MUL_UB = 6.30e-8
PAPER_E2E_UB = 3.90e-7
# Analytical non-walk terms (per shot)
PAPER_CHUNK = 4.7e-9
PAPER_FOLDS = 4.0e-9
PAPER_MODULAR_LT = 5e-10
PAPER_SQUARE_LT = 1e-12
PAPER_NONWALK = 9.2e-9
PAPER_HYBRID_POINT = 2.9e-8
PAPER_HYBRID_UB = (1.0e-7, 1.1e-7)
PAPER_GNUCHEV_MODELED = 1.2e-7

plt.rcParams.update({
    "font.family": "sans-serif",
    "font.sans-serif": ["Liberation Sans", "DejaVu Sans"],
    "mathtext.fontset": "custom",
    "mathtext.rm": "Liberation Sans",
    "mathtext.it": "Liberation Sans:italic",
    "mathtext.bf": "Liberation Sans:bold",
    "mathtext.cal": "Liberation Sans",
    "mathtext.sf": "Liberation Sans",
    "mathtext.tt": "DejaVu Sans",
    "mathtext.fallback": None,
    "font.size": 8.5,
    "axes.titlesize": 9,
    "axes.titlepad": 5,
    "axes.labelsize": 8.5,
    "xtick.labelsize": 8.5,
    "ytick.labelsize": 8.5,
    "legend.fontsize": 8.5,
    "text.color": BLACK,
    "axes.edgecolor": BLACK,
    "axes.labelcolor": BLACK,
    "xtick.color": BLACK,
    "ytick.color": BLACK,
    "axes.linewidth": 0.6,
    "xtick.major.width": 0.6,
    "ytick.major.width": 0.6,
    "xtick.major.size": 3,
    "ytick.major.size": 3,
    "axes.spines.top": False,
    "axes.spines.right": False,
    "axes.axisbelow": True,
    "pdf.fonttype": 42,
    "ps.fonttype": 42,
})


def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(f"Receipt check failed: {message}")


def close(a: float, b: float, tolerance: float) -> bool:
    return abs(a - b) <= tolerance + 1e-12


def rel_close(a: float, b: float, rel: float) -> bool:
    return abs(a - b) <= rel * abs(b)


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


# ---------------------------------------------------------------- binomial limits (Clopper-Pearson)
def log_binom_cdf(k: int, n: int, p: float) -> float:
    """log P[X <= k] for X ~ Binomial(n, p), exact via lgamma (small k only)."""
    if p <= 0.0:
        return 0.0
    if p >= 1.0:
        return 0.0 if k >= n else -math.inf
    terms = []
    for i in range(k + 1):
        lt = (math.lgamma(n + 1) - math.lgamma(i + 1) - math.lgamma(n - i + 1)
              + i * math.log(p) + (n - i) * math.log1p(-p))
        terms.append(lt)
    m = max(terms)
    return m + math.log(sum(math.exp(t - m) for t in terms))


def cp_upper(k: int, n: int, alpha: float) -> float:
    """Smallest p with P[X <= k] = alpha (one-sided upper limit at level 1 - alpha)."""
    lo, hi = 0.0, min(1.0, 50.0 * (k + 1) / n)
    for _ in range(200):
        mid = 0.5 * (lo + hi)
        if log_binom_cdf(k, n, mid) > math.log(alpha):
            lo = mid
        else:
            hi = mid
    return 0.5 * (lo + hi)


def cp_lower(k: int, n: int, alpha: float) -> float:
    """Largest p with P[X >= k] = alpha (one-sided lower limit); 0 when k = 0."""
    if k == 0:
        return 0.0
    lo, hi = 0.0, min(1.0, 50.0 * (k + 1) / n)
    for _ in range(200):
        mid = 0.5 * (lo + hi)
        # P[X >= k] = 1 - P[X <= k-1]
        if 1.0 - math.exp(log_binom_cdf(k - 1, n, mid)) < alpha:
            lo = mid
        else:
            hi = mid
    return 0.5 * (lo + hi)


def check_binomial_limits() -> dict[str, float]:
    div_ub = cp_upper(PAPER_DIV_OVF, PAPER_HOLDOUT_WALKS, 0.05)
    mul_ub = cp_upper(PAPER_MUL_OVF, PAPER_HOLDOUT_WALKS, 0.05)
    mul_lo = cp_lower(PAPER_MUL_OVF, PAPER_HOLDOUT_WALKS, 0.025)
    mul_hi = cp_upper(PAPER_MUL_OVF, PAPER_HOLDOUT_WALKS, 0.025)
    e2e_ub = cp_upper(0, PAPER_TOTAL_DISTINCT_SHOTS, 0.05)
    require(rel_close(div_ub, PAPER_DIV_UB, 0.005), f"Q62_DIV one-sided UB {div_ub:.3e} vs {PAPER_DIV_UB:.2e}")
    require(rel_close(mul_ub, PAPER_MUL_UB, 0.005), f"Q62_MUL one-sided UB {mul_ub:.3e} vs {PAPER_MUL_UB:.2e}")
    require(rel_close(mul_lo, PAPER_MUL_CI[0], 0.005), f"Q62_MUL CI lower {mul_lo:.3e} vs {PAPER_MUL_CI[0]:.2e}")
    require(rel_close(mul_hi, PAPER_MUL_CI[1], 0.005), f"Q62_MUL CI upper {mul_hi:.3e} vs {PAPER_MUL_CI[1]:.2e}")
    require(rel_close(e2e_ub, PAPER_E2E_UB, 0.005), f"end-to-end UB {e2e_ub:.3e} vs {PAPER_E2E_UB:.2e}")
    mul_point = PAPER_MUL_OVF / PAPER_HOLDOUT_WALKS
    require(close(PAPER_CHUNK + PAPER_FOLDS + PAPER_MODULAR_LT, PAPER_NONWALK, 1e-10), "non-walk terms sum to 9.2e-9")
    require(close(mul_point + PAPER_NONWALK, PAPER_HYBRID_POINT, 0.05e-8), "hybrid point 2.9e-8")
    require(close(PAPER_DIV_UB + PAPER_MUL_UB + PAPER_NONWALK, PAPER_HYBRID_UB[0], 0.05e-7), "hybrid UB low end 1.0e-7")
    require(close(PAPER_DIV_UB + PAPER_MUL_CI[1] + PAPER_NONWALK, PAPER_HYBRID_UB[1], 0.05e-7), "hybrid UB high end 1.1e-7")
    return {"div_ub": div_ub, "mul_ub": mul_ub, "mul_lo": mul_lo, "mul_hi": mul_hi, "e2e_ub": e2e_ub,
            "mul_point": mul_point}


# ---------------------------------------------------------------- receipts
def check_sums() -> None:
    sums = {}
    for line in SUMS_PATH.read_text(encoding="utf-8").splitlines():
        parts = line.split()
        if len(parts) == 2:
            sums[parts[1]] = parts[0]
    for path in (RESULTS_PATH, SEEDS_PATH, STEPS_PATH, ANCH_PATH):
        rel = path.relative_to(ROOT).as_posix()
        require(rel in sums, f"{rel} listed in SHA256SUMS")
        require(sha256_file(path) == sums[rel], f"{rel} matches SHA256SUMS")


def check_results(data: dict) -> list[tuple[int, float]]:
    require(data["ops_sha256"] == OPS_SHA256, "finalist ops.bin SHA-256")
    require(data["qubits"] == PAPER_QUBITS, "1,306 qubits")
    require(data["classical_bits"] == PAPER_BITS, "2,015 classical bits")
    require(data["emitted_ops"] == PAPER_OPS, "12,756,958 emitted operations")
    require(data["shots_per_draw"] == PAPER_SHOTS_PER_DRAW, "102,400 shots per draw")
    require(data["draws_completed"] == data["draws_passed_000"] == PAPER_DRAWS, "25 of 25 draws pass")
    require(data["total_kvm_shots_000"] == PAPER_DRAWS * PAPER_SHOTS_PER_DRAW == PAPER_KVM_SHOTS, "2,560,000 KVM shots")

    draws = data["draws"]
    require(sorted(draws) == [f"draw_{i:02d}" for i in range(PAPER_DRAWS)], "draw_00 .. draw_24 present")
    values: list[tuple[int, float]] = []
    for i in range(PAPER_DRAWS):
        d = draws[f"draw_{i:02d}"]
        require(d["ok"] == 1, f"draw_{i:02d} ok")
        require(d["qubits"] == PAPER_QUBITS, f"draw_{i:02d} qubits")
        require(d["classical_mismatches"] == d["phase_garbage"] == d["ancilla_garbage"] == 0, f"draw_{i:02d} is 0/0/0")
        values.append((i, float(d["avg_toffoli"])))

    avgs = [v for _, v in values]
    mean = sum(avgs) / len(avgs)
    stdev = math.sqrt(sum((v - mean) ** 2 for v in avgs) / (len(avgs) - 1))
    require(close(values[0][1], PAPER_DRAW00, 1e-6), "Draw 00 average 829,597.153")
    require(close(data["draw_00_avg_toffoli"], PAPER_DRAW00, 1e-6), "Draw 00 field")
    require(close(min(avgs), PAPER_MIN, 1e-6) and min(values, key=lambda t: t[1])[0] == 15, "minimum on draw_15")
    require(close(max(avgs), PAPER_MAX, 1e-6) and max(values, key=lambda t: t[1])[0] == 0, "maximum on draw_00")
    require(close(mean, PAPER_MEAN, 0.0005), f"25-draw mean {mean:.4f}")
    require(close(stdev, PAPER_STDEV, 0.0005), f"25-draw sample stdev {stdev:.4f}")
    require(close(data["mean_avg_toffoli"], PAPER_MEAN, 1e-6), "mean field")
    require(close(data["min_avg_toffoli"], PAPER_MIN, 1e-6) and close(data["max_avg_toffoli"], PAPER_MAX, 1e-6), "min/max fields")

    require(PAPER_QUBITS * round(PAPER_DRAW00) == data["draw_00_score"] == PAPER_DRAW00_SCORE, "Draw 00 score")
    require(PAPER_QUBITS * round(mean) == data["mean_score"] == PAPER_MEAN_SCORE, "score from rounded mean")
    require(PAPER_QUBITS * PAPER_OFFICIAL_T == PAPER_OFFICIAL_SCORE, "official score")
    rounded_half_even = [round(v) for v in avgs]
    rounded_raw = [math.floor(v + 0.5) for v in avgs]  # draw_15 raw value 829,582.500430 rounds up
    mean_v100 = PAPER_QUBITS * sum(rounded_half_even) / len(avgs)
    mean_raw = PAPER_QUBITS * sum(rounded_raw) / len(avgs)
    require(close(mean_v100, PAPER_MEAN_OF_ROUNDED_SCORES_V100, 0.005), f"v1.0.0 mean of rounded scores {mean_v100:.2f}")
    require(close(mean_raw, PAPER_MEAN_OF_ROUNDED_SCORES_RAW, 0.005), f"raw-rounding mean of rounded scores {mean_raw:.2f}")
    return values


def check_seeds(data: dict) -> None:
    require(data["track"] == "point-add-secp256k1-v1", "track name")
    require(data["ops_sha256"] == OPS_SHA256, "seed manifest ops.bin SHA-256")
    require(data["nonce_tail_stripped"] is True, "nonce tail stripped")
    require(data["total_draws"] == PAPER_DRAWS and data["shots_per_draw"] == PAPER_SHOTS_PER_DRAW, "25 draws of 102,400")
    require(data["total_shots"] == PAPER_KVM_SHOTS, "2,560,000 shots")
    draws = data["draws"]
    require([d["draw"] for d in draws] == list(range(PAPER_DRAWS)), "draw indices 0..24")
    require(draws[0]["seed_hex"] == "" and draws[0]["label"] == "commitment-only-default", "Draw 00 is commitment-only")
    seeds = [d["seed_hex"] for d in draws[1:]]
    require(all(re.fullmatch(r"[0-9a-f]{64}", s) for s in seeds), "24 SHA-256-derived seeds")
    require(len(set(seeds)) == 24, "24 distinct seeds")
    require(draws[15]["seed_hex"].startswith("ce7e8788"), "draw_15 seed prefix ce7e8788 (AUDIT.md replay)")


def check_stages() -> None:
    for name, (q, t, score, pct) in PAPER_STAGES.items():
        require(q * t == score, f"{name}: Q x T = score")
        got = 100.0 * (score - PAPER_LEADER_SCORE) / PAPER_LEADER_SCORE
        require(close(got, pct, 0.0006), f"{name}: percent change {got:.4f} vs {pct}")
    require(PAPER_LEADER_SCORE - PAPER_DRAW00_SCORE == 91_269_438, "Draw 00 delta 91,269,438")
    require(PAPER_LEADER_SCORE - PAPER_OFFICIAL_SCORE == 91_278_580, "official delta 91,278,580")
    require(1227 * 721_696 == 885_520_992, "zuiris b4f4db0a76 score")
    require(PAPER_QUBITS - 1227 == 79 and round(PAPER_DRAW00) - 721_696 == 107_901, "hardening cost +79 qubits, +107,901 gates")
    require(close(100.0 * 107_901 / 721_696, 14.95, 0.005), "hardening cost +14.95%")
    require(2_560_000 + 2_569_024 + 2_560_000 + 4_096 == PAPER_TOTAL_DISTINCT_SHOTS, "shot ledger total 7,693,120")


def check_census() -> tuple[list[list[int]], list[int]]:
    lines = STEPS_PATH.read_text(encoding="utf-8").splitlines()
    header = lines[0]
    require(header.startswith("# a2_walk_census:"), "steps header")
    fields = dict(kv.split("=") for kv in header.split()[2:])
    require(int(fields["R"]) == PAPER_R, "R = 138")
    require(int(fields["train"]) == PAPER_TRAIN_WALKS, "training walks 5e7")
    require(int(fields["val"]) == PAPER_HOLDOUT_WALKS, "holdout walks 1e8")
    require(int(fields["margin"]) == PAPER_MARGIN, "margin 4")
    require(int(fields["q62_hi"]) == PAPER_Q62_HI == 6 * ((PAPER_R - 3 - 6) // 6), "q62_hi = 126")
    rows = [[int(x) for x in ln.split()] for ln in lines[1:] if ln.strip()]
    require(len(rows) == PAPER_R and all(len(r) == 5 for r in rows), "138 rows of 5 width columns")
    require(all(0 <= x <= 258 for r in rows for x in r), "width columns within 0..258")
    require(max(max(r) for r in rows) == 258, "widest column reaches the exact 258-bit cap")
    anch = [int(x) for x in ANCH_PATH.read_text(encoding="utf-8").strip().split(",") if x.strip()]
    require(len(anch) == PAPER_R + 12, "150 anchor values (138 active ticks plus 12 trailing padding entries)")
    require(anch[PAPER_R:] == [3] * 12, "12 trailing anchor padding entries equal 3")
    require(all(0 <= a <= 258 for a in anch), "anchor values within 0..258")
    return rows, anch[:PAPER_R]


# ---------------------------------------------------------------- drawing helpers
def add_axes_inches(fig, left: float, bottom: float, width: float, height: float):
    fig_w, fig_h = fig.get_size_inches()
    return fig.add_axes([left / fig_w, bottom / fig_h, width / fig_w, height / fig_h])


def add_grid(ax, axis: str = "y") -> None:
    ax.grid(axis=axis, linestyle="--", linewidth=0.5, color=GRID, alpha=0.35)


def save(fig, name: str, png: bool) -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    pdf_path = OUT / f"{name}.pdf"
    fig.savefig(pdf_path, metadata={"CreationDate": None})
    print(f"Generated {pdf_path.relative_to(ROOT)}")
    if png:
        png_path = OUT / f"{name}.png"
        fig.savefig(png_path, dpi=300)
        print(f"Generated {png_path.relative_to(ROOT)}")
    plt.close(fig)


# ---------------------------------------------------------------- Figure 1
def fig1_draws_and_score(values: list[tuple[int, float]], png: bool) -> None:
    height = 2.95
    fig = plt.figure(figsize=(WIDTH, height))
    avgs = [v for _, v in values]
    mean = sum(avgs) / len(avgs)
    stdev = math.sqrt(sum((v - mean) ** 2 for v in avgs) / (len(avgs) - 1))

    # (a) Per-draw average executed CCX+CCZ.
    ax = add_axes_inches(fig, 0.86, 0.50, 3.10, 1.95)
    ax.axhspan(mean - stdev, mean + stdev, color=SKY, alpha=0.18, linewidth=0, zorder=1)
    h_mean = ax.axhline(mean, color=BLACK, linewidth=0.8, zorder=2, label="mean ± 1 sd")
    h_off = ax.axhline(PAPER_OFFICIAL_T, color=BLACK, linewidth=0.8, linestyle="--", zorder=2,
                       label=f"official {PAPER_OFFICIAL_T:,}")
    xs = [i for i, _ in values]
    ax.plot(xs, avgs, linestyle="none", marker="o", markersize=3.6, markerfacecolor=BLUE,
            markeredgecolor=BLACK, markeredgewidth=0.35, zorder=3)
    (h_d00,) = ax.plot([0], [avgs[0]], linestyle="none", marker="o", markersize=5.0, markerfacecolor=VERMILLION,
                       markeredgecolor=BLACK, markeredgewidth=0.5, zorder=4, label="Draw 00 (headline)")
    (h_d15,) = ax.plot([15], [avgs[15]], linestyle="none", marker="s", markersize=5.0, markerfacecolor=ORANGE,
                       markeredgecolor=BLACK, markeredgewidth=0.5, zorder=4, label="draw_15 (replayed)")
    ax.text(0.9, avgs[0] + 0.35, f"Draw 00: {avgs[0]:,.3f}", ha="left", va="bottom", zorder=5)
    ax.text(15.8, avgs[15], f"draw_15: {avgs[15]:,.3f}", ha="left", va="center", zorder=5)
    ax.legend(handles=[h_d00, h_d15, h_mean, h_off], loc="lower left", frameon=False, handlelength=1.4,
              handletextpad=0.45, labelspacing=0.25, borderaxespad=0.35, borderpad=0)
    ax.set_xlim(-0.8, 24.8)
    ax.set_xticks([0, 4, 8, 12, 16, 20, 24])
    ax.set_ylim(829_580, 829_600)
    yt = [829_580, 829_585, 829_590, 829_595, 829_600]
    ax.set_yticks(yt)
    ax.set_yticklabels([f"{t:,}" for t in yt])
    ax.set_xlabel("Fixed-seed KVM draw (102,400 shots each)")
    ax.set_ylabel("Average executed CCX+CCZ")
    ax.set_title("(a) 25 local draws, all 0/0/0 (2,560,000 shots)")
    add_grid(ax)

    # (b) Qubits against average executed CCX+CCZ with constant-score contours.
    ax = add_axes_inches(fig, 4.72, 0.50, 1.60, 1.95)
    t_grid = [812_000 + 500 * i for i in range(121)]
    for score, color, label in ((PAPER_LEADER_SCORE, BLACK, "S = 1,174,723,120"),
                                (PAPER_DRAW00_SCORE, VERMILLION, "S = 1,083,453,682")):
        ax.plot(t_grid, [score / t for t in t_grid], color=color, linewidth=0.8,
                linestyle="-" if color == BLACK else "--", zorder=2)
    styles = {
        "gnuchev (prior #1)": ("D", BLACK, 4.6),
        "opt1 fallback": ("D", PURPLE, 4.0),
        "v1": ("o", SKY, 4.0),
        "v2": ("o", SKY, 4.0),
        "v3": ("o", SKY, 4.0),
        "v4": ("o", BLUE, 4.0),
        "finalist (Draw 00)": ("o", VERMILLION, 5.0),
        "official": ("s", GREEN, 4.4),
    }
    for name, (q, t, _, _) in PAPER_STAGES.items():
        marker, color, size = styles[name]
        ax.plot([t], [q], linestyle="none", marker=marker, markersize=size, markerfacecolor=color,
                markeredgecolor=BLACK, markeredgewidth=0.4, zorder=4)
    ax.text(863_000, 1356.3, "gnuchev", ha="right", va="top")
    ax.text(863_000, 1350.0, "opt1", ha="right", va="top")
    ax.text(820_300, 1302.0, "v1", ha="right", va="center")
    ax.text(827_000, 1300.6, "v2, v3", ha="center", va="top")
    ax.text(832_500, 1309.2, "v4, finalist,\nofficial", ha="left", va="bottom")
    ax.set_xlim(812_000, 872_000)
    ax.set_xticks([820_000, 840_000, 860_000])
    ax.set_xticklabels(["820k", "840k", "860k"])
    ax.set_ylim(1296, 1366)
    ax.set_yticks([1300, 1320, 1340, 1360])
    ax.set_yticklabels([f"{t:,}" for t in (1300, 1320, 1340, 1360)])
    ax.set_xlabel("Average executed CCX+CCZ")
    ax.set_ylabel("Peak logical qubits")
    ax.set_title("(b) Score position")
    add_grid(ax, "both")
    save(fig, "fig1_draws_and_score", png)


# ---------------------------------------------------------------- Figure 2
def fig2_census_and_error_budget(rows: list[list[int]], anch: list[int], limits: dict[str, float], png: bool) -> None:
    height = 3.25
    fig = plt.figure(figsize=(WIDTH, height))

    # (a) Width envelope and anchor per tick.
    ax = add_axes_inches(fig, 0.62, 0.50, 2.70, 2.25)
    ticks = list(range(len(rows)))
    envelope = [max(r) for r in rows]
    ax.axvspan(0, PAPER_Q62_HI, color=SKY, alpha=0.14, linewidth=0, zorder=1)
    ax.axvspan(36, PAPER_Q62_HI, color=ORANGE, alpha=0.14, linewidth=0, zorder=1)
    ax.plot(ticks, envelope, color=BLUE, linewidth=1.1, zorder=3, label="width envelope")
    ax.plot(ticks, anch, color=ORANGE, linewidth=1.1, zorder=3, label="anchor")
    ovf_y = [envelope[t] for t in PAPER_MUL_OVF_TICKS]
    ax.plot(list(PAPER_MUL_OVF_TICKS), ovf_y, linestyle="none", marker="v", markersize=6.0,
            markerfacecolor=VERMILLION, markeredgecolor=BLACK, markeredgewidth=0.5, zorder=5)
    ax.text(75, ovf_y[0] + 20, "overflow ticks 64, 70\n(2 of $10^8$, Q62_MUL)", ha="left", va="bottom", zorder=6)
    ax.text(2, 12, "Q62_DIV 0..126", ha="left", va="bottom", color=BLACK)
    ax.text(37, 36, "Q62_MUL 36..126", ha="left", va="bottom", color=BLACK)
    ax.set_xlim(0, 137)
    ax.set_xticks([0, 36, 64, 100, 126, 137])
    ax.set_ylim(0, 270)
    ax.set_yticks([0, 50, 100, 150, 200, 250])
    ax.set_xlabel(f"Walk tick (R = {len(rows)})")
    ax.set_ylabel("Signed rail width (bits)")
    ax.set_title("(a) Census tables, $5 \\times 10^7$ training walks")
    ax.legend(loc="upper right", frameon=False, handlelength=1.4, handletextpad=0.5,
              labelspacing=0.3, borderaxespad=0.2, borderpad=0)
    add_grid(ax)

    # (b) Per-shot error terms on a logarithmic axis.
    ax = add_axes_inches(fig, 4.55, 0.50, 1.80, 2.25)
    rows_b = [
        # label, point (None = below the axis floor), (lo, hi) whisker or None, hollow marker at limit
        ("gnuchev modeled", PAPER_GNUCHEV_MODELED, None, None, BLACK),
        ("end-to-end UB\n(0 of 7,693,120)", None, None, limits["e2e_ub"], GREEN),
        ("hybrid estimate", PAPER_HYBRID_POINT, PAPER_HYBRID_UB, None, VERMILLION),
        ("square chains", None, None, PAPER_SQUARE_LT, GRID),
        ("modular folds", None, None, PAPER_MODULAR_LT, GRID),
        ("payload folds", PAPER_FOLDS, None, None, BLUE),
        ("chunk compares", PAPER_CHUNK, None, None, BLUE),
        ("Q62_MUL (2 of $10^8$)", limits["mul_point"], (limits["mul_lo"], limits["mul_hi"]), None, ORANGE),
        ("Q62_DIV (0 of $10^8$)", None, None, limits["div_ub"], SKY),
    ]
    floor = 1e-13
    for y, (label, point, whisker, limit, color) in enumerate(rows_b):
        if point is not None:
            ax.barh(y, point - floor, left=floor, height=0.62, color=color, edgecolor=BLACK, linewidth=0.5, zorder=3)
        if whisker is not None:
            ax.plot(list(whisker), [y, y], color=BLACK, linewidth=0.8, zorder=4)
            for x in whisker:
                ax.plot([x, x], [y - 0.22, y + 0.22], color=BLACK, linewidth=0.8, zorder=4)
        if limit is not None:
            ax.plot([limit], [y], linestyle="none", marker="<", markersize=5.0, markerfacecolor="white",
                    markeredgecolor=color if color != GRID else BLACK, markeredgewidth=0.9, zorder=4)
    ax.set_xscale("log")
    ax.set_xlim(floor, 2e-6)
    ax.set_xticks([1e-12, 1e-10, 1e-8, 1e-6])
    ax.set_xticklabels(["$10^{-12}$", "$10^{-10}$", "$10^{-8}$", "$10^{-6}$"])
    ax.minorticks_off()
    ax.set_yticks(range(len(rows_b)))
    ax.set_yticklabels([r[0] for r in rows_b])
    ax.tick_params(axis="y", length=0)
    ax.set_ylim(-0.6, len(rows_b) - 0.4)
    ax.set_xlabel("Per-shot error")
    ax.set_title("(b) Error budget")
    add_grid(ax, "x")
    save(fig, "fig2_census_and_error_budget", png)


def main() -> None:
    parser = argparse.ArgumentParser(description="Generate the vector figures of paper/main.tex")
    parser.add_argument("--png", action="store_true", help="also write 300-DPI PNG previews")
    args = parser.parse_args()

    for family in ("Liberation Sans", "DejaVu Sans"):
        font_manager.findfont(family, fallback_to_default=False)  # raises ValueError if absent

    check_sums()
    values = check_results(json.loads(RESULTS_PATH.read_text(encoding="utf-8")))
    check_seeds(json.loads(SEEDS_PATH.read_text(encoding="utf-8")))
    check_stages()
    rows, anch = check_census()
    limits = check_binomial_limits()
    print("Receipt checks passed: 25 draws (2,560,000 shots, 0/0/0); 138-tick census tables; "
          "scores, deltas, and Clopper-Pearson limits recomputed")
    fig1_draws_and_score(values, args.png)
    fig2_census_and_error_budget(rows, anch, limits, args.png)


if __name__ == "__main__":
    main()

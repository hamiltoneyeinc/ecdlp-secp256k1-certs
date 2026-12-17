# A Hardened Low-Error Quantum Circuit for `secp256k1` Point Addition (`ECDLP.ai` Track A)

**Author:** Christopher Hamilton, O.D. (ORCID [0009-0007-5367-8615](https://orcid.org/0009-0007-5367-8615); `christopherhamiltonresearch@gmail.com`), Independent Researcher  
**Preprint PDF (14 pages, v1.1.0):** [`paper/main.pdf`](paper/main.pdf) (SHA-256 `4f964035d2bfd14c198a747df4cd822402500485bb45f2bae66a1c96c624ed59`; [LaTeX source](paper/main.tex), [figure script](paper/make_figures.py))  
**Zenodo DOI (`v1.1.0`):** [`10.5281/zenodo.25334733`](https://doi.org/10.5281/zenodo.25334733) (evergreen concept DOI: [`10.5281/zenodo.24637255`](https://doi.org/10.5281/zenodo.24637255); historical `v1.0.0`: [`10.5281/zenodo.24637256`](https://doi.org/10.5281/zenodo.24637256))  
**Live `#1` Receipt:** [`f2b22a43`](https://github.com/ecdlp-contest/ecdlp-point-add/commit/f2b22a43e97aaf9866217da127a5aa50b884d599) (`sub_mx0xvhq1_j3kq2n`) | **Audit:** [AUDIT.md](AUDIT.md) | **Overview:** https://hamiltoneyeinc.github.io/posts/secp256k1-dna-minimizers-ramsey-20261128/

## Abstract
We present a hardened, low-error reversible quantum circuit for mixed affine secp256k1 point addition (P <- P + Q with quantum P and classical Q) under the 102,400-shot private-seed ECDLP.ai benchmark. The circuit ports the 124-tick LFA2 architecture of zuiris (ecdsa.fail commit b4f4db0a76), extends the walk to 138 ticks, and applies the low-error hardening discipline of gnuchev. We isolate and remove four residual sparse-error classes: walk width and parking tails, payload compare and fold headroom, rail-seam compare bypasses, and square carry-chain truncation. All 12 SHA3-bound and empirical tables are disabled, and the inherited 96-operation nonce tail is stripped. The deterministic circuit uses 1,306 peak logical qubits, 2,015 classical bits, and 12,756,958 emitted operations. On commitment-only Draw 00 it executes 829,597.153 Toffoli-class gates on average, for a score of 1,083,453,682, which is 7.769% below the dated snapshot leader. Trusted server-side evaluation on a fresh private seed accepted the circuit as live first place at 829,590 average gates (score 1,083,444,540, 7.770% below the prior leader). Dual-schedule 10^8-walk holdouts observe 0 and 2 overflows on the division and multiplication schedules, giving a hybrid per-shot error estimate near 2.9e-8 with a companion upper bound near 1.1e-7. End-to-end testing observes 0 failures in 7,693,120 distinct shots. A compiler-only Track B study removes 26 Toffoli-class gates and 1,408,260 operations from unmodified b4f4db0a76 and is archived without submission.

## Key Verified Metrics

- **Official live `#1` on `ECDLP.ai` (`2026-11-28 21:59 UTC`, `sub_mx0xvhq1_j3kq2n`):** Accepted and merged by `@trusted-worker` to [`ecdlp-contest/ecdlp-point-add@f2b22a43`](https://github.com/ecdlp-contest/ecdlp-point-add/commit/f2b22a43e97aaf9866217da127a5aa50b884d599) on a fresh private 102,400-shot seed at **`1,306` logical qubits x `829,590` avg executed `CCX+CCZ` = `1,083,444,540`** (**`-91,278,580` / `-7.770%`** below prior `#1` `@gnuchev` `1,174,723,120`). *(Serial Toffoli depth equals count on each seed; the `ECDLP.ai` API displays trusted-worker count `829,590` alongside submitted Draw-00 metadata depth `829,597`.)*

| Metric | Prior `#1` (`@gnuchev` `sub_mvhtk0hd_3ka8qy`) | Local Commitment (`Draw 00`) | **Official Live `#1` (`sub_mx0xvhq1_j3kq2n`)** |
|---|---:|---:|---:|
| Peak logical qubits | `1,360` | `1,306` (`-54`) | **`1,306`** (**`-54`**) |
| Classical bits | `1,907` | `2,015` (`+108`) | `2,015` |
| Emitted operations | `13,238,393` | `12,756,958` (`-481,435`) | **`12,756,958`** |
| Avg executed `CCX+CCZ` | `863,767` | `829,597` (`829,597.153`) | **`829,590`** (**`-34,177`**) |
| Contest score (`Q x round(avg CCX+CCZ)`) | `1,174,723,120` | `1,083,453,682` (`-7.769%`) | **`1,083,444,540`** (**`-7.770%`**) |
| 25-draw local KVM mean `CCX+CCZ` (`2,560,000` shots) | — | `829,592.570` (stdev `3.181`) | Score at rounded mean: `1,083,448,458` (`-7.770%`) |
| `ops.bin` SHA-256 | `ddfc74d8...7aaa3a` | `620f32334ba86293...6910579` | **`620f32334ba86293...6910579`** |

- **Provenance and cost disclosure:** The `-7.770%` (`-7.769%` Draw 00) reduction below `@gnuchev` comes primarily from porting `zuiris`'s `1,227 q x 721,696 T` `LFA2`/`Q62` architecture (`Layr-Labs/ecdsafail-challenge@b4f4db0a76`). Low-error hardening adds `+79` logical qubits and `+107,901` Draw-0 `CCX+CCZ` (`+14.95%`) above raw `b4f4db0a76`.
- **Scope, shot breakdown, and error rates:** This circuit optimizes one mixed affine point-addition primitive with logical qubits only. Verification is simulation- and Monte-Carlo-census-based (no formal theorem prover artifacts). It carries no implication for current ECDSA security and is approximate on uniform random inputs (not exact for adversarial inputs). Corrected 12-bit `t0_m_on` dual-schedule 100M-walk holdouts measure `0 / 100M` overflows (`0` unparked, 95% UB `<= 3.00e-8`) on `Q62_DIV (0..126)` and `2 / 100M` overflows (`tick 64: 1`, `tick 70: 1`, `0` unparked, 95% CI `[2.42e-9, 7.22e-8]`, 95% UB `<= 6.30e-8`) on `Q62_MUL (36..126)`. Combined with `~9.2e-9` analytical non-walk terms, the hybrid per-shot estimate is point `~2.9e-8`/shot (`~0.3%`/102.4k draw) with companion upper bound `~1.0e-7`–`1.1e-7`/shot (`~1.1%`/draw); we do not claim a `>10x` reduction below `@gnuchev`'s modeled `~1.2e-7`/shot (`1.2%`/draw). End-to-end local testing observed `0` failures in `7,693,120` distinct shots across 3 disjoint SHAKE256 domains — **`2,560,000`** local `eval_circuit` shots (`25/25` fixed-seed draws) plus **`5,133,120`** dual-verifier and equivalence shots (`ecdsa_v1`: `2,569,024`; blind `ecdsa_v2`: `2,560,000`; sampled equivalence: `4,096`; one-sided 95% Clopper-Pearson UB `<= 3.90e-7`/shot; `0 / 2,048` sampled output disagreements against `@gnuchev`). *(Clarification on the immutable merged `SUBMISSION.md` at `f2b22a43`: its summary line groups all `7,693,120` local shots under the verifier total; the exact split is `2,560,000` `eval_circuit` + `5,133,120` dual-verifier/equivalence shots as itemized in [AUDIT.md](AUDIT.md).)*
- **Track B (`ecdsa.fail`) Compiler Note:** See [SUBMISSION_TRACK_B.md](SUBMISSION_TRACK_B.md) for a zero-measurement exact compiler pass on unmodified `b4f4db0a76` (`-26.000` `CCX+CCZ`, `-1,408,260` total emitted ops = `-1,408,234` non-Toffoli/Clifford ops, identical `101/64/0` error counts across `50,176` unbiased shots, `12/11/0` in offline KVM without nonce grinding). It is archived as a research note only and is not submitted to `ecdsa.fail`.

## Upstream Licensing & Apache 2.0 Compliance

Upstream `Layr-Labs/ecdsafail-challenge` omits a root `LICENSE` file in GitHub, **but** Eigen Labs' official [`https://ecdsa.fail/terms`](https://ecdsa.fail/terms) (Effective October 7, 2026) **Section 5 ("Winning submissions — Apache 2.0 grant")** explicitly incorporates every submission promoted to `main` under the **Apache License 2.0**, granting all downstream recipients a perpetual, irrevocable, worldwide, royalty-free Apache 2.0 license (including patent grant) to reproduce, prepare derivative works, and distribute it. Commit `b4f4db0a76538e25851b771a727bc2b4d2b5919d` (`zuiris`, `2026-11-20`) is identical to `main`, `ecdlp-contest/ecdlp-point-add` is MIT, and unmodified `zkp_ecc` harness files are CC-BY-4.0 ([NOTICE](NOTICE)). Even with Apache 2.0 rights confirmed, this repository ships minimal unified diffs rather than upstream source trees and bundles verbatim [LICENSE-APACHE-2.0](LICENSE-APACHE-2.0) and Apache 2.0 Section 4 `NOTICE` (`patches/new_files/{LICENSE-APACHE-2.0,NOTICE}`):
- `patches/zuiris_b4f4db0a76_to_tracka_final.patch` (`+140 / -68` lines across 9 modified files against pristine `b4f4db0a76538e25851b771a727bc2b4d2b5919d`, omitting the 8-line upstream `stream_pipeline.rs` preimage) and `patches/new_files/` (our 10 original Track A files + `LICENSE-APACHE-2.0` + `NOTICE`);
- `patches/zuiris_b4f4db0a76_to_trackb.patch` (`+82 / -2` lines on `mod.rs` against pristine `b4f4db0a76`) and `patches/trackb_new_files/` (our 4 original Track B files reproducing `917aa76c...`, of which 3 files in `trackb_wide/` share byte-identical content with `tracka_wide/`);
- `scripts/build_from_upstream.sh` to clone pinned `ecdlp-contest/ecdlp-point-add@534e0baa4355732c768208dbc2bdcec592c6184e` and `Layr-Labs/ecdsafail-challenge@b4f4db0a76538e25851b771a727bc2b4d2b5919d`, apply our Track A patch with `patch -p1 --binary --fuzz=0`, copy `patches/new_files/`, build `ops.bin`, and verify SHA-256 `620f32334ba86293fcd755f66d555b2496893a30538783312f6cf6be56910579`;
- Clean-room dual C++17 verifiers (`verifiers/ecdsa_v1.cpp` and blind `verifiers/ecdsa_v2.cpp`, disclosed 2-line ABI fix in [AUDIT.md](AUDIT.md)), corrected 12-bit `t0_m_on` walk-census tool (`verifiers/a2_walk_census.cpp`), 25-draw seed/result manifests (`validation/`), vector figure script (`paper/make_figures.py`), and manuscript (`paper/main.pdf`).

## Reproduction

```bash
sha256sum -c --strict SHA256SUMS
./scripts/build_from_upstream.sh
python3 verifiers/verify_all.py --ops-final ./build_out/ops.bin
# Optional: run corrected dual-schedule 100M-walk holdouts (Q62_DIV 0..126 and Q62_MUL 36..126)
# Note: exits 1 when reproducing the 2 expected Q62_MUL holdout overflows (ticks 64, 70)
g++ -O3 -std=c++17 -pthread verifiers/a2_walk_census.cpp -o /tmp/a2_walk_census
/tmp/a2_walk_census --verify-existing 100000000 8 patches/new_files/leapfrog_data/a2_hard_steps.txt patches/new_files/leapfrog_data/a2_hard_anch.txt
# Regenerate vector figures (verifying all receipts) and deterministic PDF:
python3 paper/make_figures.py
(cd paper && SOURCE_DATE_EPOCH=1797465600 make)
```
*(Note: Using a different `matplotlib` version updates producer metadata inside `paper/figures/*.pdf` and may change regenerated hashes relative to `SHA256SUMS`, even when plotted geometry matches.)*

## Release History

- **v1.1.0 (2026-12-17, `10.5281/zenodo.25334733`):** Upgrades the manuscript (`paper/main.pdf`, 14 pages) to Rule 18 house style with two pure `Liberation Sans` vector figures (`paper/make_figures.py`), 20 complete references with clickable DOIs/URLs, inclusion of the post-freeze official live `#1` acceptance (`f2b22a43`, `829,590` gates, `1,083,444,540`), and forensic disclosures (Table 8: 25-draw rounded-score mean `1,083,447,883.36` raw vs `1,083,447,831.12` v1.0.0 half-to-even, `a2_hard_steps.txt` fitting-time header vs corrected `2/100M` holdout, `LICENSE-DATA` generic template wording clarification, shared Track A/B wide files, corrected v1.0.0 version DOI `24637256` vs concept DOI `24637255`, added `Apache-2.0` to `CITATION.cff`, and replaced overstated `formal verification` keyword; Section 4.1: `a2_hard_anch.txt` 138 active ticks + 12 trailing `3` padding entries). All 31 protected non-paper files match pre-upgrade `main` (`5ce4b4a`) byte-for-byte, and 30 of 31 match Git tag `v1.0.0` (`ea4d19e`), because post-tag commit `9986012` updated `AUDIT.md` (`e213b453...` -> `c4623205...`) with the live `#1` acceptance receipt before this Rule 18 upgrade.
- **v1.0.0 (2026-11-28, `10.5281/zenodo.24637256`):** Initial public release.

## Licensing and Attribution

- **Original code, verifiers, census tooling, and our added patch lines:** MIT License ([LICENSE](LICENSE)). *(Diff context lines in the patch files originate from promoted `main` commit `Layr-Labs/ecdsafail-challenge@b4f4db0a76538e25851b771a727bc2b4d2b5919d`, licensed under Apache License 2.0 per `https://ecdsa.fail/terms` Section 5 — see [LICENSE-APACHE-2.0](LICENSE-APACHE-2.0) and `patches/new_files/NOTICE`.)*
- **Manuscript, transcripts, and validation manifests:** CC-BY-4.0 ([LICENSE-DATA](LICENSE-DATA)). *(Note: `LICENSE-DATA` retains generic CC-BY-4.0 boilerplate wording; this repository contains simulation/census artifacts only and no Lean or SAT proofs.)*
- **Third-party attribution:** Unmodified `zkp_ecc` harness files (`src/{circuit,sim,weierstrass_elliptic_curve}.rs`, DOI `10.5281/zenodo.19196956`, CC-BY-4.0) are credited in [NOTICE](NOTICE). Lead architectural lineage is credited to `zuiris` (`b4f4db0a76`, `e3b5c51f`, 124-tick `LFA2` base extended here to 138 ticks), `@gnuchev` (`sub_mvhtk0hd_3ka8qy`, low-error hardening and 25-draw bar), `spookyfrog 14`/`jackylee0424`, `BitWonka`, `white-noise`, Matt Zweil (`@mochimodev`, GCD Skywalk limiting contracts carried verbatim in `patches/new_files/SUBMISSION.md`), and C. Gidney (`arXiv:1709.06648`, `arXiv:2505.15917`).
- **Disclosure:** Cloud-hosted AI systems (Gemini 4 Neon, OpenAI Codex/GPT-6.2, and Claude Opus 5.5) assisted with search orchestration, compiler passes, clean-room verifiers, and drafting. None of this work is formally peer reviewed. Christopher Hamilton takes full responsibility for all claims.

## Citation (BibTeX)

```bibtex
@software{hamilton2026ecdlp,
  author    = {Hamilton, Christopher},
  title     = {A Hardened Low-Error Quantum Circuit for secp256k1 Point Addition with 1,306 Logical Qubits and 8.30e5 Average Toffoli-Class Gates},
  year      = {2026},
  month     = dec,
  publisher = {Zenodo},
  version   = {1.1.0},
  doi       = {10.5281/zenodo.25334733},
  url       = {https://doi.org/10.5281/zenodo.25334733}
}
```

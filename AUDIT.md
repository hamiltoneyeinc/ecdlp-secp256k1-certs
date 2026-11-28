# Audit and Verification Trail — Hardened `secp256k1` Quantum Point Addition

## 1. Official Acceptance, Prior Leader, Upstream Harness, and License Verification (`2026-11-28`)
- **Official `ECDLP.ai` trusted-worker acceptance (`2026-11-28 21:59:08 UTC`):** Submission `sub_mx0xvhq1_j3kq2n` (`github.com/hamiltoneyeinc`, merged to `ecdlp-contest/ecdlp-point-add@f2b22a43e97aaf9866217da127a5aa50b884d599`, GitHub Actions `Trusted Worker` run `46193197876` `success`) passed fresh private-seed `102,400`-shot evaluation at **`1,306` logical qubits x `829,590` avg executed `CCX+CCZ` = `1,083,444,540`** (**`-91,278,580` / `-7.770%`** vs prior `#1`), matching `ops.bin` SHA-256 `620f32334ba86293fcd755f66d555b2496893a30538783312f6cf6be56910579` (`44,127,723` bytes). The `ECDLP.ai` API displays trusted-worker `toffoli_count: 829,590` alongside submitted Draw-00 `toffoli_depth: 829,597` (`balanced_score: 1,083,453,682`).
- `https://ecdlp.ai/api/leaderboard` (`HTTP 200`, `2026-11-28 11:02 UTC` pre-submission snapshot): prior `#1` overall on `point-add-secp256k1-v1` was `sub_mvhtk0hd_3ka8qy` (`@gnuchev`, `2026-10-21`) at `1,360` qubits x `863,767` rounded average executed `CCX+CCZ` (Toffoli depth `863,767`) = **`1,174,723,120`** (`13,238,393` ops, `1,907` classical bits; modeled failure chance `~1.2%` per `102,400`-shot draw = `~1.17e-7` per shot per `@gnuchev`'s `SUBMISSION.md`).
- Upstream `ecdlp-contest/ecdlp-point-add@534e0baa4355732c768208dbc2bdcec592c6184e` (MIT License): all `8/8` harness files (`Cargo.toml`, `Cargo.lock`, `src/{lib,circuit,sim,weierstrass_elliptic_curve}.rs`, `src/bin/{build_circuit,eval_circuit}.rs`) match upstream SHA-256 bit-for-bit.
- Direct base `Layr-Labs/ecdsafail-challenge@b4f4db0a76538e25851b771a727bc2b4d2b5919d` (`zuiris`, `2026-11-20`, verified `identical` to `main`): `1,227` qubits x `721,696` `CCX+CCZ` = `885,520,992` on `ecdsa.fail`. Licensed to all downstream recipients under **Apache License 2.0** per Eigen Labs `https://ecdsa.fail/terms` Section 5 (effective October 7, 2026, *"Winning submissions — Apache 2.0 grant"*); verbatim `LICENSE-APACHE-2.0` and Apache 2.0 Section 4 `NOTICE` are bundled in `patches/new_files/` and repo root.

## 2. Independent Dual-Verifier Audit (`ecdsa_v1.cpp` and Blind `ecdsa_v2.cpp`)
- `verifiers/ecdsa_v1.cpp`: Written from the `QECCOPSZ` ABI specification (Codex), using SHAKE256 domain `"ecdsa_v1"`. Passes `--self-test`.
- `verifiers/ecdsa_v2.cpp`: Written blind from the `QECCOPSZ` ABI specification (Claude Opus 5.5) without viewing candidate source or `ecdsa_v1.cpp`, using a disjoint SHAKE256 domain.
- **Disclosed 2-line ABI ordering fix:** On its first run against `@gnuchev`'s `ops.bin`, `ecdsa_v2.cpp` rejected `Register` declarations emitted after `AppendToRegister` records (`circuit.rs` emits wires before declaring the register). A 2-line parser-ordering update resolved this mismatch with zero change to simulation semantics.
- **Measured verification counts on finalist `ops.bin` (`620f32334ba86293...6910579`):**
  - Local unmodified upstream `eval_circuit` (25 fixed seeds in offline KVM): **`25/25` draws (`2,560,000` shots) `0/0/0`** (`avg CCX+CCZ`: Draw 00 `829,597.153` -> score `1,083,453,682`, `-7.769%`; 25-draw min `829,582.500` on `draw_15`, max `829,597.153` on `draw_00`, mean `829,592.570`, stdev `3.181`; score from rounded mean `1,083,448,458`, `-7.770%`; arithmetic mean of 25 individual rounded draw scores `1,083,447,883.36` using raw `draw_15 = 829,582.500430` rounding up to `829,583`, vs `1,083,447,831.12` under naive half-to-even rounding of 3-decimal `829,582.500`; full per-draw table in `validation/validation_25draw_results.json`).
  - `draw_15` (`829,582.500`) deterministic audit: independently replayed under `env -i` with `ECDLP_VALIDATION_SEED = ce7e8788...` (`fp 1d344ea5`), reproducing exact raw Toffoli sum `84,949,248,044` (`829,582.500430`, `0/0/0`). Draw 00 (`829,597.153`) is the least-favorable draw of all 25 and serves as our headline score.
  - `ecdsa_v1`: `2,560,000` distinct shots + `9,024` `D1` shots (`0/0/0`).
  - Blind `ecdsa_v2`: `2,560,000` distinct shots (`0/0/0`).
  - Sampled input-output equivalence: `0 / 2,048` target disagreements against `@gnuchev`'s `ops.bin` and `0 / 2,048` against `v4` (`4,096` equiv shots).
  - **Combined distinct-input zero-failure total on finalist `ops.bin`:** **`7,693,120` distinct shots (`0/0/0`)** across 3 disjoint SHAKE256 domains (one-sided 95% Clopper-Pearson upper bound `<= 3.90e-7` per shot).

## 3. Four-Class Iterative Error Elimination (5 Candidate Builds Disclosed)
1. **Hardened v1 (`Q = 1,302`, `821,168` `CCX+CCZ`, `R = 138` extended from `zuiris` `R = 124`):** `409.6k` shots caught `4` phase-garbage batches -> traced to 4 `width=19` square `cmp_lt_phase` payload compares (`HEO_FIT_K=19`).
2. **Hardened v2 (`Q = 1,304`, `824,343` `CCX+CCZ`):** `512k` shots caught `4` phase-garbage batches -> traced to `LFQ_RW=20` rail-seam compare bypass (`~8.3e-6` phase rate).
3. **Hardened v3 (`Q = 1,304`, `824,640` `CCX+CCZ`, `LFQ_RW=0`):** `512k` shots caught `1` classical mismatch (`dx = +2^218 * 2^128 mod p`) -> traced to `sqc/chain_groups.rs` `G6` truncating at column `217` (14 groups at 23-bit guard), plus 24-bit guards in `square_split.rs` and `witness_product`.
4. **Hardened v4 (`Q = 1,306`, `829,593` `CCX+CCZ` on `v4` Draw 00):** Extended `G0..G13` to exact column `258`, added `+20` borrow columns on `square_split.rs` (`44`-bit guard), widened `witness_product` to `79` bits (`44`-bit guard), set `LFA2_FWIN=RWIN=76`, `LF_MERGED_WIN=76`, `GO_CHUNK=+17`, `FOLD_GUARD=36`, `SQC_T/G=40`. Passed `4,710,400` shots (`0/0/0`; distinct pre-tail-strip stream, not pooled into finalist bounds).
5. **Finalist (`Q = 1,306`, `2,015` bits, `12,756,958` ops):** Stripped inherited 96-op `TAIL_NONCE` identity tail (`12,757,054 -> 12,756,958`, which alters `Shake256(ops)` and re-seeds Draw 00 to `829,597.153`), logged `TRACKA_BOUND_TABLES ... tail_nonce_stripped=1`, verified hermetic rebuild (`1` clean `env -i` Cargo build + `3` independent `env -i` runs of `build_circuit` on pinned `ecdlp-point-add@534e0baa4355` + pristine `b4f4db0a76` + overlay all match `sha256: 620f32334ba86293fcd755f66d555b2496893a30538783312f6cf6be56910579`).

## 4. Corrected Dual-Schedule 100M-Walk Holdout and Hybrid Error Budget
Running `a2_walk_census --verify-existing 100000000 8` (matching `leapfrog.rs::t0_m_on` 12-bit tick-0 source-rail compare, verified on `DIV#17316`, `MUL#55335`, and `d = 2` tick-7 schedule divergence):
- `Q62_DIV (0..126, 100,000,000 walks)`: **`0` overflows, `0` unparked** (one-sided 95% Clopper-Pearson UB `<= 3.00e-8` per walk).
- `Q62_MUL (36..126, 100,000,000 walks)`: **`2` overflows (`tick 64: 1`, `tick 70: 1`), `0` unparked** (empirical rate `2.00e-8` per walk; two-sided 95% CI `[2.42e-9, 7.22e-8]`, one-sided 95% UB `<= 6.30e-8` per walk).
- Analytical non-walk residual terms: `~9.2e-9` per shot (chunk compares `~4.7e-9`, payload folds `~4.0e-9`, modular folds `< 5e-10`, square carry chains exact / 44-bit guards `< 1e-12`).
- **Hybrid per-shot estimate:** point **`~2.9e-8`/shot (`~0.3%`/102.4k draw)**; companion upper bound **`~1.0e-7`–`1.1e-7`/shot (`~1.1%`/draw)** on uniform random inputs (not exact for adversarial inputs). We do not claim a `>10x` error reduction below `@gnuchev`'s modeled `~1.2e-7`/shot (`1.2%`/draw).
- **End-to-end empirical bound:** `0` failures in `7,693,120` distinct shots gives a one-sided 95% Clopper-Pearson UB of `<= 3.90e-7` per shot.

## 5. SHA3-Bound and Empirical Table Refusal Proof
Every clean build prints:
```text
TRACKA_BOUND_TABLES sq_leader.zst=OFF frozen_stack_sf48=OFF micro_compose=OFF bind81=OFF qstep87=OFF armi94=OFF dead_direct64_q1228=OFF g1_equiv=OFF e1_rare=OFF lfg_veto=OFF rail_opt_narrow=OFF q62_pk=OFF tail_nonce_stripped=1
```

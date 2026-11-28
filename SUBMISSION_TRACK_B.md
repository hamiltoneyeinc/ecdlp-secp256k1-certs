# Track B (`ecdsa.fail` 9,024-Shot Fiat-Shamir Track) — Zero-Measurement Exact Compiler Research Note

**IMPORTANT TRACK SEPARATION:** This note documents a compiler research experiment on **Track B (`ecdsa.fail`, 9,024-shot Fiat-Shamir track, live `#1` `zuiris b4f4db0a76` = `1,227` qubits x `721,696` `CCX+CCZ` = `885,520,992`)**. It is strictly separated from our **Track A (`ECDLP.ai`, 102,400-shot low-error track)** circuit.

## Verified Paired-CRN Result

Applying strictly semantics-preserving, zero-measurement exact compiler passes (`trackb_exact`, `trackb_wide`, `gate_fold`, `named_controls`, `hold_pass::exact_final_pass`) strictly after `E1_RARE` on unmodified `Layr-Labs/ecdsafail-challenge@b4f4db0a76` while preserving `TAIL_NONCE` untouched adds **0 qubits**, **0 classical bits**, **0 `Hmr` measurements**, and **0 `R` resets**:

| Metric | Baseline (`b4f4db0a76`) | Zero-Measurement Pass | Delta |
|---|---:|---:|---:|
| Peak logical qubits | `1,227` | `1,227` | `0` |
| Classical bits | `1,930` | `1,930` | `0` |
| `Hmr` / `R` counts | `538,191` / `251,835` | `538,191` / `251,835` | `0` / `0` |
| Total emitted operations | `12,362,553` | `10,954,293` | **`-1,408,260`** (`-11.39%` total ops: `-26` `CCX+CCZ` and `-1,408,234` non-Toffoli/Clifford ops) |
| Static `CCX+CCZ` | `759,494` | `759,468` | **`-26`** |
| Unbiased 50,176-shot mean `CCX+CCZ` (`seed=b4f4db020261128`) | `721,686.37` | `721,660.37` | **`-26.000`** |
| Unbiased 50,176-shot `Q x round(avg CCX+CCZ)` | `885,508,722` | `885,476,820` | **`-31,902`** (`1,227 x 721,686` vs `1,227 x 721,660`) |
| Unbiased 50,176-shot classical / phase / ancilla | `101 / 64 / 0` | `101 / 64 / 0` | **`0 / 0 / 0` (IDENTICAL)** |
| Sampled 256-shot `ecdsa_v1` & blind `ecdsa_v2` equiv | baseline | `0` target disagreements | **SAMPLED EQUIVALENCE PASS** |

- Optimized `ops.bin` SHA-256: `917aa76c000122b3a18425310c8866a8b8fef2021c4ffb810c9b466f24ccb48c`
- Baseline `ops.bin` SHA-256: `da0e231793afe1111df2a3758410a1e89257109d92af5d3909d77a2f5e4d97ca`

## Clean-Checkout Rebuild of Track B (Zero Upstream Redistribution)

To respect upstream licensing, Track B ships as a minimal 1-file patch on `src/point_add/mod.rs` (`patches/zuiris_b4f4db0a76_to_trackb.patch`, `+82 / -2` lines against pristine `b4f4db0a76538e25851b771a727bc2b4d2b5919d`) plus our 4 original compiler files in `patches/trackb_new_files/` (`trackb_exact.rs`, `trackb_wide/{mod,product7_simplify,table}.rs`):

```bash
git clone https://github.com/Layr-Labs/ecdsafail-challenge.git /tmp/trackb_clean
git -C /tmp/trackb_clean checkout --detach b4f4db0a76538e25851b771a727bc2b4d2b5919d
patch -d /tmp/trackb_clean -p1 --binary --batch --fuzz=0 < patches/zuiris_b4f4db0a76_to_trackb.patch
cp -R patches/trackb_new_files/. /tmp/trackb_clean/src/point_add/
(cd /tmp/trackb_clean && cargo build --release --locked --bin build_circuit && env -i PATH=/usr/bin:/bin ./target/release/build_circuit && sha256sum ops.bin)
```

Expected `ops.bin` SHA-256: `917aa76c000122b3a18425310c8866a8b8fef2021c4ffb810c9b466f24ccb48c` (`10,954,293` ops, `1,227` qubits, `1,930` bits). Setting `TRACKB_OFF=1` reproduces the unmodified `b4f4db0a76` baseline (`da0e231793afe1111df2a3758410a1e89257109d92af5d3909d77a2f5e4d97ca`).

## Honest Non-Submission Disclosure (Zero Nonce Grinding)

Because `b4f4db0a76` is calibrated for `ecdsa.fail`'s 9,024-shot operating envelope (`101 / 50,176 * 9,024 = 18.16` expected classical mismatches and `64 / 50,176 * 9,024 = 11.51` expected phase-garbage batches per 9,024-shot draw — combined `~29.67` failure events per draw — verified as `101/64/0` over `50,176` unbiased shots and `18/8/0` on a fixed 9,024-shot draw `seed=d12026112801`), any non-trivial change to `ops.bin` changes `Shake256("quantum_ecc-fiat-shamir-v2" || ops)` and produces a fresh 9,024-shot draw. Because `eval_circuit` fails a draw on any classical, phase-garbage, or ancilla-garbage error, the single-draw pass probability is `~exp(-18.16) ~ 1.3e-8` for classical mismatches alone and `~exp(-29.67) ~ 1.3e-13` across both classical and phase-garbage classes. In offline KVM `eval_circuit`, this pass observed `12` classical mismatches and `11` phase-garbage batches (`0` ancilla garbage) without nonce grinding, consistent with `b4f4db0a76`'s unbiased error rate. Because our campaign strictly prohibits nonce or seed grinding, this artifact is recorded solely as a paired-CRN compiler note and is **NOT claimed as a passing `ecdsa.fail` leaderboard submission**.

## Inherited Limiting Contracts (Carried Forward Verbatim)

See `patches/new_files/SUBMISSION.md` (`# Comments`) for the complete verbatim GCD Skywalk (`8ee337c`) and PR 419 (`cc7f10e`) four-term limiting contracts.

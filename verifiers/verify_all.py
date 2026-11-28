#!/usr/bin/env python3
"""Compile and run clean-room dual C++17 verifiers (ecdsa_v1 and blind ecdsa_v2) on a built ops.bin."""
from __future__ import annotations

import argparse
import hashlib
import json
import pathlib
import subprocess
import sys
import tempfile

BASE = pathlib.Path(__file__).resolve().parent
EXPECTED_SHA256 = "620f32334ba86293fcd755f66d555b2496893a30538783312f6cf6be56910579"


def sha256_file(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for ch in iter(lambda: f.read(1 << 20), b""):
            h.update(ch)
    return h.hexdigest()


def build_bin(src: pathlib.Path, out_bin: pathlib.Path) -> None:
    subprocess.run(
        ["g++", "-O3", "-std=c++17", "-pthread", str(src), "-o", str(out_bin)],
        check=True,
    )


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--ops-final", type=pathlib.Path, default=None, help="Path to built ops.bin to verify")
    ap.add_argument("--ops-baseline", type=pathlib.Path, default=None, help="Optional @gnuchev ops.bin for equiv check")
    ap.add_argument("--shots", type=int, default=256, help="Verification shots per verifier")
    ap.add_argument("--threads", type=int, default=8)
    args = ap.parse_args()

    with tempfile.TemporaryDirectory() as td:
        tdir = pathlib.Path(td)
        v1 = tdir / "ecdsa_v1"
        v2 = tdir / "ecdsa_v2"
        build_bin(BASE / "ecdsa_v1.cpp", v1)
        build_bin(BASE / "ecdsa_v2.cpp", v2)

        print("=== 1. Dual C++17 verifier self-tests ===")
        subprocess.run([str(v1), "--self-test"], check=True)
        subprocess.run([str(v2), "--self-test"], check=True)
        print("ecdsa_v1 and blind ecdsa_v2 self-tests: PASS")

        if args.ops_final:
            got = sha256_file(args.ops_final)
            assert got == EXPECTED_SHA256, f"ops.bin sha256 mismatch: {got} != {EXPECTED_SHA256}"
            print(f"=== 2. Independent verification of ops.bin ({got[:16]}..., {args.shots} shots each) ===")
            r1 = subprocess.run(
                [str(v1), "--verify-ops", str(args.ops_final), "--shots", str(args.shots), "--seed", "2026112805", "--threads", str(args.threads)],
                capture_output=True, text=True, check=True,
            )
            r2 = subprocess.run(
                [str(v2), "--verify-ops", str(args.ops_final), "--shots", str(args.shots), "--seed", "2026112805", "--threads", str(args.threads)],
                capture_output=True, text=True, check=True,
            )
            j1 = json.loads(r1.stdout.strip().splitlines()[-1])
            j2 = json.loads(r2.stdout.strip().splitlines()[-1])
            assert j1["status"] == "PASS" and j1["classical_mismatches"] == 0 and j1["phase_garbage_batches"] == 0 and j1["ancilla_garbage_batches"] == 0
            assert j2["status"] == "PASS" and j2["classical_mismatches"] == 0 and j2["phase_garbage_batches"] == 0 and j2["ancilla_garbage_batches"] == 0
            print("  V1:", j1)
            print("  V2:", j2)
            if args.ops_baseline:
                print(f"=== 3. Paired equivalence vs baseline ({args.shots} shots) ===")
                e1 = subprocess.run(
                    [str(v1), "--equiv-ops", str(args.ops_baseline), str(args.ops_final), "--shots", str(args.shots), "--seed", "2026112805", "--threads", str(args.threads)],
                    capture_output=True, text=True, check=True,
                )
                e2 = subprocess.run(
                    [str(v2), "--equiv-ops", str(args.ops_baseline), str(args.ops_final), "--shots", str(args.shots), "--seed", "2026112805", "--threads", str(args.threads)],
                    capture_output=True, text=True, check=True,
                )
                je1 = json.loads(e1.stdout.strip().splitlines()[-1])
                je2 = json.loads(e2.stdout.strip().splitlines()[-1])
                assert je1["status"] == "PASS" and je1["target_disagreements"] == 0
                assert je2["status"] == "PASS" and je2["target_disagreements"] == 0
                print("  V1 & blind V2 equivalence: 0 disagreements -> PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

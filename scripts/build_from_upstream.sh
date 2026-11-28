#!/usr/bin/env bash
# Deterministic clean-room build of Track A (1,306q x 829,597 CCX+CCZ, score 1,083,453,682)
# from pinned upstream commits without redistributing unlicensed Layr-Labs/ecdsafail-challenge files.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT_DIR="${1:-$REPO_ROOT/build_out}"
ECDLP_COMMIT="534e0baa4355732c768208dbc2bdcec592c6184e"
ZUIRIS_COMMIT="b4f4db0a76538e25851b771a727bc2b4d2b5919d"
EXPECTED_OPS_SHA256="620f32334ba86293fcd755f66d555b2496893a30538783312f6cf6be56910579"

mkdir -p "$OUT_DIR"
WORK="$OUT_DIR/work_build"
if [ -e "$WORK" ] || [ -e "$OUT_DIR/ops.bin" ]; then
  echo "ERROR: build target already exists ($WORK or $OUT_DIR/ops.bin). Remove it or pass a fresh OUT_DIR." >&2
  exit 2
fi

echo "1. Cloning pinned ecdlp-contest/ecdlp-point-add@$ECDLP_COMMIT harness..."
git clone https://github.com/ecdlp-contest/ecdlp-point-add.git "$WORK"
git -C "$WORK" checkout --detach "$ECDLP_COMMIT"

echo "2. Fetching pinned zuiris base (Layr-Labs/ecdsafail-challenge@$ZUIRIS_COMMIT)..."
ZTMP="$(mktemp -d)"
trap 'rm -rf "$ZTMP"' EXIT
git clone https://github.com/Layr-Labs/ecdsafail-challenge.git "$ZTMP"
git -C "$ZTMP" checkout --detach "$ZUIRIS_COMMIT"

echo "3. Overlaying zuiris b4f4db0a76 src/point_add + applying Track A clean patch & original files..."
rm -rf "$WORK/src/point_add"
cp -R "$ZTMP/src/point_add" "$WORK/src/point_add"
rm -f "$WORK/src/point_add/mod.rs.orig"
patch -d "$WORK" -p1 --binary --batch --fuzz=0 < "$REPO_ROOT/patches/zuiris_b4f4db0a76_to_tracka_final.patch"
cp -R "$REPO_ROOT/patches/new_files/." "$WORK/src/point_add/"
rm -rf "$ZTMP"

echo "4. Building ops.bin with Cargo release build..."
(cd "$WORK" && cargo build --release --bin build_circuit --bin eval_circuit && ./target/release/build_circuit)

GOT_SHA="$(sha256sum "$WORK/ops.bin" | awk '{print $1}')"
echo "Built ops.bin SHA-256: $GOT_SHA"
if [ "$GOT_SHA" != "$EXPECTED_OPS_SHA256" ]; then
  echo "ERROR: SHA-256 mismatch! Expected $EXPECTED_OPS_SHA256" >&2
  exit 1
fi
cp "$WORK/ops.bin" "$OUT_DIR/ops.bin"
echo "MATCHED EXPECTED ops.bin SHA-256 ($EXPECTED_OPS_SHA256)!"

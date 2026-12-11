#!/usr/bin/env bash
# Build the reference prober (with patches/) and the reference flasher into build/.
# Spec-writer side of the clean room: implementers don't run or read this.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
src="$root/third_party/hhkb-studio-re"
work="$root/build/reference-src"
out="$root/build"
mkdir -p "$out"
rm -rf "$work"
git -C "$src" archive --format=tar HEAD | (mkdir -p "$work" && tar -x -C "$work")
for p in "$root"/patches/*.patch; do
  git -C "$work" apply --directory=. "$p" 2>/dev/null || (cd "$work" && patch -p1 -s < "$p")
  echo "applied $(basename "$p")"
done
(cd "$work" && cargo build --release --target thumbv7em-none-eabihf -p hhkb-studio-re-prober)
(cd "$work" && cargo build --release -p hhkb-studio-re-flasher)
python3 -I "$root/tools/pack_elf.py" "$work/target/thumbv7em-none-eabihf/release/hhkb-studio-re-prober" "$out/prober-eeread.bin"
cp "$work/target/release/hhkb-studio-re-flasher" "$out/"
shasum -a 256 "$out/prober-eeread.bin"

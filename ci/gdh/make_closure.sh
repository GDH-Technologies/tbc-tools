#!/usr/bin/env bash
# Pack a built tbc-tools for a release: make_closure.sh <store-path> <out-dir>
#
# Writes two files into <out-dir>, named for the version and the system:
#
#   tbc-tools-<version>-<system>.nixcache.unsigned.tar
#       A Nix binary cache (nix-cache-info, one .narinfo per path, nar/*.nar.zst)
#       holding only OUR store paths: the ones cache.nixos.org did not sign,
#       which are tbc-tools itself, the ONNX Runtime download and the upscale
#       models. Not signed yet: sign_closure.sh does that.
#   tbc-tools-<version>-<system>.json
#       The manifest: the root store path, the program names, the paths in the
#       tar, and the rest of the closure, which a machine fetches from
#       cache.nixos.org. install_closure.sh reads it.
#
# Why the whole closure is copied first and then pruned: Nix refuses to write a
# path into a binary cache unless every path it references is in that cache
# too, so `nix copy --no-recursive` of our paths alone fails. Reading from a
# cache has no such rule.
set -euo pipefail

ROOT="${1:?usage: make_closure.sh <store-path> <out-dir>}"
OUT="${2:?usage: make_closure.sh <store-path> <out-dir>}"
SUBSTITUTER="https://cache.nixos.org"
SUBSTITUTER_KEY="cache.nixos.org-1"

ROOT="$(realpath "$ROOT")"
case "$ROOT" in
  /nix/store/*-tbc-tools-*) ;;
  *) echo "make_closure.sh: not a tbc-tools store path: '$ROOT'" >&2; exit 1 ;;
esac
version="${ROOT##*-tbc-tools-}"
system="$(nix eval --raw --impure --expr builtins.currentSystem)"

# The version in the store path's name is the one the programs report.
reported="$("$ROOT/bin/tbc-video-export" --version)"
case "$reported" in
  "$version"*) ;;
  *) echo "make_closure.sh: $ROOT reports '$reported', not '$version'" >&2; exit 1 ;;
esac

mkdir -p "$OUT"
OUT="$(realpath "$OUT")"
work="$(mktemp -d "$OUT/.make-closure.XXXXXX")"
trap 'rm -rf "$work"' EXIT

# The closure, references first (the order an import needs).
nix-store --query --requisites "$ROOT" > "$work/all"
nix path-info --recursive --sigs "$ROOT" \
  | awk -v key="$SUBSTITUTER_KEY:" '
      { theirs = 0
        for (i = 2; i <= NF; i++) if (index($i, key) == 1) theirs = 1
        if (!theirs) print $1 }' \
  | sort > "$work/ours.sorted"
grep --fixed-strings --line-regexp --file "$work/ours.sorted" "$work/all" > "$work/ours"
grep --fixed-strings --line-regexp --invert-match --file "$work/ours.sorted" "$work/all" > "$work/theirs" || true

if ! grep --fixed-strings --line-regexp --quiet "$ROOT" "$work/ours"; then
  echo "make_closure.sh: $ROOT carries a $SUBSTITUTER_KEY signature; it was not built here" >&2
  exit 1
fi

cache="$work/cache"
mkdir "$cache"
# One line per path is 350 lines of log; keep them for a failure only.
if ! nix copy --to "file://$cache?compression=zstd" "$ROOT" 2> "$work/copy.log"; then
  cat "$work/copy.log" >&2
  exit 1
fi
narinfo_of() {
  local hash
  hash="$(basename "$1")"
  echo "$cache/${hash%%-*}.narinfo"
}
# Two paths with the same content share one NAR file, so a file one of our
# paths needs is kept even when a pruned path names it too.
while read -r path; do
  sed -n 's/^URL: //p' "$(narinfo_of "$path")"
done < "$work/ours" | sort -u > "$work/keep"
while read -r path; do
  info="$(narinfo_of "$path")"
  nar="$(sed -n 's/^URL: //p' "$info")"
  if ! grep --fixed-strings --line-regexp --quiet "$nar" "$work/keep"; then
    rm -f "$cache/$nar"
  fi
  rm "$info"
done < "$work/theirs"

left="$(find "$cache" -maxdepth 1 -name '*.narinfo' | wc -l)"
if [ "$left" -ne "$(wc -l < "$work/ours")" ]; then
  echo "make_closure.sh: $left .narinfo files left, expected $(wc -l < "$work/ours")" >&2
  exit 1
fi
while read -r nar; do
  if [ ! -s "$cache/$nar" ]; then
    echo "make_closure.sh: $nar is missing from the cache" >&2
    exit 1
  fi
done < "$work/keep"

base="tbc-tools-${version}-${system}"
# sha256:<base 32>, as the .narinfo writes it.
nar_hash="$(nix-store --query --hash "$ROOT")"

ROOT="$ROOT" VERSION="$version" SYSTEM="$system" NAR_HASH="$nar_hash" \
SUBSTITUTER="$SUBSTITUTER" CLOSURE_FILE="$base.nixcache.tar" WORK="$work" \
python3 - > "$OUT/$base.json" <<'PY'
import json
import os
from pathlib import Path

work = Path(os.environ["WORK"])
root = Path(os.environ["ROOT"])
programs = sorted(
    entry.name for entry in (root / "bin").iterdir()
    if entry.is_file() and not entry.name.startswith(".") and os.access(entry, os.X_OK)
)
manifest = {
    "schema": 1,
    "tool": "tbc-tools",
    "version": os.environ["VERSION"],
    "system": os.environ["SYSTEM"],
    "store_path": str(root),
    "nar_hash": os.environ["NAR_HASH"],
    "bin": programs,
    "closure_file": os.environ["CLOSURE_FILE"],
    "paths": (work / "ours").read_text().split(),
    "substituter": os.environ["SUBSTITUTER"],
    "substituted_paths": (work / "theirs").read_text().split(),
}
print(json.dumps(manifest, indent=2))
PY

# Same bytes for the same content: sorted names, no times, no owners.
# Only what a binary cache is: Nix also leaves an empty build-trace-v2 folder.
(
  cd "$cache"
  tar --create --file "$OUT/$base.nixcache.unsigned.tar" \
    --sort=name --mtime='@0' --owner=0 --group=0 --numeric-owner \
    -- nix-cache-info *.narinfo nar
)

echo "make_closure.sh: $base"
echo "  in the tar:          $(wc -l < "$work/ours") paths, $(du -h "$OUT/$base.nixcache.unsigned.tar" | cut -f1)"
echo "  from $SUBSTITUTER: $(wc -l < "$work/theirs") paths"

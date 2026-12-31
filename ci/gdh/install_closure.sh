#!/usr/bin/env bash
# Install a released closure: install_closure.sh <manifest.json> <closure.tar> <gc-root-link>
#
# What a machine does with a tbc-tools release, as an ordinary nix user through
# the nix daemon (no root, no `trusted-users` entry). It is the hosted install
# test, and the reference for the toolkit's installer.
#
# The machine's nix.conf must trust the key the closure is signed with:
#   extra-trusted-public-keys = <ci/gdh/nix-signing-key.pub>
#
# The caller answers for the two files: check each against the release first
# (the toolkit pins their SHA-256; by hand, `gh release verify-asset` and
# `gh attestation verify --deny-self-hosted-runners`). The nix daemon then
# checks our signature on every path it copies from the tar, but it cannot tell
# a forged manifest from a real one.
#
# 1. Fetch the rest of the closure, the nixpkgs paths the manifest lists, from
#    cache.nixos.org (the machine's own substituter; Nix trusts its key by
#    default). Paths already in the store are not fetched again.
# 2. Unpack the tar, a small binary cache of our own paths, and copy them into
#    the store. The daemon refuses a path that our key did not sign.
# 3. Refuse a store path whose bytes are not the released ones: another build
#    of this version that was on the machine already (Nix never replaces a
#    path it has).
# 4. Make <gc-root-link> a garbage-collection root pointing at the tbc-tools
#    store path, so the machine's nix never collects it. The programs are
#    <gc-root-link>/bin/<name>.
#
# Prints the store path on the last line.
set -euo pipefail

usage="usage: install_closure.sh <manifest.json> <closure.tar> <gc-root-link>"
MANIFEST="${1:?$usage}"
CLOSURE="${2:?$usage}"
LINK="${3:?$usage}"

read_manifest() {
  python3 -c '
import json, sys
value = json.load(open(sys.argv[1]))[sys.argv[2]]
for item in value if isinstance(value, list) else [value]:
    print(item)' "$MANIFEST" "$1"
}

schema="$(read_manifest schema)"
if [ "$schema" != "1" ]; then
  echo "install_closure.sh: manifest schema $schema, this script reads 1" >&2
  exit 1
fi
system="$(read_manifest system)"
here="$(nix eval --raw --impure --expr builtins.currentSystem)"
if [ "$system" != "$here" ]; then
  echo "install_closure.sh: the closure is for $system, this machine is $here" >&2
  exit 1
fi
root="$(read_manifest store_path)"
mapfile -t ours < <(read_manifest paths)
mapfile -t theirs < <(read_manifest substituted_paths)

# The manifest's entries become arguments to nix, so each must be a store path
# and nothing else (never an option, a flake reference or a file elsewhere),
# and the path that gets rooted must be one of the paths the tar carries.
store_path='^/nix/store/[0-9a-df-np-sv-z]{32}-[A-Za-z0-9+._?=-]+$'
for path in "$root" "${ours[@]}" "${theirs[@]}"; do
  if [[ ! "$path" =~ $store_path ]]; then
    echo "install_closure.sh: the manifest names '$path', which is not a store path" >&2
    exit 1
  fi
done
case "$root" in
  /nix/store/*-tbc-tools-*) ;;
  *) echo "install_closure.sh: the manifest's store path is not tbc-tools: '$root'" >&2; exit 1 ;;
esac
if ! printf '%s\n' "${ours[@]}" | grep --fixed-strings --line-regexp --quiet "$root"; then
  echo "install_closure.sh: the manifest's store path is not among the tar's paths" >&2
  exit 1
fi

if [ "${#theirs[@]}" -gt 0 ]; then
  echo "install_closure.sh: ${#theirs[@]} paths from $(read_manifest substituter)"
  nix build --no-link "${theirs[@]}"
fi

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
tar --extract --file "$CLOSURE" --directory "$work"
echo "install_closure.sh: ${#ours[@]} paths from $(basename "$CLOSURE")"
nix copy --no-recursive --from "file://$work" "${ours[@]}"

# Nix never replaces a path that is already in the store, and the path is named
# for the source, not for the bytes. So a machine where someone built this
# version by hand keeps that build, and nothing above has changed it. The same
# bytes are fine (a build of this source has matched the release every time it
# was compared). Other bytes are not the release: stop before anything links to
# them. Since the cut-over nothing of ours builds a released version outside
# GitHub's runners, so this is somebody's hand build, for root to remove.
released="$(read_manifest nar_hash)"
installed="$(nix-store --query --hash "$root")"
if [ "$installed" != "$released" ]; then
  echo "install_closure.sh: $root was already in the store as another build" >&2
  echo "  (here $installed, released $released), and Nix keeps the one that is there." >&2
  echo "  As root, remove whatever still uses it (a nix profile entry, a gc root), then" >&2
  echo "  \`nix-store --delete $root\`, and install again." >&2
  exit 1
fi

mkdir -p "$(dirname "$LINK")"
nix-store --realise "$root" --add-root "$LINK" > /dev/null

echo "$root"

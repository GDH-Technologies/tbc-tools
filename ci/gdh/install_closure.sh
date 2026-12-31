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
# 1. Fetch the rest of the closure, the nixpkgs paths the manifest lists, from
#    cache.nixos.org (the machine's own substituter; Nix trusts its key by
#    default). Paths already in the store are not fetched again.
# 2. Unpack the tar, a small binary cache of our own paths, and copy them into
#    the store. The daemon refuses a path that our key did not sign.
# 3. Make <gc-root-link> a garbage-collection root pointing at the tbc-tools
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
print("\n".join(value) if isinstance(value, list) else value)' "$MANIFEST" "$1"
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

if [ "${#theirs[@]}" -gt 0 ]; then
  echo "install_closure.sh: ${#theirs[@]} paths from $(read_manifest substituter)"
  nix build --no-link "${theirs[@]}"
fi

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
tar --extract --file "$CLOSURE" --directory "$work"
echo "install_closure.sh: ${#ours[@]} paths from $(basename "$CLOSURE")"
nix copy --no-recursive --from "file://$work" "${ours[@]}"

mkdir -p "$(dirname "$LINK")"
nix-store --realise "$root" --add-root "$LINK" > /dev/null

# A path that was in the store before this ran is left as it was, even when it
# is another build of the same source (a machine that built this version
# itself). Say so: those are not the released bytes.
released="$(read_manifest nar_hash)"
installed="$(nix-store --query --hash "$root")"
if [ "$installed" != "$released" ]; then
  echo "install_closure.sh: warning: $root was already in the store as another build" >&2
  echo "  (here $installed, released $released); Nix kept the one that was there" >&2
fi

echo "$root"

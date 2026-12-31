#!/usr/bin/env bash
# The hosted install test:
#   test_install_closure.sh <manifest.json> <signed-closure.tar> <public-key-file>
#
# For a FRESH GitHub-hosted runner only: it appends to /etc/nix/nix.conf with
# sudo and restarts the nix daemon. Never run it on a fleet machine; use
# install_closure.sh there, once infra/ has put our key in nix.conf.
#
# gdh-checks.yml runs it on every pull request with a throwaway key, and
# gdh-hosted-release.yml runs it on the file it is about to publish, with the
# committed public key. It proves, in order:
#
#   1. this user is NOT a trusted nix user (so the daemon checks signatures);
#   2. before the key is trusted, the daemon refuses the closure;
#   3. once it is, install_closure.sh installs it, and the store path is the
#      released build, signed by that key;
#   4. ci/gdh/smoke_installed.sh passes on it, every program the manifest
#      names starts, and tbc-video-export reports the manifest's version.
set -euo pipefail

usage="usage: test_install_closure.sh <manifest.json> <signed-closure.tar> <public-key-file>"
MANIFEST="${1:?$usage}"
CLOSURE="${2:?$usage}"
PUBLIC_KEY_FILE="${3:?$usage}"

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
public="$(tr -d '[:space:]' < "$PUBLIC_KEY_FILE")"
key_name="${public%%:*}"
work="$(mktemp -d)"
link="$work/gcroots/tbc-tools"

read_manifest() {
  python3 -c '
import json, sys
value = json.load(open(sys.argv[1]))[sys.argv[2]]
for item in value if isinstance(value, list) else [value]:
    print(item)' "$MANIFEST" "$1"
}

echo "== 1. an untrusted nix user"
trusted="$(nix store info --json | python3 -c '
import json, sys
print("yes" if json.load(sys.stdin).get("trusted") else "no")')"
if [ "$trusted" != "no" ]; then
  echo "test_install_closure.sh: this user is a trusted nix user; the test would prove nothing" >&2
  exit 1
fi

echo "== 2. refused before $key_name is trusted"
if bash "$here/install_closure.sh" "$MANIFEST" "$CLOSURE" "$link" > "$work/refused.log" 2>&1; then
  cat "$work/refused.log" >&2
  echo "test_install_closure.sh: the closure installed without its key being trusted" >&2
  exit 1
fi
if ! grep --quiet "lacks a signature by a trusted key" "$work/refused.log"; then
  cat "$work/refused.log" >&2
  echo "test_install_closure.sh: the install failed, but not for a missing signature" >&2
  exit 1
fi
tail -n 1 "$work/refused.log"

echo "== 3. installed once $key_name is trusted"
echo "extra-trusted-public-keys = $public" | sudo tee -a /etc/nix/nix.conf > /dev/null
sudo systemctl restart nix-daemon
bash "$here/install_closure.sh" "$MANIFEST" "$CLOSURE" "$link" 2> "$work/install.err" | tee "$work/install.out"
cat "$work/install.err" >&2
root="$(tail -n 1 "$work/install.out")"
if [ "$root" != "$(read_manifest store_path)" ] || [ "$(readlink "$link")" != "$root" ]; then
  echo "test_install_closure.sh: installed '$root', linked '$(readlink "$link")'" >&2
  exit 1
fi
if grep --quiet "warning: .* was already in the store" "$work/install.err"; then
  echo "test_install_closure.sh: a fresh machine already had $root" >&2
  exit 1
fi
if [ "$(nix-store --query --hash "$root")" != "$(read_manifest nar_hash)" ]; then
  echo "test_install_closure.sh: $root is not the released build" >&2
  exit 1
fi
if ! nix path-info --sigs "$root" | grep --quiet --fixed-strings "$key_name:"; then
  nix path-info --sigs "$root" >&2
  echo "test_install_closure.sh: $root carries no $key_name signature" >&2
  exit 1
fi

echo "== 4. the programs"
bash "$here/smoke_installed.sh" "$root"

version="$(read_manifest version)"
reported="$("$link/bin/tbc-video-export" --version)"
case "$reported" in
  "$version"*) echo "tbc-video-export --version: $reported" ;;
  *) echo "test_install_closure.sh: tbc-video-export reports '$reported', not '$version'" >&2; exit 1 ;;
esac

QT_QPA_PLATFORM=offscreen "$link/bin/tbc-audio-align" --help > /dev/null

# Every program starts: not "could not be run" (126, 127) and not killed by a
# signal (above 128). Some print a usage error for --version, which is fine.
count=0
while read -r name; do
  if [ ! -x "$link/bin/$name" ]; then
    echo "test_install_closure.sh: bin/$name is missing or not executable" >&2
    exit 1
  fi
  rc=0
  QT_QPA_PLATFORM=offscreen timeout 60 "$link/bin/$name" --version > "$work/program.log" 2>&1 < /dev/null || rc=$?
  if [ "$rc" -ge 124 ]; then
    cat "$work/program.log" >&2
    echo "test_install_closure.sh: $name --version exited $rc" >&2
    exit 1
  fi
  count=$((count + 1))
done < <(read_manifest bin)
echo "test_install_closure.sh: $count programs start; $root passed"

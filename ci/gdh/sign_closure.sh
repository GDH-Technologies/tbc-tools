#!/usr/bin/env bash
# Sign a packed closure:
#   sign_closure.sh <unsigned.tar> <manifest.json> <secret-key-file> <out.tar> [<public-key-file>]
#
# Unpacks the binary cache make_closure.sh wrote, signs every path in it with
# the secret key, and writes the signed cache to <out.tar>. Only the .narinfo
# files change: the NAR files are checked to be the same bytes before and
# after, so what is published is what the install test ran on.
#
# The checks run in the PR's install job with a throwaway key, and in the
# release job with the real one (the `release` environment's NIX_SIGNING_KEY).
# With <public-key-file> (ci/gdh/nix-signing-key.pub in the release) the secret
# key must be that key's other half, so a release can never be signed with a
# key the machines do not trust.
set -euo pipefail

usage="usage: sign_closure.sh <unsigned.tar> <manifest.json> <secret-key-file> <out.tar> [<public-key-file>]"
UNSIGNED="${1:?$usage}"
MANIFEST="${2:?$usage}"
KEY="${3:?$usage}"
OUT="${4:?$usage}"
EXPECTED_PUBLIC="${5:-}"

public="$(nix key convert-secret-to-public < "$KEY")"
key_name="${public%%:*}"
if [ -n "$EXPECTED_PUBLIC" ]; then
  expected="$(tr -d '[:space:]' < "$EXPECTED_PUBLIC")"
  if [ "$public" != "$expected" ]; then
    echo "sign_closure.sh: the secret key is '$key_name', not the other half of $EXPECTED_PUBLIC" >&2
    exit 1
  fi
fi

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cache="$work/cache"
mkdir "$cache"
tar --extract --file "$UNSIGNED" --directory "$cache"

mapfile -t paths < <(python3 -c '
import json, sys
print("\n".join(json.load(open(sys.argv[1]))["paths"]))' "$MANIFEST")
if [ "${#paths[@]}" -eq 0 ]; then
  echo "sign_closure.sh: $MANIFEST names no paths" >&2
  exit 1
fi
# The manifest comes from the build job, and its entries become arguments to a
# nix command that holds the key: each must be a store path and nothing else,
# and they must be exactly the paths the tar carries, so the key never signs a
# path nobody listed.
store_path='^/nix/store/[0-9a-df-np-sv-z]{32}-[A-Za-z0-9+._?=-]+$'
for path in "${paths[@]}"; do
  if [[ ! "$path" =~ $store_path ]]; then
    echo "sign_closure.sh: the manifest names '$path', which is not a store path" >&2
    exit 1
  fi
done
listed="$(printf '%s\n' "${paths[@]}" | LC_ALL=C sort)"
packed="$(sed -n 's/^StorePath: //p' "$cache"/*.narinfo | LC_ALL=C sort)"
if [ "$listed" != "$packed" ]; then
  echo "sign_closure.sh: the manifest's paths are not the tar's paths" >&2
  diff <(echo "$listed") <(echo "$packed") >&2 || true
  exit 1
fi

(cd "$cache" && find nar -type f -print0 | sort -z | xargs -0 sha256sum) > "$work/nars.before"
if grep --quiet '^Sig:' "$cache"/*.narinfo; then
  echo "sign_closure.sh: $UNSIGNED is already signed" >&2
  exit 1
fi

nix store sign --store "file://$cache" --key-file "$KEY" "${paths[@]}"

# Every path has exactly our signature, and Nix accepts it for that key alone.
for path in "${paths[@]}"; do
  hash="$(basename "$path")"
  info="$cache/${hash%%-*}.narinfo"
  if [ "$(grep --count '^Sig:' "$info")" -ne 1 ] || ! grep --quiet "^Sig: $key_name:" "$info"; then
    echo "sign_closure.sh: $info does not carry exactly one $key_name signature" >&2
    exit 1
  fi
done
nix store verify --store "file://$cache" --trusted-public-keys "$public" --sigs-needed 1 "${paths[@]}"

(cd "$cache" && find nar -type f -print0 | sort -z | xargs -0 sha256sum) > "$work/nars.after"
if ! cmp --silent "$work/nars.before" "$work/nars.after"; then
  echo "sign_closure.sh: signing changed a NAR file" >&2
  diff "$work/nars.before" "$work/nars.after" >&2 || true
  exit 1
fi

mkdir -p "$(dirname "$OUT")"
(
  cd "$cache"
  tar --create --file "$work/signed.tar" \
    --sort=name --mtime='@0' --owner=0 --group=0 --numeric-owner \
    -- nix-cache-info *.narinfo nar
)
mv "$work/signed.tar" "$OUT"
echo "sign_closure.sh: ${#paths[@]} paths signed with $key_name -> $OUT"

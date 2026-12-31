#!/usr/bin/env bash
# Install Nix on a GitHub-hosted Linux runner: install_nix.sh
#
# The org allows only GitHub's own actions, so there is no cachix or Determinate
# action here. This downloads the official release tarball, checks it against
# the SHA-256 pinned below, and runs its own installer in daemon mode: builds
# then run sandboxed under the nix daemon, as they do on wm, and the job's user
# is an ordinary, untrusted nix user, as an operator is on a fleet machine.
#
# To move to another Nix: change NIX_VERSION and NIX_SHA256 together. The
# checksum is the one releases.nixos.org publishes beside the tarball
# (<url>.sha256). Keep the version at the fleet's (`nix --version` on wm).
#
# With GITHUB_TOKEN set, flake inputs are fetched from github.com with it, so
# the runner's shared address does not run into the anonymous rate limit.
set -euo pipefail

NIX_VERSION="2.35.6"
NIX_SHA256="b12ab64a291e41846b9da37b7f56eafa7683deaa267bafb2ed43440ab2f45f13"

if [ "$(uname -s)-$(uname -m)" != "Linux-x86_64" ]; then
  echo "install_nix.sh: only Linux x86_64 is pinned here, this is $(uname -s) $(uname -m)" >&2
  exit 1
fi
: "${GITHUB_PATH:?install_nix.sh runs inside a GitHub Actions job}"
: "${GITHUB_ENV:?install_nix.sh runs inside a GitHub Actions job}"

name="nix-${NIX_VERSION}-x86_64-linux"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

curl --fail --silent --show-error --location --retry 3 \
  --output "$work/$name.tar.xz" \
  "https://releases.nixos.org/nix/nix-${NIX_VERSION}/$name.tar.xz"
echo "$NIX_SHA256  $work/$name.tar.xz" | sha256sum --check --quiet -
tar -xJf "$work/$name.tar.xz" -C "$work"

"$work/$name/install" --daemon --yes --no-channel-add --no-modify-profile

# Flakes for every client and for the daemon.
echo "experimental-features = nix-command flakes" | sudo tee -a /etc/nix/nix.conf > /dev/null
sudo systemctl restart nix-daemon

echo "/nix/var/nix/profiles/default/bin" >> "$GITHUB_PATH"
{
  echo "NIX_CONFIG<<EOF"
  echo "experimental-features = nix-command flakes"
  if [ -n "${GITHUB_TOKEN:-}" ]; then
    echo "access-tokens = github.com=${GITHUB_TOKEN}"
  fi
  echo "EOF"
} >> "$GITHUB_ENV"

/nix/var/nix/profiles/default/bin/nix --version

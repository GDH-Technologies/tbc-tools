# Hosted checks and releases on the GDH fork

Fork-local notes for `GDH-Technologies/tbc-tools`. None of this exists upstream.

Two workflows run on GitHub's own runners and build tbc-tools **once**, as a release the
fleet installs through the toolkit's pin (`GDH-Technologies/digitization-toolkit`,
`config/tools.toml`). They are the first half of issue #96. The second half moves the
version commit and tag into the hosted release and deletes the six self-hosted workflows
(`gdh-release.yml`, `self-hosted-*.yml`). Until then those still run beside these: a merge
to `main` that changes shipped code is still versioned, built on wm and deployed with nix.

| File | Runs on | What it does |
|---|---|---|
| `workflows/gdh-checks.yml` | every pull request to `main`; called by the release | lint and guardrails, `nix build` with ctest, packs the closure, installs it on a fresh machine |
| `workflows/gdh-hosted-release.yml` | by hand: on a version tag (publish) or on `main` (rehearsal) | calls the checks, signs the closure, attests the files, publishes them through a draft |
| `workflows/actions.lock` | | pins every action those two files use to one commit |
| `../ci/gdh/install_nix.sh` | | installs Nix on a runner, version and checksum pinned |
| `../ci/gdh/make_closure.sh` | | packs a built tbc-tools: our store paths as a binary cache, and the manifest |
| `../ci/gdh/sign_closure.sh` | | signs a packed closure |
| `../ci/gdh/install_closure.sh` | | installs a release on a machine; the reference for the toolkit's installer |
| `../ci/gdh/test_install_closure.sh` | | the install test (fresh runners only) |
| `../ci/gdh/nix-signing-key.pub` | | the public half of the release key |

**Never name a self-hosted runner in either workflow** (`ci/gdh/check_ci.py` refuses one).
This repo is public. GitHub's runners cost nothing here, and a pull request from a fork
gets a read-only token and no secrets, so these files need no same-repo guard.

## What a release holds

Three files, for Linux x86_64. `<version>` is the tag without its `v`
(`v3.3.4-gdh-1.4` → `3.3.4-gdh-1.4`).

| Role in the toolkit's pin | File | Glob for the pin |
|---|---|---|
| `closure` | `tbc-tools-<version>-x86_64-linux.nixcache.tar` | `tbc-tools-*-x86_64-linux.nixcache.tar` |
| `manifest` | `tbc-tools-<version>-x86_64-linux.json` | `tbc-tools-*-x86_64-linux.json` |
| | `SHA256SUMS` | |

**The closure** is a Nix binary cache in a plain tar: `nix-cache-info`, one `.narinfo` per
store path, and the zstd NAR files under `nar/`. It holds only **our own** paths, the ones
cache.nixos.org does not serve. For 3.3.4-gdh-1.3 that is 15 of the closure's 359 paths,
223 MB packed: tbc-tools itself, the ONNX Runtime download, and the upscale models. Every
path in it is signed with our key.

**The manifest** says what the tar is for:

| Key | Holds |
|---|---|
| `schema` | `1` |
| `version`, `system` | `3.3.4-gdh-1.4`, `x86_64-linux` |
| `store_path` | the tbc-tools store path; the programs are `<store_path>/bin/<name>` |
| `nar_hash` | that path's NAR hash, as `nix-store --query --hash` prints it |
| `bin` | every program in `bin/` (22) |
| `closure_file` | the tar's name |
| `paths` | the store paths in the tar, references first |
| `substituter`, `substituted_paths` | the rest of the closure, and where it comes from: `https://cache.nixos.org` |

The CUDA build, macOS and Windows are not released here yet. `air0` keeps installing with
nix from GitHub until there is a macOS file.

## How a machine installs one

`ci/gdh/install_closure.sh <manifest> <closure tar> <gc-root link>`, as an ordinary user
through the nix daemon. No root, and no `trusted-users` entry. **Check both files against
the release first** (the toolkit pins their SHA-256): the daemon checks our signature on
every path from the tar, but it cannot tell a forged manifest from a real one. The script
only refuses a manifest whose entries are not store paths.

1. `nix build --no-link` the manifest's `substituted_paths`. They come from
   cache.nixos.org, whose key Nix trusts by default. Paths the machine already has are not
   fetched again.
2. Unpack the tar and `nix copy --no-recursive --from file://<folder>` the manifest's
   `paths`. The daemon refuses a path our key did not sign.
3. `nix-store --realise <store_path> --add-root <link>`, so the machine's nix never
   collects it (wm's `nix.conf` collects unrooted paths when the disk fills).

The machine's `nix.conf` must trust our key. This is one line, set through the toolkit's
`infra/`, followed by a restart of the nix daemon:

```text
extra-trusted-public-keys = gdh-tbc-tools-1:/P8tqT/yg0Lk3ActD0vQkKH2abqdAsT1D9vJbQClHlQ=
```

Things to know:

- **A store path that is already there is kept.** Nix never replaces a valid path, and the
  store path is named for the inputs, not for the bytes. A machine that built this version
  itself (wm, and every machine the self-hosted deploy copied wm's build to) keeps that
  build, without our signature. If its bytes differ from the release's,
  `install_closure.sh` prints a warning with both hashes. For 3.3.4-gdh-1.3 they did not
  differ: GitHub's build and wm's had the same NAR hash for all 15 paths (2026-12-31). This
  ends with the cut-over, when nothing builds locally any more.
- **The install needs cache.nixos.org** for the paths the tar leaves out, the first time a
  machine sees them.
- `tbc-video-export` is a script that runs on the machine's own Python (3.10 or newer), as
  it does from the nix profile today.

## The checks (`gdh-checks.yml`)

1. **lint**: actionlint (from the flake's locked nixpkgs, with shellcheck) and
   `gh actions-lock --verify` over our two hosted files. Then what
   `self-hosted-guardrails.yml` runs on wm, so that file can be deleted at the cut-over:
   upstream's guardrails, the `ci/gdh` tests, `check_ci.py`, "the PR leaves `.gdh-version`
   alone", and "ctest runs inside the package build".
2. **build**: `nix build .#`, which compiles tbc-tools and runs ctest inside the build.
   Then `make_closure.sh` packs it, unsigned, and the job uploads the tar and the manifest.
3. **install**: a second, fresh runner. `sign_closure.sh` signs the tar with a throwaway
   key made in the job, then `test_install_closure.sh` checks that the job's user is not a
   trusted nix user, that the daemon **refuses** the closure before the key is trusted,
   that it installs once it is, that the installed path is the build that was packed, and
   that `smoke_installed.sh` and all the programs run.

Things that are easy to break:

- **The org allows only GitHub's own actions** (`allowed_actions: selected`, no patterns).
  The usual Nix install and Nix cache actions would be refused. Nix comes from
  `install_nix.sh`; to change its version, change the version and the checksum there
  together.
- **There is no Nix store cache**, so every run downloads the build's dependencies from
  cache.nixos.org and compiles tbc-tools. The first run took 19.5 minutes to build, of
  which ctest was 11.7 (77 tests, serial), and under a minute to install.
- **Nix will not write a path into a binary cache unless everything it references is in
  that cache too.** `make_closure.sh` therefore copies the whole closure and then deletes
  the nixpkgs paths from the folder. Reading from a cache has no such rule.
- **"Ours" means "cache.nixos.org did not sign it"** (`nix path-info --sigs`). A nixpkgs
  path that the cache could not serve and the runner had to build is packed too, which is
  what a machine needs.
- **The tar has sorted names, no times and no owners**, so packing the same build twice on
  one machine gives the same file. Two machines give different files for the same NARs
  (the zstd output differs), so compare NAR hashes, not tars. Signing changes only the
  `.narinfo` files; `sign_closure.sh` checks the NAR files stay the same.
- **Nothing under `ci/` or `.github/` is part of the Nix source** (`flake.nix`, `tbcSrc`).
  A change to these files alone builds the same store path as the commit before it, and
  cuts no release.
- **After adding or changing a `uses:` line**, run
  `gh actions-lock .github/workflows/gdh-checks.yml .github/workflows/gdh-hosted-release.yml`
  and commit the workflow and `actions.lock` together (`gh extension install
  github/gh-actions-lock` once). Always name the two files: with no argument the tool scans
  and fixes every workflow, upstream's included.

## A release (`gdh-hosted-release.yml`)

**This repo's releases are immutable** (Settings → Releases; `gh api
repos/GDH-Technologies/tbc-tools/immutable-releases`). Once published, the files and the
tag cannot change, and **a tag name can never be used again**, not even after the release
is deleted. So everything that can fail happens while the release is a draft:

1. `build`: `gdh-checks.yml`, called as it is. A release is built by the steps a pull
   request was checked with.
2. `sign`: checks that the tag, `.gdh-version` and the build agree and that the tag is a
   commit of `main`, then signs the closure with the release key and records the two
   files' SHA-256.
3. `verify`: the install test again, on the signed file, on a fresh runner that trusts
   only the committed public key.
4. `publish`: checks the files against the digests `sign` recorded; writes `SHA256SUMS`;
   attests the three files; creates a **draft** release; compares the draft's file names
   with the built ones and runs `gh attestation verify --deny-self-hosted-runners` on
   each; **publishes**; then runs `gh release verify` and `gh release verify-asset`.

**Who holds what** (`check_ci.py` enforces the last three columns):

| Job | Runs the built programs | Signing key | Write access | `release` environment |
|---|---|---|---|---|
| `build` (the checks) | yes | no | no | no |
| `sign` | no | yes | no | yes |
| `verify` | yes | no | no | no |
| `publish` | no | no | yes | yes |

So nothing a build produced ever runs beside the key or the write token, and the job that
can sign cannot publish. The `release` environment may be used only from `main` and from
tags `v*-gdh-*`.

**Who may create a version tag is the real limit on what can be released.** The `sign` job
refuses a tag that is not a commit of `main`, which catches a tag put on a branch by
mistake. It cannot stop someone with push access who tags a commit that has removed that
check. A tag ruleset for `v*-gdh-*`, or a required reviewer on the `release` environment,
would; neither is set.

The attest step is in `gdh-hosted-release.yml` and must stay there. An attestation made
inside a called workflow is signed as that workflow, and the toolkit's plain
`gh attestation verify <file> -R GDH-Technologies/tbc-tools` would then fail without
`--signer-workflow`.

### The signing key

`gdh-tbc-tools-1`. Its private half exists only as the secret `NIX_SIGNING_KEY` of the
`release` environment (made 2026-12-31 by piping `nix key generate-secret` into
`gh secret set`; it was never written to a disk). Its public half is
`ci/gdh/nix-signing-key.pub`, and `sign_closure.sh` refuses to sign a release with any key
that is not that file's other half.

If the key is lost or leaked: make `gdh-tbc-tools-2` the same way, commit its public half,
add it to the machines' `nix.conf` (and take the old one out if it leaked), and cut a new
release. Published releases cannot be re-signed.

### Cutting one

1. **Rehearse.** A run on `main` goes down the same path with a draft named
   `rehearsal-<run id>`, deletes it at the end and publishes nothing. A draft makes no tag.

   ```bash
   gh workflow run gdh-hosted-release.yml -R GDH-Technologies/tbc-tools --ref main
   ```

2. **Run it on the tag.** The tag must already exist (`gdh-release.yml` makes one on every
   merge that changes shipped code), and its commit must contain this workflow, so tags
   older than this file cannot be released.

   ```bash
   gh workflow run gdh-hosted-release.yml -R GDH-Technologies/tbc-tools --ref v3.3.4-gdh-1.4
   ```

   A tag push cannot start it: the tags are pushed with the job's own token, and GitHub
   starts no workflow from such a push.

3. **Pin it in the toolkit** (`scripts/deploy/bump_tool.py` there, `docs/runbooks/tool-pins.md`).

If the run fails before "Publish", fix the cause and run it again: the next run replaces
the draft. A fix that needs a new commit needs a new tag, because the tag is where the
workflow file is read from.

### Checking a release by hand

```bash
gh release verify v3.3.4-gdh-1.4 -R GDH-Technologies/tbc-tools
```

```bash
gh release verify-asset v3.3.4-gdh-1.4 <file> -R GDH-Technologies/tbc-tools
```

```bash
gh attestation verify <file> -R GDH-Technologies/tbc-tools --deny-self-hosted-runners
```

The signatures inside the tar, after unpacking it into `<folder>`:

```bash
nix store verify --store file://<folder> --sigs-needed 1 --trusted-public-keys "$(cat ci/gdh/nix-signing-key.pub)" <the manifest's paths>
```

## Not covered

- macOS (`air0`), Windows and the CUDA build have no release file. Their self-hosted
  checks still run.
- The install test runs on Ubuntu with Python 3.12, not on Fedora 45 with Python 3.15.
- `tbc-analyse` is only started with `--version` on an offscreen display; no window is
  ever opened.
- No job compares the hosted build with wm's build of the same store path. It was done by
  hand once (see "A store path that is already there is kept").
- The checks are not required on `main`, and Dependabot does not update `actions.lock` or
  the Nix pin in `install_nix.sh`.

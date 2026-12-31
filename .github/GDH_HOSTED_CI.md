# Checks and releases on the GDH fork

Fork-local notes for `GDH-Technologies/tbc-tools`. None of this exists upstream.

**No workflow in this repo runs on a GDH machine.** Two workflows, both on GitHub's own
runners, check every pull request and turn a merge into a release. They build tbc-tools
**once**, and the Linux fleet installs that build through the toolkit's pin
(`GDH-Technologies/digitization-toolkit`, `config/tools.toml`). Nothing here installs
anything on a machine.

This is issue #96. Its first half (2026-12-31) added the hosted checks and the signed
release. Its second half moved the version commit and tag into the release workflow and
deleted the six self-hosted workflows (`self-hosted-*.yml` and the old `gdh-release.yml`,
which versioned on wm and installed on every machine with nix).

| File | Runs on | What it does |
|---|---|---|
| `workflows/gdh-checks.yml` | every pull request to `main`; called by the release | lint and guardrails, `nix build` with ctest, packs the closure, installs it on a fresh machine |
| `workflows/gdh-release.yml` | a push to `main` that changes shipped code; by hand on `main` | versions, builds (by calling the checks), signs, attests, publishes through a draft, and makes the version commit and tag |
| `workflows/actions.lock` | | pins every action those two files use to one commit |
| `../ci/gdh/check_ci.py` | | the fork's rules for those two files, with a test per rule |
| `../ci/gdh/install_nix.sh` | | installs Nix on a runner, version and checksum pinned |
| `../ci/gdh/make_closure.sh` | | packs a built tbc-tools: our store paths as a binary cache, and the manifest |
| `../ci/gdh/sign_closure.sh` | | signs a packed closure |
| `../ci/gdh/install_closure.sh` | | installs a release on a machine; the reference for the toolkit's installer |
| `../ci/gdh/test_install_closure.sh` | | the install test (fresh runners only) |
| `../ci/gdh/smoke_installed.sh` | | starts the programs of an installed build |
| `../ci/gdh/nix-signing-key.pub` | | the public half of the release key |

**Never name anything but one of GitHub's runner labels in either workflow.**
`check_ci.py` refuses `self-hosted`, and also a bare custom label (`runs-on: wm-light`
reaches one of our runners without that word), a list, a runner group and an expression.
It refuses any workflow file that is neither one of these two nor one of upstream's six,
which stay byte-identical to upstream and disabled in this repo's settings. This repo is
public. GitHub's runners cost nothing here, and a pull request from a fork gets a
read-only token and no secrets, so these files need no same-repo guard.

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

The CUDA build, macOS and Windows are not released (see "Not covered").

## How the machines get it

| Machine | Gets tbc-tools from |
|---|---|
| wf1, lws, cs0 | the toolkit's pin only |
| wm | the toolkit's pin for everything the toolkit runs, and a development build in `rdodge`'s nix profile, upgraded by hand (below) |
| air0, win0 | nothing new. They keep 3.3.4-gdh-1.4, the last build the old deploy installed |

A new version reaches the Linux fleet when a toolkit pull request bumps the pin
(`scripts/deploy/bump_tool.py` there, `docs/runbooks/tool-pins.md`) and is promoted through
the toolkit's tiers. No merge here changes a machine.

### How a machine installs one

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
3. Refuse a store path whose bytes are not the release's (below).
4. `nix-store --realise <store_path> --add-root <link>`, so the machine's nix never
   collects it (wm's `nix.conf` collects unrooted paths when the disk fills).

The machine's `nix.conf` must trust our key. This is one line, set through the toolkit's
`infra/`, followed by a restart of the nix daemon:

```text
extra-trusted-public-keys = gdh-tbc-tools-1:/P8tqT/yg0Lk3ActD0vQkKH2abqdAsT1D9vJbQClHlQ=
```

Things to know:

- **A store path that is already there is kept, and another build of a released version
  is refused.** Nix never replaces a valid path, and the store path is named for the
  source, not for the bytes. A machine where someone built a released version by hand
  keeps that build. When its bytes are the release's, nothing is wrong: GitHub's build and
  wm's had the same NAR hash for all 15 paths of 3.3.4-gdh-1.3 and of 3.3.4-gdh-1.4. When
  they differ, `install_closure.sh` stops with both hashes and names the path for root to
  delete. Before the cut-over this was a warning, because every machine then had wm's copy
  of each version.
- **The install needs cache.nixos.org** for the paths the tar leaves out, the first time a
  machine sees them.
- `tbc-video-export` is a script that runs on the machine's own Python (3.10 or newer).

### A development build on wm

wm keeps the `tbc-tools` entry in `rdodge`'s nix profile. Nothing upgrades it any more;
do it by hand when you want the checkout's `main` installed. It builds on wm and runs
ctest inside the build, bounded by `/etc/nix/nix.conf`.

```bash
git -C ~/Repos/tbc-tools fetch origin main:main
```

(With `main` checked out, use `git -C ~/Repos/tbc-tools pull --ff-only` instead.)

```bash
nix profile upgrade -L tbc-tools
```

```bash
decode-desktop-sync
```

- **The entry must stay pinned to `git+file:///home/rdodge/Repos/tbc-tools?ref=refs/heads/main`.**
  A bare `git+file://` URL follows whatever branch is checked out. Re-pin with
  `nix profile remove tbc-tools`, then
  `nix profile install "git+file://$HOME/Repos/tbc-tools?ref=refs/heads/main"`.
- `decode-desktop-sync` is required after every upgrade: a nix profile registers no
  desktop entry, file type or icon (`INSTALL.md`). tbc-analyse's launcher on wm comes from
  this entry.
- **A terminal on wm may find this build before the pinned one**, depending on where the
  nix profile sits on `PATH`. The toolkit's apps and workers are not affected: each puts
  its own tier's `tools/bin` first.
- For a quick try, skip the install: `nix run .#` or `nix develop` and the build tree.

## The checks (`gdh-checks.yml`)

1. **lint**: actionlint (from the flake's locked nixpkgs, with shellcheck) and
   `gh actions-lock --verify` over our two files. Then upstream's guardrails, the `ci/gdh`
   tests, `check_ci.py`, "the PR leaves `.gdh-version` alone", and "ctest runs inside the
   package build".
2. **build**: `nix build .#`, which compiles tbc-tools and runs ctest inside the build.
   Then `make_closure.sh` packs it, unsigned, and the job uploads the tar and the manifest.
3. **install**: a second, fresh runner. `sign_closure.sh` signs the tar with a throwaway
   key made in the job, then `test_install_closure.sh` checks that the job's user is not a
   trusted nix user, that the daemon **refuses** the closure before the key is trusted,
   that it installs once it is, that the installed path is the build that was packed, and
   that `smoke_installed.sh` and all the programs run.

These are the only checks a pull request gets, so `pull_request` is not path-filtered.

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
  `gh actions-lock .github/workflows/gdh-checks.yml .github/workflows/gdh-release.yml`
  and commit the workflow and `actions.lock` together (`gh extension install
  github/gh-actions-lock` once). Always name the two files: with no argument the tool scans
  and fixes every workflow, upstream's included. It does not remove the entry of a workflow
  that was renamed or deleted; take that out by hand.

## A release (`gdh-release.yml`)

**Merging a pull request that changes shipped code is a release.** Nothing to do by hand.
The shipped paths are `SHIPPED_PATHS` in `scripts/gdh_version.py` (`src/`, `scripts/`, the
CMake files, `vcpkg.json`, the flake); the workflow's `push` paths are the same list, and
`check_ci.py` holds them equal. Pull requests never touch `.gdh-version`.

**This repo's releases are immutable** (Settings → Releases; `gh api
repos/GDH-Technologies/tbc-tools/immutable-releases`). Once published, the files and the
tag cannot change, and **a tag name can never be used again**, not even after the release
is deleted. So everything that can fail happens before the tag exists:

1. `plan`: takes the latest `main` and works out the next version with
   `gdh_version.py next`. No release when nothing shipped changed since the last tag, or
   when every pending pull request is labelled `no-release`. A breaking commit gives the
   next major, a moved upstream version restarts at `<upstream>-gdh-1.0`, anything else the
   next minor.
2. `build`: `gdh-checks.yml`, called as it is, with that version written into
   `.gdh-version` first. A release is built by the steps a pull request was checked with.
3. `sign`: checks the built files' names and version, signs the closure with the release
   key and records the two files' SHA-256.
4. `verify`: the install test again, on the signed file, on a fresh runner that trusts
   only the committed public key.
5. `publish`, in this order:
   1. checks the files against the digests `sign` recorded, writes `SHA256SUMS`, attests
      the three files;
   2. makes the version commit (`chore(release): <version>`, github-actions bot) and its
      annotated tag **in the job only**, with `gdh_version.py release`, and refuses to go on
      unless that commit's git tree is the tree `build` built;
   3. creates a **draft** release, compares its file names with the built ones and runs
      `gh attestation verify --deny-self-hosted-runners` on each;
   4. pushes the version commit to `main` and the tag in one atomic push. **This is the
      first moment the tag exists**;
   5. publishes the draft, then runs `gh release verify` and `gh release verify-asset`.

**The build comes before the commit it is the build of.** That is sound because the Nix
build depends only on file content (`tbcSrc` in `flake.nix`: no commit id, no `.git`). The
working tree with the new `.gdh-version` gives the same store path as the version commit.
Step 5.2 holds it in every run, and it was measured once by hand: both gave
`/nix/store/8x0xqmzb…-tbc-tools-3.3.4-gdh-1.5` and git tree `732790c2` on `fc456915`
(2026-12-31).

**Who holds what** (`check_ci.py` enforces the last three columns):

| Job | Runs the built programs | Signing key | Write access | `release` environment |
|---|---|---|---|---|
| `plan` | no | no | no | no |
| `build` (the checks) | yes | no | no | no |
| `sign` | no | yes | no | yes |
| `verify` | yes | no | no | no |
| `publish` | no | no | yes | yes |

So nothing a build produced ever runs beside the key or the write token, and the job that
can sign cannot publish.

**Only `main`'s copy of this workflow can sign.** The `release` environment may be used
from `main` only, and every run starts on `main`: a release, a rehearsal and a retry
alike. A run is never started on a tag, so a tag pushed onto some other commit, with a
changed workflow in it, gets nothing signed. `sign` and `publish` check out a commit by
its id, and each proves with plain git that it is a commit of `main` before running
anything from it (GitHub serves any fork's commit by its id). What is left is who may
push to `main`, which is who may merge.

The attest step is in `gdh-release.yml` and must stay there. An attestation made inside a
called workflow is signed as that workflow, and the toolkit's plain
`gh attestation verify <file> -R GDH-Technologies/tbc-tools` would then fail without
`--signer-workflow`. The attestation names the commit the run was started on. That is the
version commit's parent, or an earlier commit of `main` when the run waited behind another.

Other things to know:

- **Two quick merges become one release.** Runs wait in one queue and a waiting run always
  releases the latest `main`.
- **When `main` moves while a run builds** (about 25 minutes), the push in step 5.4 is
  refused and nothing is tagged. The job then starts a new run on `main` itself and ends
  red with "main moved". It does that only when `main` really moved, so a push refused for
  another reason cannot loop.
- **A draft that was not published is deleted at the end of the run**, a rehearsal's and a
  failed run's alike.
- **The push needs no bypass today.** `main`'s ruleset only forbids deleting it and
  rewriting it. If it ever requires pull requests, the job's token will be refused, and
  by users' reports GitHub does not accept its own Actions app as a bypass actor.
- A push made with the job's own token starts no workflow, so the version commit starts no
  second release, and a GDH tag never starts upstream's `release.yml`.

### The signing key

`gdh-tbc-tools-1`. Its private half exists only as the secret `NIX_SIGNING_KEY` of the
`release` environment (made 2026-12-31 by piping `nix key generate-secret` into
`gh secret set`; it was never written to a disk). Its public half is
`ci/gdh/nix-signing-key.pub`, and `sign_closure.sh` refuses to sign a release with any key
that is not that file's other half.

If the key is lost or leaked: make `gdh-tbc-tools-2` the same way, commit its public half,
add it to the machines' `nix.conf` (and take the old one out if it leaked), and cut a new
release. Published releases cannot be re-signed.

### By hand

Always on `main`. The workflow refuses any other ref, and so does the environment.

**Rehearse.** The whole path with a draft named `rehearsal-<run id>`. The version commit
and tag are made in the job only, the push is `git push --dry-run`, and the draft is
deleted. It publishes nothing and leaves no tag. With nothing pending it rehearses the
version a forced `minor` would make.

```bash
gh workflow run gdh-release.yml -R GDH-Technologies/tbc-tools --ref main -f rehearsal=true
```

**Release what is pending**, after a run that failed for a passing reason:

```bash
gh workflow run gdh-release.yml -R GDH-Technologies/tbc-tools --ref main
```

**Force a release** with nothing shipped (a rebuild), as a minor or a major:

```bash
gh workflow run gdh-release.yml -R GDH-Technologies/tbc-tools --ref main -f level=minor
```

**Retry a tag that has no release.** Only when the push in step 5.4 worked and the publish
call after it failed: the run's summary then prints this command. It builds the tag's
commit again and publishes it. The tag must be on `main` and must have been cut by this
workflow (older tags have no `ci/gdh` scripts to build with).

```bash
gh workflow run gdh-release.yml -R GDH-Technologies/tbc-tools --ref main -f tag=v3.3.4-gdh-1.5
```

A run that fails before the push leaves nothing behind: fix the cause and release what is
pending. Then **pin the new release in the toolkit**.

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

- **macOS and Windows are not built, tested or released.** Their self-hosted checks went
  with the cut-over and nothing replaced them, so a pull request that breaks either
  platform passes. The lint job still asks Nix whether ctest runs inside the macOS package
  build, which is an evaluation, not a build. The CUDA build has no release file either.
- **A real release's push and publish are not rehearsed.** A rehearsal stops at
  `git push --dry-run`, which shows that `main` has not moved but not that the push is
  allowed.
- A rehearsal signs and attests files named for a version that may never be released, or
  that a later release builds from other code. They live 7 days as a run's artifacts. The
  toolkit pins a release's SHA-256, so they cannot be installed through the pin.
- The install test runs on Ubuntu with Python 3.12, not on Fedora 45 with Python 3.15.
- `tbc-analyse` is only started with `--version` on an offscreen display; no window is
  ever opened.
- No job compares the hosted build with a hand build of the same store path. It was done
  by hand twice (see "A store path that is already there is kept").
- The checks are not required on `main`, and Dependabot does not update `actions.lock` or
  the Nix pin in `install_nix.sh`.

---
name: sync-upstream
description: tbc-tools' repo profile for the generic sync-fork procedure. Merges harrypm/tbc-tools (a release tag, or harrypm/main when asked) into the GDH fork on a dated chore branch. Supplies this repo's remotes, preflight flags, invariants, build and test commands, and how the fork's gdh version is minted and checked.
when_to_use: Use when asked to sync, merge, pull or update tbc-tools to an upstream release, or when `git log origin/main..harrypm/main` is non-empty.
allowed-tools:
  - Bash(git fetch *)
  - Bash(git log *)
  - Bash(git diff *)
  - Bash(git merge *)
  - Bash(git branch -m *)
  - Bash(git status *)
  - Bash(git show *)
  - Bash(git ls-remote *)
  - Bash(gdh-sync-preflight *)
  - Bash(bash ci/run_local_ci_parity.sh *)
  - Bash(python3 -m unittest *)
  - Bash(nix develop *)
  - Bash(nix eval *)
  - mcp__plugin_github_github__create_pull_request
---

# tbc-tools: syncing with harrypm/tbc-tools

The procedure is the generic **sync-fork** skill (`/gdh-skills:sync-fork`, from gdh-claude).
Load it and follow it. This file is the repo profile it asks for.

## Profile

| Field | tbc-tools |
| --- | --- |
| Remotes | `origin` = GDH-Technologies/tbc-tools (the fork). `harrypm` = harrypm/tbc-tools (the upstream). The remote named `upstream` is simoninns/ld-decode-tools: it is NOT the sync source, sits outside the trust boundary, and is hard-blocked. Never fetch from it or merge it |
| Base | `origin/main` |
| Default target | harrypm's newest plain `vX.Y.Z` tag (`git ls-remote --tags harrypm`). Use `harrypm/main` when asked. If `harrypm/main` is past the tag, ask which |
| Worktree | `EnterWorktree` name `merge-upstream-YYYY-MM-DD`: Claude Code's native worktree, under `.claude/worktrees/merge-upstream-YYYY-MM-DD` on branch `worktree-merge-upstream-YYYY-MM-DD`, based on `origin/main`. Rename the branch first: `git branch -m chore/merge-upstream-YYYY-MM-DD`. Then run `git submodule update --init --recursive` inside it. Check `git status --short --branch` and `git merge-base --is-ancestor origin/main HEAD` |
| Upstream-owned | `development-logs/*`, `prompt_readme*`, `src/tbc-video-export/*`, `AGENTS.md`. Kept byte-identical to upstream (take upstream's side verbatim, CRLF included): `.github/workflows/{build_linux_tools,build_macos_tools,build_windows_tools,release,tests,publish_cuda_plugin}.yml`, `ci/check_ci_contracts.py`, `ci/tests/*`, `ci/run_local_ci_parity.sh`, `ci/verify_linux_bundle.sh` (since 2026-11-17) |
| Fork-only | `.claude/*`, `.gdh-version`, `scripts/gdh_version.py`, `ci/gdh/*`, `.github/workflows/gdh-checks.yml`, `.github/workflows/gdh-release.yml`, `.github/workflows/actions.lock`, `.github/GDH_HOSTED_CI.md`, `src/tbc-segments/*`. A conflict in one of these paths is a leak. (`src/tbc-export-metadata/` is shared: it exists upstream, and the fork only adds files to it) |
| Agent files | `.claude/` is hidden by `.git/info/exclude`, except this profile, which is tracked (#84). `.claude/CLAUDE.md` stays untracked in the main checkout and never goes into a PR. Mirror new upstream constraints into the main checkout's `.claude/CLAUDE.md`, and list them in the PR body |
| PR | `/github:open-pr` (GitHub MCP `create_pull_request`, draft); the `github@gdh` plugin's hook appends the provenance footer. The repo has no kind labels, and past PRs carry none. Label each follow-on commit fork-only or upstream-bound in its message and in the PR body |

Preflight:

```bash
gdh-sync-preflight --base origin/main --target <ref> --upstream harrypm \
  --watch 'AGENTS.md' --watch 'development-logs/*' --watch 'prompt_readme*' --watch 'DEV_NOTES.md' \
  --watch 'dev-notes/*' --watch '.github/*' --watch 'flake.nix' --watch 'vcpkg.json' --watch 'CMakeLists.txt' \
  --invariant 'flake.nix' --invariant 'CMakeLists.txt' --invariant 'src/tbc-analyse/CMakeLists.txt' \
  --invariant 'src/tbc-analyse/configuration.*' --invariant 'src/tbc-analyse/exportdialog.cpp' \
  --invariant 'src/tbc-analyse/tbcsource.cpp' --invariant 'src/tbc-analyse/mainwindow.cpp' \
  --invariant 'src/library/tbc/sqliteio*' \
  --fork-only '.claude/*' --fork-only '.gdh-version' --fork-only 'scripts/gdh_version.py' \
  --fork-only 'ci/gdh/*' --fork-only '.github/workflows/gdh-*' \
  --fork-only '.github/workflows/actions.lock' --fork-only '.github/GDH_HOSTED_CI.md' \
  --fork-only 'src/tbc-segments/*'
```

Fetch with `git fetch --no-tags harrypm`, so upstream tags never land locally. The merge
takes the tag's SHA, and the message names the tag.

## Invariants: where the fork's side wins, or both sides are kept

- **`flake.nix` version.** Keep the fork's `packageVersion` expression. It reads
  `.gdh-version` only when that file names the same upstream base as `vcpkg.json`,
  otherwise `vcpkg.json`'s version. This is the same rule as CMake's gdh-version
  block. Upstream bumps a literal `packageVersion = "X.Y.Z"` every release, and that
  hunk is always dropped. The new version still arrives through `vcpkg.json`, which
  upstream's release commit bumps and which is taken as-is.
- **`flake.nix` libogg.** Keep `libogg` in both the package `buildInputs` and the
  devShell. Without it `ld-lds-converter` links against host Qt on Fedora (see the
  comment there).
- **`CMakeLists.txt` gdh-version block.** Between the `gdh-version block` markers, the
  fork's side wins. `ci/gdh/test_gdh_version.py` holds it in step with
  `scripts/gdh_version.py`.
- **`src/tbc-analyse/CMakeLists.txt` is LF.** Upstream's copy is CRLF, so any upstream
  edit conflicts on the whole file. Take the fork's file and re-apply upstream's
  hunks by hand. The fork folded the `if(UNIX)`/`else()` install arms into one
  unconditional block, so an upstream `install(TARGETS x)` that appears in both arms
  becomes one line.
- **`sqliteio.cpp`.** Keep the fork's schema version 8 (the segmentation tables),
  `kSchemaUserVersion` and its migration helpers. `createSchema()` splits `SCHEMA_SQL`
  on `;`, so no comment inside it may contain one.
- **`configuration.h`.** Keep the fork's `DirectoryPurpose` namespace and the
  per-purpose directory and UI-scale accessors.
- **Upstream workflows and CI files take upstream's side verbatim.** The fork keeps no edits in
  them (listed under Upstream-owned above). Instead, the six upstream workflows are disabled in
  the repository's settings, which no merge can touch. After the sync merges, run
  `gh workflow list --all -R GDH-Technologies/tbc-tools`: a workflow upstream added or renamed
  comes back `active`, so disable it (`gh workflow disable <name> -R GDH-Technologies/tbc-tools`).
  The fork's `ci/gdh/check_ci.py` refuses a workflow file it does not know, so a file upstream
  added or renamed also has to go into its `UPSTREAM_WORKFLOWS` list, in the sync PR.
  Upstream's `ci/check_ci_contracts.py` must still pass against the fork's tree.
- **Agent constraints.** `.claude/CLAUDE.md` mirrors upstream's always and never rules.
  Keep the RF-sample-rate boundary rule.

## Verification (quote every number)

```bash
nix develop -c cmake -S . -B <dir> -G Ninja -DCMAKE_BUILD_TYPE=Release
nix develop -c ninja -C <dir>                        # 358/358 at harrypm/main ab7d107e (355 at v3.2.9)
nix develop -c ctest --test-dir <dir> --output-on-failure   # 42/42 at ab7d107e (38 at v3.2.9)
bash ci/run_local_ci_parity.sh --guardrails-only     # upstream's guardrails: "CI contract checks passed."
python3 -m unittest discover -s ci/gdh -t .           # the fork's: 72 tests at 2026-11-17
python3 ci/gdh/check_ci.py                            # "GDH CI checks passed."
python3 scripts/gdh_version.py next                   # names <UPSTREAM>-gdh-1.0 (the release the merge will cut)
```

tbc-video-export's pytest suite is not in ctest. Run it from `src/tbc-video-export` with
`PYTHONPATH=src uv run --no-project --with typing-extensions --with pytest --with pytest-mock
--with pymediainfo --with rapidfuzz python -m pytest -q tests`. Leave out `pywin32`, which is
Windows-only and has no cp314 wheel. At v3.2.9 it reports 207 passed and 110 failed on wm, the
same as upstream's own tree. The failures are fixture and environment `KeyError`s
(`TBCType.LUMA`). Compare the failing IDs against the upstream tree (`git archive <tag>
src/tbc-video-export`), not against zero.

When a check fails, run it against the pre-merge tree first. Build that tree from a
`git archive` of the base SHA, or from the main checkout by absolute path. Never build it
from a relative path in a session whose working directory has moved.

## Version

The version is `<UPSTREAM>-gdh-<MAJOR>.<MINOR>`; `<UPSTREAM>` is `vcpkg.json`'s version.
Since 2026-11-17 releases happen on main, never in a PR (`.github/workflows/gdh-release.yml`
has the whole process in its header, and `.github/GDH_HOSTED_CI.md` the rest). **The sync PR
carries no bump**: the checks refuse a PR that changes `.gdh-version`.

1. Merge the sync PR (a merge commit). `gdh-release.yml` sees shipped code changed and
   `vcpkg.json`'s version moved. On GitHub's runners it builds, signs and verifies
   `<UPSTREAM>-gdh-1.0`, then commits `.gdh-version`, tags the commit `v<UPSTREAM>-gdh-1.0`
   and publishes the release (about 25 minutes). **It installs nothing.** Since 2026-12-31
   (#96) no machine changes until the toolkit's pin is bumped to the new release and promoted
   (`docs/runbooks/tool-pins.md` in digitization-toolkit), so a sync that changes what
   downstream callers use (binary names, CLI flags) lands together with the toolkit's change,
   in that pin's pull request.
2. Check the result:
   - the GDH release run's summary links the release, and
     `git rev-parse v<UPSTREAM>-gdh-1.0^{commit}` is its `chore(release)` commit;
   - `gh release verify v<UPSTREAM>-gdh-1.0 -R GDH-Technologies/tbc-tools` passes;
   - `gh workflow list --all -R GDH-Technologies/tbc-tools`: the six upstream workflows are
     still `disabled_manually`.

A release with nothing new to ship (a rebuild): run GDH release by hand on `main` with
`level` = minor. macOS and Windows are not built, tested or released (#100): a sync cannot
be checked on either.

Never push a harrypm tag to `origin`.

## History

| Sync | Conflicts |
| --- | --- |
| 2026-11-23, v3.3.2 (`cd89d218` = harrypm/main) | 8 conflicts: flake.nix (upstream's ffmpeg postInstall vs the fork's `// optionalAttrs (!withCuda)` block; both), tbc-analyse CMakeLists (CRLF; 1 hunk), exportdialog.{h,cpp} (both), mainwindow.cpp (upstream code referencing fork-removed `buttonPalette`/`ensureSvgButtonIcon`), tbcsource.cpp (rename only; fork side), vectorscopedialog (combo box taken, fork `onAreaModeClicked` kept). Reece: the bundled ffmpeg goes to libexec, PATH first (a bin/ ffmpeg in the nix profile shadows Fedora's NVENC ffmpeg fleet-wide; upstream's contract pins the bin/ `ln -s`, so a fork postFixup relinks); the heavy dropout default for tape was taken as-is (toolkit exports change). Silent clashes: the fork's self-hosted-windows.yml still used purged GitHub ORT (win0 survived only on cache), and the fork-only test_parsers.py used renamed ld-* names. Upstream's own pytest conftest no longer loads after its rename: compare trees with the stale test names sed-fixed in scratch copies. 471 build steps, ctest 69/69, guardrails 49 (the "87" below was another count; pre-merge main also gives 49), gdh_version 72, pytest 197/144 (failures = upstream's 144). PR #78, 3.3.2-gdh-1.0 |
| 2026-11-11, v3.3.1 (`e10e6f94` = harrypm/main) | 23 conflicts. Reece took upstream's OS-following theme over the fork's 587ddf57: 7 GUI mains, uistyle.h, Themes menu, config keys; the fork's THEME_FORBIDDEN_SNIPPETS contract removed; fork palette-role fixes kept. Kept b0b77ad6 (no isInit) and ported testchromaconfigdialog fork-only. release.yml is CRLF upstream too (take upstream as LF + re-apply `!v*-gdh-*`). jsonconverter.cpp: fork deleted the writer upstream patched. Silent clashes: stray `setColorScheme(scheme)` line in uistyle.h, duplicate `unsupportedOptionError` and unqualified `dialogParentWidget` in exportdialog.cpp, new tests needing `framesnapshot.cpp`; 3 fork Y/C pytest cases changed to upstream's file_helper semantics. Qt 6.10.1 Fusion does not etch disabled text, so the stock palettes need no completion. 434 build steps, ctest 64/64, guardrails 87, gdh_version 72, pytest 232/110 (IDs = upstream's). PR #69, 3.3.1-gdh-1.0. win0 then timed out on testchromaconfigdialog: an upstream test that builds a QApplication hangs in win0's service-session ctest, so wrap its main in `#if !defined(Q_OS_WIN)` like testtheme/testwheelguard (5c556e2a). Check every new upstream test for an unguarded QApplication |
| 2026-10-07, v3.3.0 (`9ce60e19`; main was 2 past, left out) | 8 conflicts: flake.nix (literal version, fork side whole), tbc-analyse CMakeLists (CRLF; 256 icon re-applied into the size loop), .desktop (fork file + `StartupWMClass`), configuration.cpp and tbcsource.* (kept both), mainwindow.* (fork slot names kept; RF actions in File, enable in the metadata group). Silent clashes: a duplicate save-all `cancelButton` broke the build (fork's standard button kept), and upstream's new `on_*` slots with no .ui object brought back connectSlotsByName warnings (renamed fork-only). ctest must run serially: `-j4` fails 5 on "database is locked". 417 build steps, ctest 55/55, guardrails 87, gdh_version 72, pytest 225/110. PR #67, 3.3.0-gdh-1.0 |
| 2026-09-25, harrypm/main (`ab7d107e`; v3.2.9 re-cut to `6e42ae68`) | Upstream renamed ld-analyse/ld-chroma-*/ld-dropout-correct/ld-process-vbi to tbc-* with no compat names (Reece: no links; the toolkit migrates). 17 content conflicts, mostly fork `TbcBuildInfo` vs the new names; `configuration.*` kept both sides; `processvbi-main.cpp` modify/delete (fork edit ported into `tbc-process-vbi/main.cpp`). 104 fork files moved by directory-rename detection, but `testclosedcaption` was NOT detected and had to be moved by hand. Silent clashes: fork workflows, flake cc_decoder filter, CI contract, and the testconfiguration ini name still used old names. PR #34, major bump to gdh-2.0 |
| 2026-09-14, v3.2.9 | `flake.nix` (literal version vs the fork's derivation); `src/ld-analyse/CMakeLists.txt` (CRLF vs LF, plus the `tbc-process-vbi` target); `configuration.h` (`VbiProcessingOptions` moved out, next to `DirectoryPurpose`); `sqliteio.cpp` (the same `;` fix on both sides). Silent clash: the flake read a stale `.gdh-version` |
| 2026-09-08, harrypm/main (`197f525a`) | `src/ld-analyse/CMakeLists.txt` (dialogs added on both sides; upstream converted the file to CRLF) |
| 2026-08-01, harrypm/main (`8bedafd5`) | by hand, before this skill existed |

## Never

- Never rebase `main`, never merge locally into `main`, never push `--force`.
- Never take the fork's side of an upstream-owned file.
- Never fetch from or merge the `upstream` (simoninns) remote.

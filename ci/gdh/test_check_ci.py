#!/usr/bin/env python3
# test_check_ci.py
#
# Tests that each rule in ci/gdh/check_ci.py actually fires. Every test copies
# the real repository's CI files into a scratch tree, breaks exactly one thing,
# and expects exactly that rule to report it -- so a rule that stopped checking
# anything fails here.
#
# Run with:  python3 -m unittest discover -s ci/gdh -t .

from __future__ import annotations

import shutil
import tempfile
import unittest
from pathlib import Path

from ci.gdh import check_ci

REPO = check_ci.ROOT


class Tree:
    """A scratch copy of the files check_ci reads."""

    def __init__(self, test: unittest.TestCase) -> None:
        self.root = Path(tempfile.mkdtemp(prefix="gdh-check-ci-"))
        test.addCleanup(shutil.rmtree, self.root, ignore_errors=True)
        for rel in (
            # The whole folder, upstream's workflows included: check_ci reads it all.
            *(str(p.relative_to(REPO)) for p in (REPO / check_ci.WORKFLOWS).iterdir()),
            check_ci.SIGNING_PUBLIC_KEY,
            "scripts/gdh_version.py",
            *(str(p.relative_to(REPO)) for p in (REPO / "ci/gdh").glob("*.sh")),
        ):
            dest = self.root / rel
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(REPO / rel, dest)

    def edit(self, rel: str, old: str, new: str) -> None:
        path = self.root / rel
        text = path.read_text(encoding="utf-8")
        assert old in text, f"{old!r} not in {rel}"
        path.write_text(text.replace(old, new, 1), encoding="utf-8")

    def errors(self) -> list[str]:
        return check_ci.check(self.root)


CHECKS = ".github/workflows/gdh-checks.yml"
RELEASE = ".github/workflows/gdh-release.yml"
UPSTREAM = ".github/workflows/tests.yml"


class TestCheckCi(unittest.TestCase):
    def assertOnly(self, errors: list[str], fragment: str) -> None:
        self.assertEqual(len(errors), 1, errors)
        self.assertIn(fragment, errors[0])

    def test_the_repository_passes(self):
        self.assertEqual(check_ci.check(), [])

    def test_a_scratch_copy_passes(self):
        self.assertEqual(Tree(self).errors(), [])

    # ── what is in the folder ─────────────────────────────────────────────

    def test_a_workflow_that_is_neither_ours_nor_upstreams_is_refused(self):
        tree = Tree(self)
        shutil.copy2(tree.root / CHECKS, tree.root / ".github/workflows/self-hosted-linux.yml")
        self.assertOnly(tree.errors(), "self-hosted-linux.yml: neither one of the fork's workflows")

    def test_a_missing_workflow_is_reported(self):
        tree = Tree(self)
        (tree.root / CHECKS).unlink()
        self.assertOnly(tree.errors(), "gdh-checks.yml: missing")

    def test_a_self_hosted_runner_in_an_upstream_workflow_is_refused(self):
        tree = Tree(self)
        tree.edit(UPSTREAM, "runs-on: ubuntu-22.04", "runs-on: [self-hosted, linux]")
        self.assertOnly(tree.errors(), "tests.yml: names a self-hosted runner")

    # ── runners ───────────────────────────────────────────────────────────

    def test_a_self_hosted_runner_is_refused(self):
        tree = Tree(self)
        tree.edit(CHECKS, "runs-on: ubuntu-24.04", "runs-on: [self-hosted, wm-test]")
        self.assertOnly(tree.errors(), "`runs-on: [self-hosted, wm-test]` is not one of GitHub's")

    def test_a_self_hosted_runner_in_the_release_is_refused(self):
        tree = Tree(self)
        tree.edit(RELEASE, "runs-on: ubuntu-24.04", "runs-on: [self-hosted, wm-light]")
        self.assertOnly(tree.errors(), "gdh-release.yml: `runs-on: [self-hosted, wm-light]`")

    def test_a_bare_custom_label_is_refused(self):
        """A runner's own label reaches it without the word self-hosted."""
        tree = Tree(self)
        tree.edit(CHECKS, "runs-on: ubuntu-24.04", "runs-on: wm-light")
        self.assertOnly(tree.errors(), "`runs-on: wm-light`")

    def test_a_runner_chosen_by_an_expression_is_refused(self):
        tree = Tree(self)
        tree.edit(CHECKS, "runs-on: ubuntu-24.04", "runs-on: ${{ matrix.runner }}")
        self.assertOnly(tree.errors(), "`runs-on: ${{ matrix.runner }}`")

    def test_a_runner_group_is_refused(self):
        tree = Tree(self)
        tree.edit(CHECKS, "runs-on: ubuntu-24.04\n", "runs-on:\n      group: test\n")
        self.assertOnly(tree.errors(), "`runs-on: `")

    # ── triggers ──────────────────────────────────────────────────────────

    def test_pull_request_target_is_refused(self):
        tree = Tree(self)
        tree.edit(CHECKS, "  workflow_dispatch:\n", "  workflow_dispatch:\n  pull_request_target:\n")
        self.assertOnly(tree.errors(), "gdh-checks.yml: `pull_request_target` trigger is forbidden")

    def test_workflow_run_in_the_release_is_refused(self):
        tree = Tree(self)
        tree.edit(RELEASE, "  workflow_dispatch:\n", "  workflow_run:\n  workflow_dispatch:\n")
        self.assertOnly(tree.errors(), "gdh-release.yml: `workflow_run` trigger is forbidden")

    def test_a_push_trigger_on_the_checks_is_refused(self):
        tree = Tree(self)
        tree.edit(CHECKS, "  workflow_dispatch:\n", "  workflow_dispatch:\n  push:\n")
        self.assertOnly(tree.errors(), "gdh-checks.yml: `push` trigger")

    def test_filtering_the_checks_is_refused(self):
        tree = Tree(self)
        tree.edit(
            CHECKS,
            "  pull_request:\n    branches: [main]\n",
            '  pull_request:\n    branches: [main]\n    paths:\n      - "src/**"\n',
        )
        self.assertOnly(tree.errors(), "must not be path-filtered")

    def test_a_release_started_by_a_pull_request_is_refused(self):
        tree = Tree(self)
        tree.edit(RELEASE, "  workflow_dispatch:\n", "  pull_request:\n  workflow_dispatch:\n")
        self.assertOnly(tree.errors(), "gdh-release.yml: `pull_request` trigger")

    def test_a_release_on_a_schedule_is_refused(self):
        tree = Tree(self)
        tree.edit(RELEASE, "  workflow_dispatch:\n", '  schedule:\n    - cron: "0 6 * * *"\n  workflow_dispatch:\n')
        self.assertOnly(tree.errors(), "gdh-release.yml: `schedule` trigger")

    def test_a_release_started_by_a_tag_is_refused(self):
        tree = Tree(self)
        tree.edit(RELEASE, "    branches: [main]\n", '    branches: [main]\n    tags: ["v*-gdh-*"]\n')
        self.assertOnly(tree.errors(), "push must be limited to `branches: [main]`")

    def test_a_release_from_another_branch_is_refused(self):
        tree = Tree(self)
        tree.edit(RELEASE, "    branches: [main]\n", "    branches: [main, dev]\n")
        self.assertOnly(tree.errors(), "push must be limited to `branches: [main]`")

    def test_a_release_path_list_that_drifts_is_refused(self):
        tree = Tree(self)
        tree.edit(RELEASE, '      - "flake.lock"\n', '      - "flake.lock"\n      - "docs/**"\n')
        self.assertOnly(tree.errors(), "push paths")

    def test_shipped_paths_drive_the_release_list(self):
        """Adding a shipped path without adding it to the release workflow fails."""
        tree = Tree(self)
        tree.edit("scripts/gdh_version.py", '    "flake.lock",\n', '    "flake.lock",\n    "extra/",\n')
        self.assertOnly(tree.errors(), "push paths")

    # ── the key and the write token ───────────────────────────────────────

    def test_a_secret_in_the_checks_is_refused(self):
        tree = Tree(self)
        tree.edit(CHECKS, "GH_TOKEN: ${{ github.token }}", "GH_TOKEN: ${{ secrets.NIX_SIGNING_KEY }}")
        self.assertOnly(tree.errors(), "references the secret NIX_SIGNING_KEY")

    def test_a_second_secret_in_the_release_is_refused(self):
        tree = Tree(self)
        # In the signing job, which may read a secret: only the name is wrong.
        tree.edit(RELEASE, "GITHUB_TOKEN: ${{ github.token }}", "GITHUB_TOKEN: ${{ secrets.PAT }}")
        self.assertOnly(tree.errors(), "references the secret PAT")

    def test_write_permission_in_the_checks_is_refused(self):
        tree = Tree(self)
        tree.edit(CHECKS, "permissions:\n  contents: read", "permissions:\n  contents: write")
        self.assertOnly(tree.errors(), "only gdh-release.yml may write")

    def test_the_signing_job_outside_the_release_environment_is_refused(self):
        tree = Tree(self)
        tree.edit(RELEASE, "    environment: release\n", "")
        self.assertOnly(tree.errors(), "job `sign` must run in the `release` environment")

    def test_the_publishing_job_outside_the_release_environment_is_refused(self):
        tree = Tree(self)
        tree.edit(
            RELEASE,
            "    environment: release\n    permissions:\n      # The version commit",
            "    permissions:\n      # The version commit",
        )
        self.assertOnly(tree.errors(), "job `publish` must run in the `release` environment")

    def test_the_key_and_write_access_in_one_job_is_refused(self):
        tree = Tree(self)
        tree.edit(
            RELEASE,
            "    environment: release\n    permissions:\n      contents: read\n",
            "    environment: release\n    permissions:\n      contents: write\n",
        )
        self.assertOnly(tree.errors(), "job `sign` holds the signing key and write access")

    def test_write_access_in_the_plan_is_refused(self):
        tree = Tree(self)
        tree.edit(RELEASE, "      pull-requests: read\n", "      pull-requests: read\n      actions: write\n")
        self.assertOnly(tree.errors(), "job `plan` must run in the `release` environment")

    def test_the_jobs_that_run_the_programs_hold_nothing(self):
        """`build` and `verify` run what was built; `plan` runs nothing but decides
        what is. None has the key, write access or the environment."""
        found = check_ci.jobs((REPO / RELEASE).read_text(encoding="utf-8"))
        self.assertEqual(list(found), ["plan", "build", "sign", "verify", "publish"])
        self.assertIn("gdh-checks.yml", found["build"])
        self.assertIn("test_install_closure.sh", found["verify"])
        for job in ("plan", "build", "verify"):
            self.assertNotIn("secrets.", found[job], job)
            self.assertNotIn(": write", found[job], job)
            self.assertNotIn("environment:", found[job], job)

    def test_a_checkout_beside_the_key_must_be_proven_a_commit_of_main(self):
        tree = Tree(self)
        # The first of the two is the signing job's.
        tree.edit(RELEASE, "|| ! git merge-base --is-ancestor HEAD FETCH_HEAD; then", "; then")
        self.assertOnly(tree.errors(), "job `sign` checks out a ref without proving it is a commit of main")

    # ── the public key and the scripts ────────────────────────────────────

    def test_a_malformed_public_key_is_refused(self):
        tree = Tree(self)
        tree.edit(check_ci.SIGNING_PUBLIC_KEY, "gdh-tbc-tools-", "cache.nixos.org-")
        self.assertOnly(tree.errors(), "nix-signing-key.pub")

    def test_a_missing_public_key_is_reported(self):
        tree = Tree(self)
        (tree.root / check_ci.SIGNING_PUBLIC_KEY).unlink()
        self.assertOnly(tree.errors(), "nix-signing-key.pub: missing")

    def test_a_syntax_error_in_a_script_is_refused(self):
        tree = Tree(self)
        tree.edit("ci/gdh/install_closure.sh", "set -euo pipefail\n", "set -euo pipefail\nif then\n")
        self.assertOnly(tree.errors(), "bash -n")


if __name__ == "__main__":
    unittest.main()

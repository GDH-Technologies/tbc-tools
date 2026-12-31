#!/usr/bin/env python3
# check_ci.py
#
# The GDH fork's CI policy checks. Upstream's ci/check_ci_contracts.py is left
# exactly as upstream ships it; these are the fork's own rules, for the fork's
# own workflows. Each rule exists for a reason stated beside it, and checks
# behaviour-relevant structure -- never prose, step names or version pins.
#
# Run with:  python3 ci/gdh/check_ci.py      (gdh-checks.yml's lint job does)
# Tests:     python3 -m unittest discover -s ci/gdh -t .

from __future__ import annotations

import importlib.util
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORKFLOWS = Path(".github/workflows")

# The fork's own workflows (issue #96, see .github/GDH_HOSTED_CI.md). Both run on
# GitHub's runners only: this repository is public, and since the cut-over no
# workflow in it runs on a GDH machine.
CHECKS_WORKFLOW = "gdh-checks.yml"
RELEASE_WORKFLOW = "gdh-release.yml"
GDH_WORKFLOWS = (CHECKS_WORKFLOW, RELEASE_WORKFLOW)

# Upstream's workflows, kept byte-identical to harrypm/tbc-tools and disabled in
# this repository's settings. Listed so that a file that is neither theirs nor
# ours cannot sit in the folder unnoticed.
UPSTREAM_WORKFLOWS = (
    "build_linux_tools.yml",
    "build_macos_tools.yml",
    "build_windows_tools.yml",
    "publish_cuda_plugin.yml",
    "release.yml",
    "tests.yml",
)
# gh actions-lock's pin file for our two workflows; not a workflow.
OTHER_FILES = ("actions.lock",)

# One of GitHub's own runner labels, written out. Anything else in `runs-on` can
# reach a self-hosted runner: `self-hosted`, but also a bare custom label
# (`wm-light` is a label of one of ours), a list, a runner group, an expression.
HOSTED_RUNNER = re.compile(r"(ubuntu|macos|windows)-[a-z0-9.-]+")

# What may start each workflow. A pull request from a fork runs the checks, with
# a read-only token and no secrets. The release starts from a push to main or by
# hand, and from nothing a pull request or a tag can cause.
TRIGGERS = {
    CHECKS_WORKFLOW: ("pull_request", "workflow_call", "workflow_dispatch"),
    RELEASE_WORKFLOW: ("push", "workflow_dispatch"),
}
# Never, anywhere: these run a fork's code with this repository's token.
FORBIDDEN_TRIGGERS = ("pull_request_target", "workflow_run")

RELEASE_ENVIRONMENT = "release"
SIGNING_SECRET = "NIX_SIGNING_KEY"

# The public half of the key a release is signed with. Machines trust it in
# nix.conf, so a malformed or swapped file must not get through a PR unseen.
SIGNING_PUBLIC_KEY = "ci/gdh/nix-signing-key.pub"
SIGNING_PUBLIC_KEY_FORMAT = re.compile(r"gdh-tbc-tools-[0-9]+:[A-Za-z0-9+/]{43}=\n")


def shipped_paths(root: Path) -> list[str]:
    """SHIPPED_PATHS from scripts/gdh_version.py, as workflow `paths` globs."""
    spec = importlib.util.spec_from_file_location("gdh_version", root / "scripts/gdh_version.py")
    if spec is None or spec.loader is None:
        raise RuntimeError(f"cannot load {root / 'scripts/gdh_version.py'}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return [p + "**" if p.endswith("/") else p for p in module.SHIPPED_PATHS]


def triggers(text: str) -> list[str]:
    """The events under `on:`. Reads the layout these workflows use: `on:` at
    the left margin, one event per line indented two spaces."""
    _, found, body = text.partition("\non:\n")
    if not found:
        return []
    events = []
    for line in body.splitlines():
        if line.strip() and not line.startswith(" "):
            break  # the next top-level key
        match = re.match(r"^  ([a-z_]+):", line)
        if match:
            events.append(match.group(1))
    return events


def trigger_block(text: str, event: str) -> list[str]:
    """The lines under `on.<event>`, up to the next event."""
    lines = text.splitlines()
    try:
        start = lines.index(f"  {event}:")
    except ValueError:
        return []
    block = []
    for line in lines[start + 1:]:
        if line.strip() and not line.startswith("    "):
            break  # the next event, or the end of `on:`
        block.append(line)
    return block


def trigger_paths(text: str, event: str) -> list[str] | None:
    """The `paths` list under `on.<event>`, or None when the event has none.

    A deliberately small reader for the layout these workflows use:
    two-space indents, one quoted path per `- "..."` line.
    """
    paths: list[str] | None = None
    for line in trigger_block(text, event):
        if line.strip() == "paths:":
            paths = []
        elif paths is not None:
            match = re.match(r'^\s+- "([^"]+)"\s*$', line)
            if match:
                paths.append(match.group(1))
            elif line.strip() and not line.strip().startswith("#"):
                break
    return paths


def jobs(text: str) -> dict[str, str]:
    """Each job's text, by its id. Reads the layout these workflows use: `jobs:`
    at the left margin, job ids indented two spaces."""
    _, _, body = text.partition("\njobs:\n")
    found: dict[str, str] = {}
    current = None
    for line in body.splitlines(keepends=True):
        match = re.match(r"^  ([A-Za-z0-9_-]+):\s*$", line)
        if match:
            current = match.group(1)
            found[current] = ""
        elif current is not None:
            found[current] += line
    return found


def check_folder(root: Path) -> list[str]:
    """What is in .github/workflows at all."""
    errors: list[str] = []
    known = set(GDH_WORKFLOWS) | set(UPSTREAM_WORKFLOWS) | set(OTHER_FILES)
    folder = root / WORKFLOWS
    for path in sorted(folder.iterdir()) if folder.is_dir() else []:
        # Every workflow is ours and held to the rules below, or upstream's and
        # disabled. A new file is neither until someone says which: a workflow
        # an upstream sync brings in must be listed here and disabled in the
        # repository's settings, and one of ours must be given rules.
        if path.name not in known:
            errors.append(
                f"{path.name}: neither one of the fork's workflows ({', '.join(GDH_WORKFLOWS)}) "
                "nor a listed upstream one"
            )
        # No GDH machine runs anything for this public repository. Upstream's
        # files are disabled, but a self-hosted runner named in one would start
        # running the day someone enabled it.
        if path.name in UPSTREAM_WORKFLOWS:
            for line in path.read_text(encoding="utf-8").splitlines():
                if "self-hosted" in line and not line.strip().startswith("#"):
                    errors.append(f"{path.name}: names a self-hosted runner ({line.strip()})")
    return errors


def check_workflow(name: str, text: str, shipped: list[str]) -> list[str]:
    """The rules for one of the fork's own workflows."""
    errors: list[str] = []

    # GitHub's runners only. A release is built where nobody of ours can have
    # touched the machine, the toolkit's pin checks for it (`gh attestation
    # verify --deny-self-hosted-runners`), and a pull request from a fork must
    # never reach a machine of ours.
    for line in re.findall(r"^\s+runs-on:.*$", text, re.MULTILINE):
        value = line.split(":", 1)[1].split(" #", 1)[0].strip()
        if not HOSTED_RUNNER.fullmatch(value):
            errors.append(
                f"{name}: `runs-on: {value}` is not one of GitHub's runner labels, written out"
            )

    for event in triggers(text):
        if event in FORBIDDEN_TRIGGERS:
            errors.append(f"{name}: `{event}` trigger is forbidden")
        elif event not in TRIGGERS[name]:
            errors.append(
                f"{name}: `{event}` trigger; it may start only from {', '.join(TRIGGERS[name])}"
            )

    # One secret, the signing key, in the one job that may read it: a job of the
    # release workflow in the `release` environment, which only main may use.
    secrets = set(re.findall(r"\$\{\{\s*secrets\.([A-Za-z0-9_]+)", text))
    allowed = {SIGNING_SECRET} if name == RELEASE_WORKFLOW else set()
    for secret in sorted(secrets - allowed):
        errors.append(f"{name}: references the secret {secret}")
    writes = re.findall(r"^\s+[a-z-]+:\s*write\s*$", text, re.MULTILINE)
    if name != RELEASE_WORKFLOW and writes:
        errors.append(f"{name}: write permission ({writes[0].strip()}); only {RELEASE_WORKFLOW} may write")

    if name == CHECKS_WORKFLOW:
        # These are the only checks a pull request gets: unfiltered, so no pull
        # request can skip them.
        if trigger_paths(text, "pull_request") is not None:
            errors.append(f"{name}: pull_request must not be path-filtered")

    if name == RELEASE_WORKFLOW:
        # The key and the write token are each held by one job, in the `release`
        # environment, and never by the same job: the job that can sign cannot
        # publish, and the job that can publish cannot sign. (The jobs that run
        # the built programs hold neither.)
        for job, body in jobs(text).items():
            has_key = re.search(r"\$\{\{\s*secrets\.", body) is not None
            has_write = re.search(r"^\s+[a-z-]+:\s*write\s*$", body, re.MULTILINE) is not None
            in_environment = re.search(
                rf"^    environment:\s*{RELEASE_ENVIRONMENT}\s*$", body, re.MULTILINE
            ) is not None
            if (has_key or has_write) and not in_environment:
                errors.append(f"{name}: job `{job}` must run in the `{RELEASE_ENVIRONMENT}` environment")
            if has_key and has_write:
                errors.append(f"{name}: job `{job}` holds the signing key and write access")
            # Such a job runs scripts from its checkout beside the key or the
            # write token. When it checks out a commit by name, it must prove
            # first that the commit is one of main's: GitHub serves any commit
            # of any fork by its id.
            names_a_ref = re.search(r"^\s+ref:", body, re.MULTILINE) is not None
            if in_environment and names_a_ref and "merge-base --is-ancestor" not in body:
                errors.append(f"{name}: job `{job}` checks out a ref without proving it is a commit of main")

        # A release is a commit of main: the push that starts one is a push to
        # main, never a tag or another branch.
        keys = [
            line.strip() for line in trigger_block(text, "push")
            if re.match(r"^    [a-z-]+:", line)
        ]
        if keys != ["branches: [main]", "paths:"]:
            errors.append(f"{name}: push must be limited to `branches: [main]` and the shipped paths")
        # One path list: what a merge releases is exactly SHIPPED_PATHS.
        release_paths = trigger_paths(text, "push")
        if sorted(release_paths or []) != sorted(shipped):
            errors.append(f"{name}: push paths {release_paths} != SHIPPED_PATHS {shipped}")
    return errors


def check(root: Path = ROOT) -> list[str]:
    errors = check_folder(root)

    shipped = shipped_paths(root)
    for name in GDH_WORKFLOWS:
        path = root / WORKFLOWS / name
        if not path.is_file():
            errors.append(f"{name}: missing")
            continue
        errors.extend(check_workflow(name, path.read_text(encoding="utf-8"), shipped))

    key = root / SIGNING_PUBLIC_KEY
    if not key.is_file():
        errors.append(f"{SIGNING_PUBLIC_KEY}: missing")
    elif not SIGNING_PUBLIC_KEY_FORMAT.fullmatch(key.read_text(encoding="utf-8")):
        errors.append(f"{SIGNING_PUBLIC_KEY}: not one line of gdh-tbc-tools-<n>:<base64 ed25519 public key>")

    for script in sorted((root / "ci/gdh").glob("*.sh")):
        result = subprocess.run(["bash", "-n", str(script)], capture_output=True, text=True)
        if result.returncode != 0:
            errors.append(f"{script.relative_to(root)}: bash -n: {result.stderr.strip()}")

    return errors


def main() -> int:
    errors = check()
    for error in errors:
        print(f"check_ci: {error}", file=sys.stderr)
    if errors:
        return 1
    print("GDH CI checks passed.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

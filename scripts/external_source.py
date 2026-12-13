#!/usr/bin/env python3
"""Clone, replay and verify pinned external source without embedding repositories."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]
LOCK = ROOT / "integrations/sources.json"


class SourceError(Exception):
    pass


def run(*argv: str, cwd: Path | None = None) -> str:
    result = subprocess.run(argv, cwd=cwd, text=True, capture_output=True)
    if result.returncode:
        detail = result.stderr.strip() or result.stdout.strip()
        raise SourceError(f"{' '.join(argv[:3])}: {detail}")
    return result.stdout.strip()


def source(name: str, root: Path = ROOT) -> dict:
    data = json.loads((root / "integrations/sources.json").read_text())
    if data.get("schema_version") != 1:
        raise SourceError("Unsupported external source lock")
    matches = [item for item in data["sources"] if item["name"] == name]
    if len(matches) != 1:
        raise SourceError(f"Unknown or duplicate external source: {name}")
    item = matches[0]
    checkout = (root / item["checkout"]).resolve()
    if not checkout.is_relative_to((root / "vendor").resolve()):
        raise SourceError("Checkout must be inside vendor/")
    item = {**item, "checkout_path": checkout}
    return item


def checked_patches(item: dict, root: Path = ROOT) -> list[Path]:
    directory = (root / "integrations" / item["name"] / "patches").resolve()
    expected = []
    for record in item["patches"]:
        path = (root / record["file"]).resolve()
        if not path.is_relative_to(directory) or path.suffix != ".patch":
            raise SourceError(f"Patch outside integration directory: {record['file']}")
        if not path.is_file():
            raise SourceError(f"Missing patch: {record['file']}")
        if hashlib.sha256(path.read_bytes()).hexdigest() != record["sha256"]:
            raise SourceError(f"Patch hash changed: {record['file']}")
        expected.append(path)
    if len(expected) != len(set(expected)):
        raise SourceError("Duplicate patch in lock")
    actual = set(directory.glob("*.patch")) if directory.exists() else set()
    if actual != set(expected):
        raise SourceError("Patch directory and lock disagree")
    return expected


def inspect(item: dict) -> dict:
    checkout = item["checkout_path"]
    if not (checkout / ".git").exists():
        raise SourceError(f"No Git checkout: {checkout}")
    if run("git", "status", "--porcelain", "--untracked-files=no", cwd=checkout):
        raise SourceError(f"Tracked source changes in {checkout}; preserving them")
    head = run("git", "rev-parse", "HEAD", cwd=checkout)
    tree = run("git", "rev-parse", "HEAD^{tree}", cwd=checkout)
    return {"name": item["name"], "checkout": str(checkout),
            "commit": head, "tree": tree,
            "matches_recorded_tree": tree == item["expected_tree"]}


def replay(item: dict, patches: list[Path]) -> dict:
    state = inspect(item)
    if state["matches_recorded_tree"]:
        return state
    if state["commit"] != item["base_commit"]:
        raise SourceError("Checkout is neither the pinned base nor the recorded source tree")
    if not patches:
        raise SourceError("Pinned source tree differs and there are no patches")
    checkout = item["checkout_path"]
    if run("git", "branch", "--show-current", cwd=checkout) != "applehv/replayed":
        run("git", "switch", "-c", "applehv/replayed", cwd=checkout)
    try:
        run("git", "-c", "user.name=AppleHV patch replay",
            "-c", "user.email=replay@applehv.invalid",
            "am", "--committer-date-is-author-date",
            *(str(p) for p in patches), cwd=checkout)
    except SourceError:
        subprocess.run(["git", "am", "--abort"], cwd=checkout,
                       capture_output=True, text=True, check=False)
        raise
    state = inspect(item)
    if not state["matches_recorded_tree"]:
        raise SourceError("Replayed source tree differs from the recorded tree")
    return state


def clone(item: dict) -> None:
    checkout = item["checkout_path"]
    if checkout.exists():
        raise SourceError(f"Destination already exists: {checkout}")
    checkout.parent.mkdir(parents=True, exist_ok=True)
    run("git", "init", str(checkout))
    run("git", "remote", "add", "origin", item["repository"], cwd=checkout)
    run("git", "fetch", "--depth=1", "origin", item["base_commit"], cwd=checkout)
    run("git", "checkout", "--detach", "FETCH_HEAD", cwd=checkout)
    if run("git", "rev-parse", "HEAD", cwd=checkout) != item["base_commit"]:
        raise SourceError("Fetched source is not the pinned base")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("clone", "replay", "verify"))
    parser.add_argument("name", help="Source name in integrations/sources.json")
    args = parser.parse_args(argv)
    try:
        item = source(args.name)
        patches = checked_patches(item)
        if args.action == "clone":
            clone(item)  # Explicit network action; never overwrites a checkout.
        if args.action in ("clone", "replay"):
            result = replay(item, patches)
        else:
            result = inspect(item)
            if not result["matches_recorded_tree"]:
                raise SourceError("Checkout does not match the recorded source tree")
        print(json.dumps(result, indent=2))
        return 0
    except (OSError, ValueError, KeyError, SourceError) as exc:
        print(f"external_source: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())

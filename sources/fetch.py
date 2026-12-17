"""List, validate or populate selected source submodules without building them."""

import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
LOCK = ROOT / "sources" / "lock.json"


def git(*args, cwd=ROOT, capture=True):
    env = dict(os.environ, GIT_LFS_SKIP_SMUDGE="1", GIT_TERMINAL_PROMPT="0")
    result = subprocess.run(
        ["git", "-c", "submodule.recurse=false", *args],
        cwd=cwd,
        check=True,
        env=env,
        stdout=subprocess.PIPE if capture else None,
        encoding="utf-8",
    )
    return result.stdout.strip() if capture else None


def source_path(name, row):
    return f"sources/{row['group']}/{name}"


def source_url(row):
    return f"https://github.com/{row['repo']}.git"


def validate(lock):
    """Match the lock to Git's staged submodule objects and actual .gitmodules."""
    modules = git("config", "--no-includes", "--file", ".gitmodules", "--list").splitlines()
    links = [line for line in git("ls-files", "--stage", "--", "sources").splitlines()
             if line.startswith("160000 ")]
    expected_modules = []
    expected_links = []
    for name, row in lock.items():
        for segment in name, row["group"]:
            if not re.fullmatch(r"[a-z0-9][a-z0-9.-]*", segment) or segment.endswith("."):
                raise ValueError(f"Unsafe name: {segment}")
        if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]*/[A-Za-z0-9][A-Za-z0-9_.-]*", row["repo"]):
            raise ValueError(f"Invalid GitHub repository: {name}")
        for key in "commit", "evidence_blob":
            if not re.fullmatch("[0-9a-f]{40}", row[key]):
                raise ValueError(f"Invalid {key}: {name}")
        path = source_path(name, row)
        expected_links.append(f"160000 {row['commit']} 0\t{path}")
        expected_modules.extend([
            f"submodule.{name}.path={path}",
            f"submodule.{name}.url={source_url(row)}",
            f"submodule.{name}.shallow=true",
        ])
    if sorted(modules) != sorted(expected_modules):
        raise ValueError("The .gitmodules metadata differs from sources/lock.json.")
    if sorted(links) != sorted(expected_links):
        raise ValueError("Gitlinks differ from sources/lock.json. Use an intact Git checkout.")


def inspect_source(name, row, download):
    path = source_path(name, row)
    folder = ROOT / path
    if folder.resolve() != folder:
        raise ValueError(f"Unexpected symlink in {path}")
    if not (folder / ".git").exists():
        if not download:
            raise ValueError(f"{name} is absent. Run fetch.py get {name} first.")
        if folder.exists() and any(folder.iterdir()):
            raise ValueError(f"Will not overwrite files in {path}")
        local = git("config", "--local", "--list").splitlines()
        key = f"submodule.{name}.url="
        if any(line.startswith(key) and line != key + source_url(row) for line in local):
            raise ValueError(f"Different URL already configured for {name}")
        git("-c", "protocol.allow=never", "-c", "protocol.https.allow=always",
            "submodule", "update", "--init", "--checkout", "--depth=1", "--", path,
            capture=False)
    if Path(git("rev-parse", "--show-toplevel", cwd=folder)).resolve() != folder:
        raise ValueError(f"Missing Git checkout at {path}")
    if git("remote", "get-url", "origin", cwd=folder) != source_url(row):
        raise ValueError(f"Unexpected origin for {name}")
    if git("rev-parse", "HEAD", cwd=folder) != row["commit"]:
        raise ValueError(f"Wrong revision in {path}. Existing work was left untouched.")
    if git("rev-parse", "HEAD:" + row["evidence_path"], cwd=folder) != row["evidence_blob"]:
        raise ValueError(f"License evidence differs for {name}")
    if git("status", "--porcelain", "--ignore-submodules=all", cwd=folder):
        raise ValueError(f"Local changes found in {path}. No files were reset.")
    print(f"{path}  {row['commit']}  OK")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("list", "check", "get", "verify"))
    parser.add_argument("names", nargs="*", help="one or more source names from the catalog")
    parser.add_argument("--group", help="limit selection to a catalog group")
    args = parser.parse_args()
    lock = json.loads(LOCK.read_text(encoding="utf-8"))
    if args.action == "check":
        if args.names or args.group:
            parser.error("check validates the entire lock and accepts no selectors")
        validate(lock)
        print(f"{len(lock)} gitlinks and submodule declarations match the lock.")
        return
    selected = {k: v for k, v in lock.items() if not args.group or v["group"] == args.group}
    if not selected or not set(args.names).issubset(selected):
        parser.error("Unknown source name or group. Use 'list' to see valid selectors.")
    if args.action != "list":
        if not args.names and not args.group:
            parser.error("Supply at least one source name or one --group.")
        validate(lock)
    for name in dict.fromkeys(args.names or selected):
        row = selected[name]
        if args.action == "list":
            print(f"{name:42} {row['group']:12} {row['repo']}")
        else:
            inspect_source(name, row, args.action == "get")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        print(f"Source check failed: {error}", file=sys.stderr)
        sys.exit(1)

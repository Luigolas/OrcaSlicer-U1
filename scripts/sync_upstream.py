#!/usr/bin/env python3
"""
Bring this fork up to date: merge OrcaSlicer, then import Snapmaker's newest U1 presets.

    python3 scripts/sync_upstream.py                 # merge OrcaSlicer's main branch
    python3 scripts/sync_upstream.py --ref v2.6.0    # or a release tag

Run it on a clean checkout. It commits on the current branch and pushes nothing.

resources/profiles/Snapmaker.json is a generated index that both sides change, so a conflict in it is resolved
by rebuilding it. The Generic PLA presets differ from OrcaSlicer's by the bed temperature the import writes, so a
conflict in one takes OrcaSlicer's and imports again. Any other conflict stops the script with the merge still open: resolve it, `git commit`, and
run the script again to finish the profile part.
"""

import argparse
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
UPSTREAM = "https://github.com/OrcaSlicer/OrcaSlicer.git"
SNAPMAKER = "https://github.com/Snapmaker/snapmaker-profiles.git"
INDEX = "resources/profiles/Snapmaker.json"
VERSION = re.compile(r'("version":\s*")([0-9]+(?:\.[0-9]+){3})(")')
# Added to the third field of OrcaSlicer's bundle version, so the fork's bundle is always the newer one.
FORK_OFFSET = 50
# Files the import writes again, whatever they hold.
REWRITTEN = re.compile(r"^resources/profiles/Snapmaker/filament/Generic PLA\b.* @U1 .*\.json$")


def git(*args, check=True, capture=True):
    result = subprocess.run(["git", *args], cwd=ROOT, text=True, stdout=subprocess.PIPE if capture else None)
    if check and result.returncode:
        sys.exit(f"git {' '.join(args)} failed")
    return result


def tool(*args):
    subprocess.run([sys.executable, *args], cwd=ROOT, check=True)


def parse(version):
    return tuple(int(part) for part in version.split("."))


def bundle_version(text):
    return parse(VERSION.search(text).group(2))


def set_bundle_version(version):
    path = ROOT / INDEX
    text = path.read_text(encoding="utf-8")
    dotted = ".".join(f"{part:02d}" for part in version)
    path.write_text(VERSION.sub(lambda m: m.group(1) + dotted + m.group(3), text, count=1), encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--ref", default="main", help="OrcaSlicer branch or tag to merge (default: main)")
    parser.add_argument("--skip-merge", action="store_true", help="only import Snapmaker's presets")
    args = parser.parse_args()

    if git("status", "--porcelain").stdout.strip():
        sys.exit("the checkout has uncommitted changes")
    before = bundle_version(git("show", f"HEAD:{INDEX}").stdout)

    if not args.skip_merge:
        git("fetch", "--no-tags", UPSTREAM, args.ref, capture=False)
        upstream = git("rev-parse", "FETCH_HEAD^{commit}").stdout.strip()
        if git("merge", "--no-edit", "-m", f"Merge OrcaSlicer {args.ref} ({upstream[:10]})", upstream,
               check=False, capture=False).returncode:
            conflicts = git("diff", "--name-only", "--diff-filter=U").stdout.split("\n")
            conflicts = [c for c in conflicts if c]
            others = [c for c in conflicts if c != INDEX and not REWRITTEN.search(c)]
            if others or not conflicts:
                sys.exit("resolve these, `git commit`, then run this again with --skip-merge:\n  "
                         + "\n  ".join(others))
            git("checkout", "--theirs", "--", *conflicts)
            tool("scripts/orca_profile_tool.py", "update-index", "--vendor", "Snapmaker")
            git("add", "--", *conflicts, INDEX)
            git("commit", "--no-edit")

    with tempfile.TemporaryDirectory() as folder:
        subprocess.run(["git", "clone", "--quiet", "--depth", "1", SNAPMAKER, folder], check=True)
        tool("scripts/import_snapmaker_profiles.py", "--source", folder)
    for command in ("normalize", "update-index", "fix-variant", "generate-id"):
        tool("scripts/orca_profile_tool.py", command, "--vendor", "Snapmaker")

    # A changed bundle needs a higher version, or an installed slicer keeps its cached copy of the old one.
    now = bundle_version((ROOT / INDEX).read_text(encoding="utf-8"))
    if now[2] < FORK_OFFSET:
        now = (now[0], now[1], now[2] + FORK_OFFSET, now[3])
    changed = git("status", "--porcelain", "--", "resources/profiles").stdout.strip()
    if changed and now <= before:
        now = (*before[:3], before[3] + 1)
    set_bundle_version(max(now, before))

    tool("scripts/orca_profile_tool.py", "check")
    if git("status", "--porcelain").stdout.strip():
        git("add", "-A", "--", "resources/profiles/Snapmaker", INDEX, "scripts/snapmaker_imported_presets.json")
        git("commit", "-m", "Snapmaker U1: import the newest presets from Snapmaker's profiles")
    print("up to date:", git("log", "-1", "--format=%h %s").stdout.strip())


if __name__ == "__main__":
    main()

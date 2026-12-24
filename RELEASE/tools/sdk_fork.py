#!/usr/bin/env python3
"""The project's ReXGlue SDK fork and the patch files, kept in step.

The setup tool builds the SDK from the project's fork (branch cod3) at the
commit COD_3_WAW_Setup-tool/patches/fork.json names, plus any patch file that
commit doesn't hold yet. When the fork can't be fetched, or a patch file it
holds has changed, it builds from the official SDK commit plus every patch
file instead. Both routes must give the same tree; this tool checks that and
moves the pin.

    python3 tools/sdk_fork.py status
        What the setup tool would do with the patch files as they are now
        (no git, no network).

    python3 tools/sdk_fork.py verify --repo PATH [--commit SHA] [--hold all|NNNN]
        In a git repository that has both the official commit and the fork
        commit (a clone of the fork that also fetched the official repo, say),
        applies the patch files the fork commit should hold to the official
        commit in a temporary worktree, edits the resolve shaders like the
        setup tool, and compares the result with the fork commit. PATH's own
        working tree is never touched. --hold NNNN: only the patch files
        numbered up to NNNN (the default is every file in patches/).

    python3 tools/sdk_fork.py pin --repo PATH --commit SHA [--hold all|NNNN] [--fork-url URL] [--branch NAME]
        verify, then rewrite patches/fork.json for that commit.

    python3 tools/sdk_fork.py renew --repo PATH --branch NAME
        Makes a new branch in PATH (a clone of the fork) with all patch files
        as they are now: one commit for each, on top of the official commit,
        then the shader edit. Verifies it and prints the push and pin commands
        for the owner. Older branches stay as they are, so older releases of
        the project keep finding their commits.

    python3 tools/sdk_fork.py export --repo PATH --commit SHA --name NNNN-short-name
        Writes one fork commit as patches/NNNN-short-name.patch, so the
        backup route (official SDK + patch files) has it too.

Windows-only patches (patches/mingw) are never in the fork's cod3 branch: the
Windows version's build applies them on top, on either route.
"""
from __future__ import annotations

import argparse
import json
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOOL = ROOT / "COD_3_WAW_Setup-tool"
sys.path.insert(0, str(TOOL))

from c3w import pipeline, sdk_shaders  # noqa: E402

PATCHES = TOOL / "patches"
DEFAULT_FORK_URL = "https://github.com/SirCarls/COD3-rexglue-sdk.git"


def git(repo: Path, *args: str, capture: bool = False) -> str:
    r = subprocess.run(["git", "-C", str(repo), *args], check=True, text=True,
                       stdout=subprocess.PIPE if capture else None)
    return (r.stdout or "").strip()


def held_patches(hold: str, patches_dir: Path = PATCHES):
    """The main-list patch files a fork commit holds: all, or those numbered
    up to NNNN."""
    files = pipeline.patch_files(patches_dir, cross_windows=False)
    if hold == "all":
        return files
    if not re.fullmatch(r"\d{4}", hold):
        raise SystemExit("--hold takes 'all' or a four-digit patch number")
    return [p for p in files if p.name[:4] <= hold]


def apply_patch(tree: Path, patch: Path, scratch: Path) -> None:
    """All of the patch but what it changes inside submodules: git keeps those files in repositories of their own, so
    no commit of the fork can hold them. The setup tool applies that part from the patch file."""
    left_out = [f"--exclude={name}" for name in pipeline.files_in_submodules(patch)]
    git(tree, "apply", "--whitespace=nowarn", *left_out, str(pipeline.lf_patch(patch, scratch)))


def tree_of(repo: Path, patches, commit_base: str) -> str:
    """The tree id of the official commit with `patches` applied and the
    resolve shaders edited, made in a temporary worktree."""
    tmp = Path(tempfile.mkdtemp(prefix="sdk-fork-"))
    wt = tmp / "tree"
    try:
        git(repo, "worktree", "add", "-q", "--detach", str(wt), commit_base)
        scratch = tmp / "lf"
        for p in patches:
            apply_patch(wt, p, scratch)
        sdk_shaders.edit_sdk(wt)
        git(wt, "add", "-A")
        return git(wt, "write-tree", capture=True)
    finally:
        subprocess.run(["git", "-C", str(repo), "worktree", "remove", "--force", str(wt)],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        shutil.rmtree(tmp, ignore_errors=True)


def verify(repo: Path, commit: str, hold: str) -> bool:
    patches = held_patches(hold)
    want = git(repo, "rev-parse", f"{commit}^{{tree}}", capture=True)
    got = tree_of(repo, patches, pipeline.SDK_COMMIT)
    if got == want:
        print(f"OK: the official {pipeline.SDK_COMMIT[:9]} + {len(patches)} patch files "
              f"({patches[0].name[:4]}-{patches[-1].name[:4]}) + the shader edit = fork {commit[:9]} (tree {want[:9]})")
        return True
    names = git(repo, "diff-tree", "-r", "--name-only", got, want, capture=True)
    print(f"DIFFERENT: official + patch files gives tree {got[:9]}, fork {commit[:9]} has {want[:9]}. Files:")
    print("  " + "\n  ".join(names.splitlines()[:50]))
    return False


class ForkBranch:
    """A new branch of the fork: the official commit, one commit for each patch file, then the resolve shader edit."""

    def __init__(self, repo: Path, name: str, author_of: str) -> None:
        self.repo = repo
        self.name = name
        self.author, self.address = git(repo, "log", "-1", "--format=%an%n%ae", author_of, capture=True).splitlines()
        if not self.address.endswith("@users.noreply.github.com"):
            raise SystemExit(f"{author_of[:9]} was made with a real mail address; commits here use GitHub's noreply one")

    def make(self, patches) -> str:
        """The branch's last commit. Refuses a name that is in use, so nothing that was pushed is ever replaced."""
        if subprocess.run(["git", "-C", str(self.repo), "rev-parse", "-q", "--verify", f"refs/heads/{self.name}"],
                          stdout=subprocess.DEVNULL).returncode == 0:
            raise SystemExit(f"There is a branch {self.name} already; take another name.")
        with tempfile.TemporaryDirectory(prefix="sdk-fork-") as folder:
            tree = Path(folder) / "tree"
            git(self.repo, "worktree", "add", "-q", "--detach", str(tree), pipeline.SDK_COMMIT)
            try:
                for patch in patches:
                    apply_patch(tree, patch, Path(folder) / "lf")
                    git(tree, "add", "-A")
                    self._commit(tree, f"cod3 {patch.stem[:4]}: {patch.stem[5:].replace('-', ' ')}")
                sdk_shaders.edit_sdk(tree)
                git(tree, "add", "-A")
                self._commit(tree, "cod3: Vulkan resolve shaders edited for the 4096-tile EDRAM")
                git(tree, "branch", self.name)
                return git(tree, "rev-parse", "HEAD", capture=True)
            finally:
                git(self.repo, "worktree", "remove", "--force", str(tree))

    def _commit(self, tree: Path, subject: str) -> None:
        git(tree, "-c", f"user.name={self.author}", "-c", f"user.email={self.address}", "-c", "commit.gpgsign=false",
            "commit", "-q", "--allow-empty", "-m", subject)


def cmd_renew(args) -> int:
    repo = Path(args.repo)
    commit = ForkBranch(repo, args.branch, pipeline.read_fork_file(PATCHES)["commit"]).make(held_patches("all"))
    if not verify(repo, commit, "all"):
        return 1
    print(f"Push it:  git -C {repo} push {DEFAULT_FORK_URL} {args.branch}")
    print(f"Then pin: python3 tools/sdk_fork.py pin --repo {repo} --commit {commit} --branch {args.branch}")
    return 0


def cmd_status(_args) -> int:
    src = pipeline.plan_sdk_source(PATCHES, cross_windows=False, shaders_version=sdk_shaders.version())
    if src.fork_commit:
        print(f"Builds use the fork {src.fork_repo} at {src.fork_commit}")
        if src.fork_patches:
            print("  plus newer patch files: " + ", ".join(p.name for p in src.fork_patches))
        print(f"  (backup: the official {pipeline.SDK_COMMIT[:9]} + {len(src.official_patches)} patch files)")
    else:
        print(f"Builds use the official {pipeline.SDK_COMMIT[:9]} + {len(src.official_patches)} patch files: "
              f"{src.why_not_fork}")
    return 0


def cmd_verify(args) -> int:
    commit = args.commit or pipeline.read_fork_file(PATCHES)["commit"]
    return 0 if verify(Path(args.repo), commit, args.hold) else 1


def cmd_pin(args) -> int:
    repo = Path(args.repo)
    commit = git(repo, "rev-parse", f"{args.commit}^{{commit}}", capture=True)
    if not verify(repo, commit, args.hold):
        return 1
    data = {
        "repo": args.fork_url,
        "branch": args.branch,
        "commit": commit,
        "base": pipeline.SDK_COMMIT,
        "shaders": sdk_shaders.version(),
        "patches": {p.relative_to(PATCHES).as_posix(): pipeline.patch_hash(p) for p in held_patches(args.hold)},
    }
    if not pipeline._GITHUB_REPO_URL.match(data["repo"]):
        raise SystemExit(f"--fork-url must look like https://github.com/OWNER/REPO.git, not {data['repo']}")
    path = PATCHES / pipeline.FORK_FILE
    path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"Wrote {path.relative_to(ROOT)}: {commit[:9]} holds {len(data['patches'])} patch files")
    return 0


def cmd_export(args) -> int:
    if not re.fullmatch(r"\d{4}-[a-z0-9][a-z0-9-]*", args.name):
        raise SystemExit("--name looks like 0065-short-name-in-lowercase")
    out = PATCHES / f"{args.name}.patch"
    if out.exists():
        raise SystemExit(f"{out.relative_to(ROOT)} exists already")
    diff = subprocess.run(["git", "-C", args.repo, "diff", "--no-color", "--no-ext-diff", f"{args.commit}^",
                           args.commit], check=True, capture_output=True).stdout
    if not diff:
        raise SystemExit("that commit changes nothing")
    out.write_bytes(diff)
    print(f"Wrote {out.relative_to(ROOT)} ({len(diff)} bytes)")
    return 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("status")
    for name in ("verify", "pin"):
        s = sub.add_parser(name)
        s.add_argument("--repo", required=True)
        s.add_argument("--commit", required=(name == "pin"))
        s.add_argument("--hold", default="all")
        if name == "pin":
            s.add_argument("--fork-url", default=DEFAULT_FORK_URL)
            s.add_argument("--branch", default="cod3")
    s = sub.add_parser("renew")
    s.add_argument("--repo", required=True)
    s.add_argument("--branch", required=True)
    s = sub.add_parser("export")
    s.add_argument("--repo", required=True)
    s.add_argument("--commit", required=True)
    s.add_argument("--name", required=True)
    args = ap.parse_args(argv)
    return {"status": cmd_status, "verify": cmd_verify, "pin": cmd_pin, "renew": cmd_renew, "export": cmd_export}[args.cmd](args)


if __name__ == "__main__":
    sys.exit(main())

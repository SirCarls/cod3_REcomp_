"""A git folder that only this tool works in (the SDK's sources, xboxrecomp's), put right after a run that was cut off.

git writes `<name>.lock` beside the file it is changing and renames it when done. A git that is stopped halfway (the
window closed, the PC switched off) leaves that file behind, and from then on every git command there ends with "Another
git process seems to be running in this repository". The files it was writing are left half written or empty.

InUse makes sure that no other copy of the tool works in the folder; under it, a lock file can only be one left behind,
so remove_locks_left_behind may take it away. git then puts the damaged files right by itself.
"""
import os
from pathlib import Path
from typing import List

from .common import Log, SetupError

IN_USE_FILE = "cod3-setup-in-use"   # in the .git folder; not called .lock: those are git's


class InUse:
    """Held while this tool changes the git folder. The system lets it go when a program ends, however it ends, so it
    is never left behind itself."""

    def __init__(self, git_dir: Path):
        self.path = Path(git_dir) / IN_USE_FILE
        self.file = None

    def __enter__(self) -> "InUse":
        self.file = open(self.path, "a+b")
        try:
            if os.name == "nt":
                import msvcrt
                self.file.seek(0)
                msvcrt.locking(self.file.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(self.file.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            self.file.close()
            raise SetupError(f"Another copy of the setup tool is working in {self.path.parent.parent}. Wait until it "
                             "is done, then build again.")
        return self

    def __exit__(self, *exc) -> None:
        self.file.close()   # closing it lets go of it


def remove_locks_left_behind(git_dir: Path, log: Log) -> List[Path]:
    """Removes the lock files a stopped git left in `git_dir` and in its submodules' folders (.git/modules). Call it
    under InUse only. git allows no branch or tag whose name ends in .lock, so nothing else has such a name."""
    left = sorted(p for p in Path(git_dir).rglob("*.lock") if p.is_file())
    for lock in left:
        lock.unlink()
    if left:
        log.info("An earlier run was stopped while git was writing; its leftovers are removed: "
                 + ", ".join(p.relative_to(git_dir).as_posix() for p in left))
    return left

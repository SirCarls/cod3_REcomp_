"""A source that came as files, not from git, made into the git folder the build fetches from: GitHub's "Download
ZIP" of the commit, or the project's release archive (.tar.gz) as another project keeps it.

Such an archive has the commit's files but not the commit, so the files alone wouldn't tell whether they are the
pinned ones. data/source_commits.json has each commit's own text as git keeps it. Its SHA-1 is the pinned commit id,
and it names the id of the whole folder tree. The archive's files are put into a new git folder, git works out their
tree id, and only when that is the one the commit names is the commit put there too. One changed byte in any file
gives another id.
"""
from __future__ import annotations

import os
import re
import stat
import subprocess
import tarfile
import tempfile
import zipfile
from pathlib import Path
from typing import BinaryIO, Collection, Iterator, Mapping, Optional, Sequence, Tuple

from . import common
from .common import Log, SetupError
from .pinned_files import PinnedSource, SourceRecord


class SourceSnapshot:
    """One archive of a source's files. A subclass reads its format (_files)."""

    LIMIT = 4_000_000_000   # bytes unpacked: more than any source here has

    def __init__(self, path: Path, source: PinnedSource, record: SourceRecord, git: Path, log: Log,
                 env: Optional[Mapping[str, str]] = None) -> None:
        self.path = Path(path)
        self.source = source
        self.record = record
        self.git = git
        self.log = log
        self.env = env

    def make_repository(self, folder: Path) -> Path:
        """A git folder inside `folder` that has the pinned commit. Raises SetupError when the archive isn't that
        commit."""
        finished = Path(folder) / f"{self.source.name}-{self.source.commit}.git"
        if finished.is_dir():
            return finished
        self.log.info(f"Checking the files of {self.path}")
        finished.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="unchecked-", dir=str(finished.parent)) as unchecked:
            repository = Path(unchecked) / "source.git"
            self._run("init", "-q", "--bare", "--template=", str(repository))
            self._put_files_in(repository)
            self._put_commit_in(repository)
            os.replace(repository, finished)
        return finished

    def _put_files_in(self, repository: Path) -> None:
        tree = self._import(repository, ())
        if tree != self.record.tree:
            # Files marked "eol=crlf" in the project's .gitattributes have Windows line ends in the archive, and
            # plain ones in the commit.
            tree = self._import(repository, self._files_with_windows_line_ends(repository))
        if tree != self.record.tree:
            raise SetupError(f"{self.path.name} isn't {self.source.name} at commit {self.source.commit[:12]}: its "
                             "files differ, so it isn't used.")

    def _put_commit_in(self, repository: Path) -> None:
        commit = self._run("-C", str(repository), "hash-object", "-t", "commit", "-w", "--stdin",
                           sent=self.record.commit_text).decode("ascii").strip()
        if commit != self.source.commit:
            raise SetupError(f"data/source_commits.json has another text for {self.source.name}'s commit.")
        (repository / "shallow").write_bytes(f"{commit}\n".encode("ascii"))   # the commits before it aren't here
        self._run("-C", str(repository), "update-ref", "refs/heads/pinned", commit)
        self._run("-C", str(repository), "update-ref", "-d", self.UNCHECKED)

    UNCHECKED = "refs/heads/unchecked"

    def _import(self, repository: Path, with_windows_line_ends: Collection[str]) -> str:
        """Hands git the zip's files as one new commit; returns the id of their tree."""
        with tempfile.TemporaryFile(dir=str(repository)) as orders:
            orders.write(f"reset {self.UNCHECKED}\n\ncommit {self.UNCHECKED}\n".encode("ascii"))
            orders.write(b"committer setup-tool <> 0 +0000\ndata 0\n")
            for name, mode, content in self._files():
                if name in with_windows_line_ends:
                    content = content.replace(b"\r\n", b"\n")
                orders.write(f"M {mode} inline {self._quoted(name)}\ndata {len(content)}\n".encode("utf-8"))
                orders.write(content + b"\n")
            for name, commit in self.record.submodules.items():   # an empty folder in the archive
                orders.write(f"M 160000 {commit} {self._quoted(name)}\n".encode("utf-8"))
            orders.seek(0)
            self._run("-C", str(repository), "fast-import", "--quiet", "--force", read_from=orders)
        return self._run("-C", str(repository), "rev-parse", f"{self.UNCHECKED}^{{tree}}").decode("ascii").strip()

    def _files(self) -> Iterator[Tuple[str, str, bytes]]:
        """(path, git's file mode, content) of everything in the archive, without the one folder all of it is in."""
        raise NotImplementedError

    def _refuse_when_too_big(self, unpacked: int) -> None:
        if unpacked > self.LIMIT:
            raise SetupError(f"{self.path.name} is far too big for {self.source.name}.")

    def _files_with_windows_line_ends(self, repository: Path) -> Collection[str]:
        names = "\0".join(name for name, _, _ in self._files()).encode("utf-8")
        self._run("-C", str(repository), "read-tree", self.UNCHECKED)
        answer = self._run("-C", str(repository), "check-attr", "--cached", "--stdin", "-z", "eol", sent=names)
        fields = answer.decode("utf-8").split("\0")   # path, "eol", value; path, "eol", value ...
        return {fields[i] for i in range(0, len(fields) - 2, 3) if fields[i + 2] == "crlf"}

    @staticmethod
    def _quoted(name: str) -> str:
        if not name or re.search(r"[\x00-\x1f]", name):
            raise SetupError("The archive has a file without a usable name.")
        return '"' + name.replace("\\", "\\\\").replace('"', '\\"') + '"'

    def _run(self, *arguments: str, sent: Optional[bytes] = None, read_from: Optional[BinaryIO] = None) -> bytes:
        command: Sequence[str] = [str(self.git), *arguments]
        options: dict = {"stdin": read_from} if read_from else {"input": sent or b""}
        if common.IS_WINDOWS:
            options["creationflags"] = 0x08000000   # no console window
        done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=self.env, **options)
        if done.returncode != 0:
            raise SetupError(f"git couldn't take the files of {self.path.name}: "
                             + done.stderr.decode("utf-8", "replace").strip()[:300])
        return done.stdout


class SourceZip(SourceSnapshot):
    """GitHub's "Download ZIP" of a commit."""

    def _files(self) -> Iterator[Tuple[str, str, bytes]]:
        try:
            with zipfile.ZipFile(self.path) as archive:
                entries = [entry for entry in archive.infolist() if not entry.is_dir()]
                self._refuse_when_too_big(sum(entry.file_size for entry in entries))
                for entry in entries:
                    mode = entry.external_attr >> 16
                    kind = "120000" if stat.S_ISLNK(mode) else "100755" if mode & 0o100 else "100644"
                    yield entry.filename.partition("/")[2], kind, self._content(archive, entry)
        except (OSError, ValueError, RuntimeError, NotImplementedError, zipfile.BadZipFile) as problem:
            raise SetupError(f"{self.path.name} can't be read ({problem}).")

    @staticmethod
    def _content(archive: zipfile.ZipFile, entry: zipfile.ZipInfo) -> bytes:
        """One file, unpacked piece by piece. Asked for all at once, zipfile unpacks as much as the data holds before
        it cuts that to the size the zip claims, so the claimed sizes (LIMIT) wouldn't limit the memory."""
        with archive.open(entry) as packed:
            return b"".join(iter(lambda: packed.read(1 << 20), b""))


class SourceTarball(SourceSnapshot):
    """A release archive (.tar.gz or .tar.xz). Nothing is unpacked onto the disk: the files go straight to git."""

    def _files(self) -> Iterator[Tuple[str, str, bytes]]:
        unpacked = 0
        try:
            with tarfile.open(self.path) as archive:
                for entry in archive:
                    if entry.isdir():
                        continue
                    name = entry.name.partition("/")[2]
                    if entry.issym():
                        yield name, "120000", entry.linkname.encode("utf-8")
                    elif entry.isfile():
                        unpacked += entry.size
                        self._refuse_when_too_big(unpacked)
                        with archive.extractfile(entry) as packed:
                            yield name, "100755" if entry.mode & 0o100 else "100644", packed.read()
                    else:
                        raise SetupError(f"{self.path.name} holds something that is no file: {entry.name}")
        except (OSError, ValueError, EOFError, tarfile.TarError) as problem:
            raise SetupError(f"{self.path.name} can't be read ({problem}).")

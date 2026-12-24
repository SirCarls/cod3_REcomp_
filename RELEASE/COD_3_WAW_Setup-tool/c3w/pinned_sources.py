"""Fetching the sources the build takes from git, each at its one commit, from any place that has it.

A git commit id is worked out from the content of all its files, and git checks every file it receives against it. So a
place can't hand out anything else under the id: whoever runs it, the source is the pinned one or the fetch fails.
Branches and tags are never used: they can be moved.

Some sources have a further kind of place: the project's release archive, kept by another project. It is downloaded
like any other pinned file and turned into a git folder only when its files give exactly the commit's tree.
"""
from __future__ import annotations

from pathlib import Path
from typing import Dict, List, Mapping, NamedTuple, Optional, Sequence

from .common import Install, Log, NotApproved, Runner, SetupError
from .dependency_table import DependencyTable
from .pinned_download import PinnedDownloader
from .pinned_files import PinnedFile, PinnedSource, sites_text
from .source_zip import SourceTarball, SourceZip
from .user_downloads import UserDownloads


SDK = DependencyTable.of_this_tool().sources["rexglue-sdk"]
XBOXRECOMP = DependencyTable.of_this_tool().sources["xboxrecomp"]
SDK_PARTS = DependencyTable.of_this_tool().sdk_parts


def places_of_the_sdk() -> str:
    """Every site the SDK and its parts may be fetched from, as the approval list shows it."""
    sources = (SDK, *SDK_PARTS.values())
    return sites_text(tuple(address for source in sources for address in source.addresses)
                      + tuple(address for source in sources for file in source.archives for address in file.addresses))


class Place(NamedTuple):
    """One place a source can be fetched from."""
    number: int     # its position: the git places first, then the release archives
    address: str    # what git is given
    shown: str      # the address the user reads (for an archive, where it was downloaded from)


class SourceFetcher:
    """Fetches a pinned commit into a git folder, from the first of its places that has it. A zip the user put into the
    input folder comes first. `approval` is the yes the caller already has for this source; without it a release
    archive's download is asked for."""

    def __init__(self, tools: Path, git: Path, runner: Runner, log: Log,
                 env: Optional[Mapping[str, str]] = None, settings: Sequence[str] = (),
                 approval: Optional[Install] = None) -> None:
        self.git = git
        self.tools = Path(tools)   # where a zip is turned into what git needs
        self.runner = runner
        self.log = log
        self.env = env
        self.settings = list(settings)   # git's own "-c name=value" arguments
        self.approval = approval
        self.own_downloads = UserDownloads()

    def fetch(self, source: PinnedSource, folder: Path) -> None:
        """Raises SetupError when no place had the commit."""
        own = self.own_address(source)
        if own:
            self.run(folder, "fetch", "--depth", "1", own, source.commit)
            if self.has(source, folder):
                return
        tried: List[str] = []
        place = self.next_place(source, 0)
        while place:
            self.run(folder, "fetch", "--depth", "1", place.address, source.commit)
            if self.has(source, folder):
                return
            tried.append(place.shown)
            self.log.warn(f"{source.name} didn't come from {place.shown}.")
            place = self.next_place(source, place.number + 1)
        raise SetupError(f"The source of {source.name} (commit {source.commit[:12]}) couldn't be fetched from "
                         + " or ".join(tried) + ". Check the internet connection and build again.\n"
                         + self.own_downloads.advice([source.zip_address()]))

    def own_address(self, source: PinnedSource) -> Optional[str]:
        """What git can fetch the source from when the user put its zip into the input folder."""
        path = self.own_downloads.source_zip(source, self.log)
        record = DependencyTable.source_record(source) if path else None
        if not path or not record:
            return None
        try:
            made = SourceZip(path, source, record, self.git, self.log, self.env)
            return made.make_repository(self.tools / "own-sources").resolve().as_uri()
        except (SetupError, OSError) as problem:
            self.log.warn(str(problem))
            return None

    def next_place(self, source: PinnedSource, number: int) -> Optional[Place]:
        """The first usable place from `number` on; None after the last. An archive that can't be had is passed over."""
        if number < len(source.addresses):
            return Place(number, source.addresses[number], source.addresses[number])
        for at in range(number - len(source.addresses), len(source.archives)):
            made = self._repository_of(source, source.archives[at])
            if made:
                return Place(len(source.addresses) + at, made, source.archives[at].addresses[0])
        return None

    def _repository_of(self, source: PinnedSource, archive: PinnedFile) -> Optional[str]:
        """What git can fetch the source from, made from one of its release archives; None when that didn't work."""
        record = DependencyTable.source_record(source)
        if not record:
            return None
        folder = self.tools / "source-archives" / f"{source.name}-{source.commit[:12]}"
        approval = self.approval or Install(archive.addresses[0], f"{source.name}'s source (release archive)",
                                            str(folder), archive.size_text(), archive.sites_text())
        try:
            path = PinnedDownloader(self.log, self.runner.cancel).fetch(archive, folder, approval)
            made = SourceTarball(path, source, record, self.git, self.log, self.env)
            return made.make_repository(folder).resolve().as_uri()
        except NotApproved:
            raise
        except (SetupError, OSError) as problem:
            self.log.warn(str(problem))
            return None

    def has(self, source: PinnedSource, folder: Path) -> bool:
        """The commit is there (asked quietly: git's "not a valid object" isn't news for the log)."""
        code, _ = self.runner.capture([self.git, *self.settings, "cat-file", "-e", f"{source.commit}^{{commit}}"],
                                      cwd=folder, env=self.env)
        return code == 0

    def run(self, folder: Path, *arguments: str) -> int:
        return self.runner.run([self.git, *self.settings, *arguments], cwd=folder, env=self.env, check=False)


class SubmoduleAddresses:
    """Where git fetches the SDK's submodules from: at first the user's own zips and the places the SDK names, and for
    one that can't be had there, the next place in SDK_PARTS."""

    def __init__(self, fetcher: SourceFetcher, checkout: Path) -> None:
        self.fetcher = fetcher
        self.checkout = checkout
        self.given_up: Dict[str, int] = {}   # how many places of each submodule didn't work

    def use_own_downloads(self) -> None:
        """Points git at the zips in the input folder, before it is told to fetch anything."""
        for source in SDK_PARTS.values():
            address = self.fetcher.own_address(source)
            if address:
                path = f"thirdparty/{source.name}"
                self.fetcher.run(self.checkout, "config", f"submodule.{path}.url", address)
                self.given_up[path] = -1   # the first of its other places is still to come

    def use_next(self, paths: Sequence[str]) -> List[str]:
        """Points git at the next place for each of these submodules (thirdparty/<name>). Returns those that had
        one."""
        changed = []
        for path in dict.fromkeys(paths):
            source = SDK_PARTS.get(Path(path).name)
            place = self.fetcher.next_place(source, self.given_up.get(path, 0) + 1) if source else None
            if not place:
                continue
            self.given_up[path] = place.number
            self.fetcher.run(self.checkout, "config", f"submodule.{path}.url", place.address)
            self.fetcher.log.warn(f"{path} couldn't be fetched; trying {place.shown}.")
            changed.append(path)
        return changed

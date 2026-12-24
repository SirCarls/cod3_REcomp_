"""Getting a pinned file (c3w/pinned_files.py) from whichever of its places still has it."""
from __future__ import annotations

import threading
from pathlib import Path
from typing import List

from . import common
from .common import Install, Log, NotApproved, SetupError
from .pinned_files import PinnedFile, site_of
from .user_downloads import UserDownloads


class PinnedDownloader:
    """Asks a file's places one after the other until one hands out exactly the pinned file. A place that is gone, cuts
    the download off or sends anything else is left, said so in the log, and the next one is asked. There is no way
    to accept a file whose size or SHA-256 differs."""

    def __init__(self, log: Log, cancel: threading.Event) -> None:
        self.log = log
        self.cancel = cancel
        self.own_downloads = UserDownloads()

    def fetch(self, file: PinnedFile, folder: Path, approval: Install) -> Path:
        """The file in `folder`: the one that is there already when it is the right one, else the user's own download
        from the input folder, else downloaded after the user's approval. Raises NotApproved, or SetupError when no
        place had it."""
        there = Path(folder) / file.name
        if not (there.is_file() and common.sha256_file(there) == file.sha256):
            own = self.own_downloads.copy_to(file, Path(folder), self.log)
            if own:
                return own
        failures: List[str] = []
        for address in file.addresses:
            try:
                return common.download(address, Path(folder) / file.name, self.log, self.cancel, sha256=file.sha256,
                                       approval=approval, size=file.size)
            except NotApproved:
                raise
            except SetupError as problem:
                failures.append(f"{site_of(address)}: {problem}")
                self.log.warn(f"{file.name} didn't come from {site_of(address)}; "
                              + (f"trying {site_of(file.addresses[len(failures)])}."
                                 if len(failures) < len(file.addresses) else "that was the last place."))
        raise SetupError(f"{file.name} couldn't be downloaded. Check the internet connection and build again.\n  - "
                         + "\n  - ".join(failures) + "\n" + self.own_downloads.advice(list(file.addresses)))

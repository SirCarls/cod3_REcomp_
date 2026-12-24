"""What "pinned" means here: one file by its SHA-256, or one git commit by its id, with every place that hands it out.

Only the SHA-256 (or the commit id, which git works out from the content) decides whether something downloaded is used.
A place is on the list because it is likely to be there when another one is gone, never because it is taken at its
word: anything with other content is thrown away and the next place is asked. So a hijacked or faked link can cost
time, not safety. Which files, versions and places: data/dependencies.json (c3w/dependency_table.py reads it).
"""
from __future__ import annotations

from dataclasses import dataclass
from typing import Dict, Optional, Tuple
from urllib.parse import urlsplit


def site_of(address: str) -> str:
    return urlsplit(address).hostname or ""


def sites_text(addresses: Tuple[str, ...]) -> str:
    """Where something comes from, as the approval list shows it: "github.com, or sourceforge.net if that fails"."""
    sites = list(dict.fromkeys(site_of(address) for address in addresses))
    return "".join(sites[:1]) + (f", or {' or '.join(sites[1:])} if that fails" if sites[1:] else "")


@dataclass(frozen=True)
class PinnedFile:
    """One file, whichever place it comes from."""
    name: str
    size: Optional[int]           # in bytes; None where only the SHA-256 is known (Cargo.lock names no sizes)
    sha256: str
    addresses: Tuple[str, ...]    # asked in this order

    def sites_text(self) -> str:
        return sites_text(self.addresses)

    def size_text(self) -> str:
        """For the approval list: "under 1 MB", "about 45 MB", "about 2.0 GB"."""
        if self.size is None or self.size < 1_000_000:
            return "under 1 MB"
        if self.size < 1_000_000_000:
            return f"about {round(self.size / 1_000_000)} MB"
        return f"about {self.size / 1_000_000_000:.1f} GB"


@dataclass(frozen=True)
class SourceRecord:
    """What git keeps for a commit besides the files (data/source_commits.json)."""
    commit_text: bytes            # its SHA-1 is the commit id
    submodules: Dict[str, str]    # folder -> commit: other projects the tree points to

    @property
    def tree(self) -> str:
        """The id of the folder tree, which git works out from every file's name, mode and content."""
        return self.commit_text[len(b"tree "):].split(b"\n", 1)[0].decode("ascii")


@dataclass(frozen=True)
class PinnedSource:
    """One commit of one project, whichever place it is fetched from. Branches and tags are never used: they can be
    moved."""
    name: str
    commit: str
    addresses: Tuple[str, ...]    # asked in this order
    # The project's release archive of this commit as other projects keep it (MacPorts, Gentoo, Debian mirrors), for
    # when no git server has it. Its files must give exactly the commit's folder tree (c3w/source_zip.py).
    archives: Tuple[PinnedFile, ...] = ()

    def sites_text(self) -> str:
        return sites_text(self.addresses + tuple(address for file in self.archives for address in file.addresses))

    def project_name(self) -> str:
        """The project's name on GitHub, which its zips begin with."""
        return self.addresses[0].rsplit("/", 1)[1][:-len(".git")]

    def zip_address(self) -> str:
        """GitHub's "Download ZIP" of this commit, for a browser."""
        return f"{self.addresses[0][:-len('.git')]}/archive/{self.commit}.zip"

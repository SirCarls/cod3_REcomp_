#!/usr/bin/env python3
"""Changes and checks the list of everything the setup tool downloads (COD_3_WAW_Setup-tool/data/dependencies.json).
For whoever looks after the project, on Linux, Windows or macOS; the setup tool itself never runs this.

    python3 tools/update_dependency.py list
    python3 tools/update_dependency.py check [NAME ...]
    python3 tools/update_dependency.py move NAME VERSION [WORD=VALUE ...]
    python3 tools/update_dependency.py move-source NAME COMMIT [VERSION]
    python3 tools/update_dependency.py page

list         every program and source with its version, and the other words its addresses are made of.
check        downloads every file from every place and compares it with the list. The results go into
             data/download_checks.tsv. Exit code 1 when a place hands out anything else.
move         a program's new version, for every system at once: downloads its files from every place, and only when
             they are the same everywhere, and are in the maker's own list of checksums where there is one, writes the
             new version, sizes and SHA-256 values. A place that doesn't have the new version is noted and left out.
move-source  a source's new commit. For rexglue-sdk its submodules' new commits come along.
page         writes docs/DOWNLOADS.md and data/python-for-windows.txt (setup.bat's part) from the list. "check" and
             the moves do that too.

After a move, build and test the games before anybody else gets it. What it downloads isn't kept.
"""
from __future__ import annotations

import base64
import concurrent.futures
import copy
import datetime
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.error
import urllib.request
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Tuple

ROOT = Path(__file__).resolve().parent.parent
TOOL = ROOT / "COD_3_WAW_Setup-tool"
sys.path.insert(0, str(TOOL))

from c3w import dependency_table  # noqa: E402
from c3w.common import Log, SetupError  # noqa: E402
from c3w.dependency_table import Dependency, DependencyTable  # noqa: E402
from c3w.pinned_crates import PinnedCrates  # noqa: E402
from c3w.pinned_files import PinnedFile, PinnedSource, site_of  # noqa: E402
from c3w.source_zip import SourceTarball  # noqa: E402


class UpdateError(Exception):
    """The list stays as it is; the text says why."""


class NotThere(UpdateError):
    """A place doesn't have the file (it answered "not found")."""


@dataclass(frozen=True)
class Received:
    """What an address handed out."""
    sha256: str
    size: int
    site: str   # the one that really answered, after any redirects


class HttpsOnly(urllib.request.HTTPRedirectHandler):
    """Follows a redirect only to another https address."""

    def redirect_request(self, request, answer, code, message, headers, new_address):
        if not new_address.lower().startswith("https://"):
            raise UpdateError(f"{request.full_url} leads to {new_address}, which isn't https")
        return super().redirect_request(request, answer, code, message, headers, new_address)


class Web:
    """Reads https addresses. A download is measured and hashed, and only kept when a file to keep it in is given."""

    SECONDS = 60   # without a single byte

    def __init__(self) -> None:
        self._opener = urllib.request.build_opener(HttpsOnly)

    def receive(self, address: str, keep_in: Optional[Path] = None) -> Received:
        try:
            return self._receive_once(address, keep_in)
        except NotThere:
            raise
        except UpdateError:   # a connection that broke: once more, from the start
            return self._receive_once(address, keep_in)

    def _receive_once(self, address: str, keep_in: Optional[Path]) -> Received:
        digest, size = hashlib.sha256(), 0
        with self._open(address) as answer, open(keep_in or os.devnull, "wb") as kept:
            try:
                for block in iter(lambda: answer.read(1 << 20), b""):
                    digest.update(block)
                    kept.write(block)
                    size += len(block)
            except OSError as problem:
                raise UpdateError(f"{address}: cut off after {size} bytes ({problem})")
            announced = answer.headers.get("Content-Length")
            if announced and int(announced) != size:
                raise UpdateError(f"{address}: cut off after {size} of {announced} bytes")
            return Received(digest.hexdigest(), size, site_of(answer.geturl()))

    def text(self, address: str) -> str:
        with self._open(address) as answer:
            return answer.read().decode("utf-8")

    def _open(self, address: str):
        if not address.startswith("https://"):
            raise UpdateError(f"{address} isn't https")
        request = urllib.request.Request(address, headers={"User-Agent": "dependency-check/1.0"})
        try:
            return self._opener.open(request, timeout=self.SECONDS)
        except urllib.error.HTTPError as problem:
            kind = NotThere if problem.code in (404, 410) else UpdateError
            raise kind(f"{address}: {problem}")
        except OSError as problem:
            raise UpdateError(f"{address}: {problem}")


class GitPlaces:
    """Asks a git server for one commit, without its files."""

    def has(self, address: str, commit: str) -> bool:
        with tempfile.TemporaryDirectory(prefix="source-check-") as folder:
            self._git(folder, "init", "-q")
            self._git(folder, "fetch", "-q", "--depth", "1", "--filter=tree:0", address, commit)
            return self._git(folder, "rev-parse", "FETCH_HEAD").strip() == commit

    def record(self, address: str, commit: str) -> dict:
        """The commit's entry in data/source_commits.json (c3w/source_zip.py)."""
        with tempfile.TemporaryDirectory(prefix="source-check-") as folder:
            self._git(folder, "init", "-q")
            self._git(folder, "fetch", "-q", "--depth", "1", "--filter=blob:none", address, commit)
            text = subprocess.run(["git", "-C", folder, "cat-file", "commit", commit], stdout=subprocess.PIPE,
                                  check=True).stdout
            links = re.findall(r"^160000 commit ([0-9a-f]{40})\t(.+)$", self._git(folder, "ls-tree", "-r", commit),
                               re.M)
            return {"commit": base64.b64encode(text).decode("ascii"), "submodules": {name: sha for sha, name in links}}

    def submodules(self, address: str, commit: str) -> Dict[str, Tuple[str, str]]:
        """The commit's submodules in thirdparty/: {folder name: (address, commit)}."""
        with tempfile.TemporaryDirectory(prefix="source-check-") as folder:
            self._git(folder, "init", "-q")
            self._git(folder, "fetch", "-q", "--depth", "1", address, commit)
            commits = dict(re.findall(r"^160000 commit ([0-9a-f]{40})\s+thirdparty/(\S+)$",
                                      self._git(folder, "ls-tree", commit, "thirdparty/"), re.M))
            by_name = {name: sha for sha, name in commits.items()}
            Path(folder, "names").write_text(self._git(folder, "show", f"{commit}:.gitmodules"), encoding="utf-8")
            listed = self._git(folder, "config", "-f", "names", "--get-regexp", r"^submodule\..*\.(path|url)$")
            values: Dict[str, Dict[str, str]] = {}
            for line in listed.splitlines():
                key, value = line.split(" ", 1)
                values.setdefault(key.rsplit(".", 1)[0], {})[key.rsplit(".", 1)[1]] = value
            addresses = {Path(entry["path"]).name: entry["url"] for entry in values.values()}
            return {name: (addresses[name], sha) for name, sha in by_name.items()}

    @staticmethod
    def _git(folder: str, *arguments: str) -> str:
        done = subprocess.run(["git", "-C", folder, *arguments], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                              universal_newlines=True)
        if done.returncode != 0:
            raise UpdateError(done.stderr.strip().splitlines()[-1] if done.stderr.strip() else "git failed")
        return done.stdout


@dataclass(frozen=True)
class CheckRow:
    """One line of data/download_checks.tsv: what one address handed out, and when."""
    verdict: str    # "same", "DIFFERENT" or "failed"
    name: str
    expected: str   # the SHA-256 or commit it was compared with
    address: str
    answered_by: str
    day: str
    remark: str = ""

    def line(self) -> str:
        return "\t".join((self.verdict, self.name, self.expected, self.address, self.answered_by, self.day, self.remark))


class CheckRecord:
    """data/download_checks.tsv: the last check of every address in the list."""

    TITLES = "verdict\tname\tsha256 or commit\taddress\tanswered by\tday\tremark"

    def __init__(self, path: Path) -> None:
        self.path = path
        self.rows: Dict[Tuple[str, str], CheckRow] = {}
        if path.is_file():
            for line in path.read_text(encoding="utf-8").splitlines()[1:]:
                row = CheckRow(*line.split("\t"))
                self.rows[row.expected, row.address] = row

    def add(self, row: CheckRow) -> None:
        self.rows[row.expected, row.address] = row

    def passed(self, expected: str, address: str) -> bool:
        row = self.rows.get((expected, address))
        return bool(row and row.verdict == "same")

    def write(self, listed: Iterable[Tuple[str, str]]) -> None:
        """Without the rows of addresses that aren't listed any more."""
        wanted = set(listed)
        rows = sorted((row for key, row in self.rows.items() if key in wanted), key=lambda row: (row.name, row.address))
        self.path.write_bytes(("\n".join([self.TITLES, *(row.line() for row in rows)]) + "\n").encode("utf-8"))


class DownloadList:
    """data/dependencies.json and the files that are written from it."""

    def __init__(self, table_file: Path, lock_file: Path) -> None:
        self.table_file = table_file
        self.lock_file = lock_file
        self.table = DependencyTable.read(table_file)
        self.data = self.table.data

    def files(self) -> List[Tuple[str, PinnedFile]]:
        """Every file with the name of its program, or of the source it is a release archive of."""
        found = [(program.name, program.file(system)) for program in self.table.programs.values()
                 for system in program.systems]
        found += [(source.name, archive) for source in self.sources() for archive in source.archives]
        return found + [("crates", file) for file in PinnedCrates(self.table_file.parent, self.lock_file).files()]

    def sources(self) -> List[PinnedSource]:
        return [*self.table.sources.values(), *self.table.sdk_parts.values()]

    def everything(self) -> List[Tuple[str, str]]:
        """(SHA-256 or commit, address) of all there is to check."""
        return [(file.sha256, address) for _, file in self.files() for address in file.addresses] + \
               [(source.commit, address) for source in self.sources() for address in source.addresses]

    def write(self, data: dict) -> None:
        """The new list, once it proved to be readable."""
        DependencyTable(data)
        text = json.dumps(data, indent=2, ensure_ascii=False) + "\n"
        self.table_file.write_bytes(text.encode("utf-8"))
        self.table = DependencyTable.read(self.table_file)
        self.data = self.table.data


class CommitRecords:
    """data/source_commits.json: what git keeps for each source's commit, so that a user's zip of it can be checked."""

    def __init__(self, path: Path, git: GitPlaces) -> None:
        self.path = path
        self.git = git

    def renew(self, sources: List[PinnedSource]) -> None:
        old = json.loads(self.path.read_text(encoding="utf-8")) if self.path.is_file() else {}
        with concurrent.futures.ThreadPoolExecutor(6) as pool:
            new = {source.commit: pool.submit(self.git.record, source.addresses[0], source.commit)
                   for source in sources if source.commit not in old}
            entries = {source.commit: {"source": source.name, **(new[source.commit].result() if source.commit in new
                                                                 else old[source.commit])} for source in sources}
        self.path.write_bytes((json.dumps(entries, indent=2) + "\n").encode("ascii"))


class PlaceChecker:
    """The "check" command: does every place still hand out exactly what the list says?"""

    def __init__(self, downloads: DownloadList, record: CheckRecord, web: Web, git: GitPlaces) -> None:
        self.downloads = downloads
        self.record = record
        self.web = web
        self.git = git
        self.today = datetime.date.today().isoformat()

    def run(self, only: List[str]) -> List[CheckRow]:
        archives = {archive.sha256: source for source in self.downloads.sources() for archive in source.archives}
        with concurrent.futures.ThreadPoolExecutor(6) as pool:
            jobs = [pool.submit(self._file, file, address, archives.get(file.sha256))
                    for program, file in self.downloads.files()
                    if not only or program in only for address in file.addresses]
            jobs += [pool.submit(self._source, source, address) for source in self.downloads.sources()
                     if not only or source.name in only for address in source.addresses]
            rows = []
            for job in concurrent.futures.as_completed(jobs):
                rows.append(job.result())
                self.record.add(rows[-1])
                print(f"{rows[-1].verdict:9}  {rows[-1].address}  {rows[-1].remark}", flush=True)
        return rows

    def _file(self, file: PinnedFile, address: str, archive_of: Optional[PinnedSource] = None) -> CheckRow:
        """`archive_of`: the file is that source's release archive, so its files must give the pinned commit too."""
        with tempfile.TemporaryDirectory(prefix="archive-check-") as folder:
            kept = Path(folder) / file.name if archive_of else None
            try:
                got = self.web.receive(address, keep_in=kept)
            except UpdateError as problem:
                return CheckRow("failed", file.name, file.sha256, address, "", self.today,
                                self._short(problem, address))
            same = got.sha256 == file.sha256 and file.size in (None, got.size)
            remark = "" if same else f"got {got.size} bytes, {got.sha256}"
            if same and archive_of:
                remark = self._other_files(kept, archive_of, Path(folder))
                same = not remark
        return CheckRow("same" if same else "DIFFERENT", file.name, file.sha256, address, got.site, self.today, remark)

    @staticmethod
    def _other_files(archive: Path, source: PinnedSource, folder: Path) -> str:
        """"" when the archive's files are exactly the source's commit, else what is wrong."""
        record = DependencyTable.source_record(source)
        git = shutil.which("git")
        if not record or not git:
            return "no commit text or no git to compare with"
        try:
            SourceTarball(archive, source, record, Path(git), Log()).make_repository(folder)
        except SetupError as problem:
            return " ".join(str(problem).split())[:160]
        return ""

    def _source(self, source: PinnedSource, address: str) -> CheckRow:
        try:
            same, remark = self.git.has(address, source.commit), ""
        except UpdateError as problem:
            return CheckRow("failed", source.name, source.commit, address, "", self.today, self._short(problem, address))
        return CheckRow("same" if same else "DIFFERENT", source.name, source.commit, address, site_of(address),
                        self.today, remark)

    @staticmethod
    def _short(problem: Exception, address: str) -> str:
        return " ".join(str(problem).replace(f"{address}: ", "").split())[:160]


class ProgramMove:
    """The "move" command: one program at a new version."""

    def __init__(self, downloads: DownloadList, web: Web) -> None:
        self.downloads = downloads
        self.web = web

    def new_data(self, name: str, version: str, values: Dict[str, str]) -> dict:
        """The whole list with that program's new entry. Raises UpdateError when anything doesn't add up."""
        data = copy.deepcopy(self.downloads.data)
        if name not in data["programs"]:
            raise UpdateError(f"There is no program called {name}. Known: {', '.join(data['programs'])}")
        entry = data["programs"][name]
        old_values = entry.get("values", {})
        if set(values) != set(old_values):
            raise UpdateError(f"{name} needs these words with their new values: "
                              + (" ".join(f"{word}=... (now {value})" for word, value in old_values.items()) or "none"))
        entry["version"] = version
        if values:
            entry["values"] = values
        for file_entry in entry["files"].values():
            file_entry.pop("not_at", None)
        release = Dependency(name, entry)
        makers_list = self.web.text(release.checksum_list()) if release.checksum_list() else ""
        for system in release.systems:
            self._move_file(release, system, entry["files"][system], makers_list)
        return data

    @staticmethod
    def _mirrors(old_places: List[str], first_place: str) -> List[str]:
        """The mirrors of PyPI's files at the new address: they keep its path from /packages/ on."""
        path = first_place[first_place.index("/packages/"):]
        return [place[:place.index("/packages/")] + path for place in old_places if "/packages/" in place]

    def _move_file(self, release: Dependency, system: str, file_entry: dict, makers_list: str) -> None:
        file_name = release.file(system).name
        if "places" in file_entry:   # a folder named after the content (PyPI): the maker's list says the new one
            found = re.search(r'https://[^\s"\']+/' + re.escape(file_name) + r'(?=["\'\s])', makers_list)
            if not found:
                raise UpdateError(f"{release.name}'s own list has no {file_name}")
            first_place = found.group(0)[:-len(file_name)] + "{name}"
            file_entry["places"] = [first_place, *self._mirrors(file_entry["places"][1:], first_place)]
        addresses = release.file(system).addresses
        if not addresses:
            raise UpdateError(f"{release.name} has no places to download from")
        first: Optional[Received] = None
        missing = []
        for address in addresses:
            print(f"downloading {address}", flush=True)
            try:
                got = self.web.receive(address)
            except NotThere:
                if first is None:   # the maker's own place always comes first
                    raise
                missing.append(site_of(address))
                print(f"  {site_of(address)} doesn't have it; it is left out for this file")
                continue
            if first is None:
                first = got
            elif (got.sha256, got.size) != (first.sha256, first.size):
                raise UpdateError(f"{file_name} from {site_of(address)} isn't the same file as the one from "
                                  f"{site_of(addresses[0])}")
        assert first
        if makers_list and first.sha256 not in makers_list.lower():
            raise UpdateError(f"{file_name}: its SHA-256 ({first.sha256}) isn't in {release.checksum_list()}")
        file_entry["size"], file_entry["sha256"] = first.size, first.sha256
        if missing:
            file_entry["not_at"] = missing


class SourceMove:
    """The "move-source" command: one source at a new commit. Its release archives are of the old commit, so they are
    taken off the list; add the new ones by hand and run "check"."""

    def __init__(self, downloads: DownloadList, git: GitPlaces) -> None:
        self.downloads = downloads
        self.git = git

    def new_data(self, name: str, commit: str, version: str = "") -> dict:
        data = copy.deepcopy(self.downloads.data)
        if name not in data["sources"]:
            raise UpdateError(f"There is no source called {name}. Known: {', '.join(data['sources'])} "
                              "(the SDK's submodules move with rexglue-sdk)")
        if not re.fullmatch(r"[0-9a-f]{40}", commit):
            raise UpdateError("The commit has to be its full id, 40 characters; a branch or tag can be moved.")
        entry = data["sources"][name]
        if entry["commit"] != commit:
            entry.pop("archives", None)
        entry["commit"] = commit
        if version:
            entry["version"] = version
        for address in entry["places"]:
            if not self.git.has(address, commit):
                raise UpdateError(f"{address} doesn't have {commit}")
        if name == "rexglue-sdk":
            data["sdk_parts"] = self._parts(data["sdk_parts"], entry["places"][0], commit)
        return data

    def _parts(self, old: dict, address: str, commit: str) -> dict:
        parts = {}
        for name, (first_place, part_commit) in sorted(self.git.submodules(address, commit).items()):
            others = [place for place in old.get(name, {}).get("places", []) if place != first_place]
            places = [place for place in others if self._has(place, part_commit)]
            parts[name] = {"commit": part_commit, "places": [first_place, *places]}
            if old.get(name, {}).get("commit") == part_commit and old[name].get("archives"):
                parts[name]["archives"] = old[name]["archives"]
        return parts

    def _has(self, address: str, commit: str) -> bool:
        try:
            return self.git.has(address, commit)
        except UpdateError:
            return False


class DownloadsPage:
    """docs/DOWNLOADS.md: the list for people to read. And setup.bat's part of it, which cmd can't read from JSON."""

    def __init__(self, downloads: DownloadList, record: CheckRecord) -> None:
        self.downloads = downloads
        self.record = record

    def markdown(self) -> str:
        table = self.downloads.table
        lines = ["# What the setup tool downloads, and from where", "",
                 "**Downloading something yourself:** take the file from any link below, put it into the `input` folder "
                 "and build. It is found by its content, so its name doesn't matter, and it is checked like every other "
                 "download. For a source, take the link in the last column: the green \"Code\" button's zip is of the "
                 "newest version, which isn't the one the build uses.", "",
                 "Written by `python3 tools/update_dependency.py page` from "
                 "`COD_3_WAW_Setup-tool/data/dependencies.json`; change that, not this page.", "",
                 "- Every file is pinned to one version by its SHA-256, every source by its git commit. Whatever comes "
                 "from a place is compared before it is opened. Anything else is thrown away, and the next place is "
                 "asked. There is no way to skip that.",
                 "- Some sources can also come from a release archive that another project keeps, listed as "
                 "\"(archive)\". It is used only when its files give exactly the pinned commit.",
                 "- So a place can be gone or taken over without harm: at worst the download fails.",
                 "- Nothing follows \"latest\" or a branch. A new version comes in only by our own change of the list "
                 "(`tools/update_dependency.py move`), after the games were built and tested with it.",
                 "- The macOS files are listed for later. Nothing uses them and nobody has tested them.", "",
                 "## Who runs the places", "", "| Place | Run by | Why it is on the list |", "|---|---|---|"]
        lines += [f"| {host} | {site['run_by']} | {site['reason']} |" for host, site in table.data["sites"].items()]
        lines += ["", "## Programs", "",
                  "\"Compared\" is the day the file was last downloaded from that place and found to be the same.", "",
                  "| Program | Licence | System | File and size | Places (compared) |", "|---|---|---|---|---|"]
        for program in table.programs.values():
            for system in program.systems:
                file = program.file(system)
                lines.append(f"| {program.name} {program.version} | {program.licence} | {system} | {file.name}, "
                             f"{file.size_text()} | {self._places(file.sha256, file.addresses)} |")
        for file in PinnedCrates(self.downloads.table_file.parent, self.downloads.lock_file).files():
            lines.append(f"| Rust library {file.name[:-len('.crate')]} | see its page on crates.io | any | {file.name}, "
                         f"{file.size_text()} | {self._places(file.sha256, file.addresses)} |")
        lines += ["", "## Sources, fetched with git", "", "| Source | Commit | Places (compared) | Zip for the input folder |", "|---|---|---|---|"]
        lines += [f"| {source.name} | `{source.commit}` | {self._source_places(source)} | "
                  f"[zip]({source.zip_address()}) |"
                  for source in self.downloads.sources()]
        notes = [f"- {program.name}: {program.note}" for program in table.programs.values() if program.note]
        lines += ["", "## Notes", "", *notes,
                  "- Linux packages (GTK, Vulkan and so on) come from the distribution's own package manager, which "
                  "checks their signatures; their versions are the distribution's."]
        return "\n".join(lines) + "\n"

    def _source_places(self, source: PinnedSource) -> str:
        """The git servers, then the release archives."""
        archives = [f"{self._places(file.sha256, file.addresses)} (archive)" for file in source.archives]
        return "<br>".join([self._places(source.commit, source.addresses), *archives])

    def _places(self, expected: str, addresses: Tuple[str, ...]) -> str:
        if not addresses:
            return "none yet"
        return "<br>".join(f"[{site_of(address)}]({address}) ("
                           + (self.record.rows[expected, address].day if self.record.passed(expected, address)
                              else "not compared") + ")" for address in addresses)

    def python_for_windows(self) -> str:
        """One word and one value to a line, for setup.bat."""
        python = self.downloads.table.programs["python"]
        file = python.file("windows x86_64")
        return "\n".join(["# Written by tools/update_dependency.py from dependencies.json, for setup.bat.",
                          f"version {python.version}", f"file {file.name}", f"sha256 {file.sha256}",
                          *(f"from {address}" for address in file.addresses)]) + "\n"


class Commands:
    """What the command line asks for."""

    def __init__(self, root: Path) -> None:
        data = root / "COD_3_WAW_Setup-tool" / "data"
        self.downloads = DownloadList(data / dependency_table.TABLE_FILE.name, root / "engine" / "Cargo.lock")
        self.record = CheckRecord(data / "download_checks.tsv")
        self.page_file = root / "docs" / "DOWNLOADS.md"
        self.python_file = data / "python-for-windows.txt"
        self.commits = CommitRecords(data / dependency_table.COMMITS_FILE.name, GitPlaces())
        self.checker = PlaceChecker(self.downloads, self.record, Web(), GitPlaces())

    def list(self) -> int:
        for program in self.downloads.table.programs.values():
            words = self.downloads.data["programs"][program.name].get("values", {})
            print(f"{program.name} {program.version}" + "".join(f"  {word}={value}" for word, value in words.items()))
        for name, source in self.downloads.data["sources"].items():
            print(f"{name} {source['version']}  commit {source['commit']}")
        return 0

    def check(self, only: List[str]) -> int:
        self.commits.renew(self.downloads.sources())
        rows = self.checker.run(only)
        self.record.write(self.downloads.everything())
        self.page()
        bad = [row for row in rows if row.verdict != "same"]
        print(f"{len(rows) - len(bad)} of {len(rows)} places hand out the right file.")
        return 1 if bad or not rows else 0

    def move(self, name: str, version: str, words: List[str]) -> int:
        values = dict(word.split("=", 1) for word in words)
        self.downloads.write(ProgramMove(self.downloads, self.checker.web).new_data(name, version, values))
        return self._after_a_move(name, self.downloads.table.programs[name].note)

    def move_source(self, name: str, commit: str, version: str = "") -> int:
        self.downloads.write(SourceMove(self.downloads, self.checker.git).new_data(name, commit, version))
        return self._after_a_move(name, "")

    def _after_a_move(self, name: str, note: str) -> int:
        result = self.check([name, *self.downloads.table.sdk_parts] if name == "rexglue-sdk" else [name])
        print(f"{name} is written down. Now build and test the games with it before anyone else gets it."
              + (f"\n{note}" if note else ""))
        return result

    def page(self) -> int:
        page = DownloadsPage(self.downloads, self.record)
        self.page_file.write_bytes(page.markdown().encode("utf-8"))
        self.python_file.write_bytes(page.python_for_windows().encode("utf-8"))
        return 0


def main(arguments: List[str]) -> int:
    commands = Commands(ROOT)
    name, rest = (arguments[0], arguments[1:]) if arguments else ("", [])
    try:
        if name == "list" and not rest:
            return commands.list()
        if name == "check":
            return commands.check(rest)
        if name == "move" and len(rest) >= 2 and all("=" in word for word in rest[2:]):
            return commands.move(rest[0], rest[1], rest[2:])
        if name == "move-source" and len(rest) in (2, 3):
            return commands.move_source(*rest)
        if name == "page" and not rest:
            return commands.page()
    except (UpdateError, SetupError) as problem:
        print(f"Nothing was changed: {problem}", file=sys.stderr)
        return 1
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))

"""The list of everything the tool downloads (data/dependencies.json) and the fallback from one place to the next:
[alt-downloads-1222] 2026-12-22, owner: "need multiple github links and at least one or more non-github link", "Cannot
be hijacked or faked", "make sure we are picking a specific version".

    python -m unittest discover -s COD_3_WAW_Setup-tool/tests
"""
from __future__ import annotations

import hashlib
import io
import json
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import threading
import unittest
import email.message
import struct
import tracemalloc
import urllib.error
import urllib.request
import urllib.response
import zipfile
from pathlib import Path
from unittest import mock

TOOL = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOL))

from c3w import common, rippers  # noqa: E402
from c3w.common import Install, Log, NotApproved, SetupError  # noqa: E402
from c3w.dependency_table import TABLE_FILE, DependencyTable, ThisSystem  # noqa: E402
from c3w.pinned_capstone import PinnedCapstone  # noqa: E402
from c3w.pinned_crates import PinnedCrates  # noqa: E402
from c3w.pinned_download import PinnedDownloader  # noqa: E402
from c3w.pinned_files import PinnedFile, PinnedSource, SourceRecord, site_of  # noqa: E402
from c3w.pinned_rust import LINUX, WINDOWS, PinnedRust  # noqa: E402
from c3w.pinned_sources import SourceFetcher  # noqa: E402
from c3w.ripper_downloads import RipperDownload  # noqa: E402
from c3w.user_downloads import UserDownloads  # noqa: E402


class FakeWeb:
    """The internet for a test: {address: the bytes it hands out, or the error it gives}."""

    def __init__(self, answers: dict) -> None:
        self.answers = answers
        self.asked = []

    def open(self, request, timeout=None):
        address = request.full_url
        self.asked.append(address)
        answer = self.answers.get(address, urllib.error.URLError("no such host"))
        if isinstance(answer, Exception):
            raise answer
        return answer if hasattr(answer, "read") else self.reply(answer, address)

    @staticmethod
    def reply(data: bytes, address: str, length=None):
        reply = io.BytesIO(data)
        reply.headers = {} if length == "unknown" else {"Content-Length": str(len(data) if length is None else length)}
        reply.geturl = lambda: address
        return reply


class Downloading(unittest.TestCase):
    """A folder, a fake internet, and approval for everything."""

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.warnings = []
        self.log = Log(sinks=[])
        self.log.warn = self.warnings.append
        self.downloader = PinnedDownloader(self.log, threading.Event())
        self.approval = Install("alternate-links-test", "a tool", "", "", "")
        common.APPROVAL._approved.add(self.approval.key)
        self.addCleanup(common.APPROVAL._approved.discard, self.approval.key)

    def use_web(self, answers: dict) -> FakeWeb:
        web = FakeWeb(answers)
        patch = mock.patch.object(common.HttpsOnlyRedirects, "open", web.open)
        patch.start()
        self.addCleanup(patch.stop)
        return web


class FallbackTests(Downloading):
    GOOD = b"the one right file"
    FIRST, SECOND, THIRD = ("https://github.com/maker/tool.zip", "https://github.com/copy/tool.zip",
                            "https://downloads.sourceforge.net/tool.zip")

    def file(self) -> PinnedFile:
        return PinnedFile("tool.zip", len(self.GOOD), hashlib.sha256(self.GOOD).hexdigest(),
                          (self.FIRST, self.SECOND, self.THIRD))

    def fetch(self, answers: dict):
        self.web = self.use_web(answers)
        return self.downloader.fetch(self.file(), self.folder, self.approval)

    def assert_only_the_file_is_there(self, archive: Path):
        self.assertEqual(archive.read_bytes(), self.GOOD)
        self.assertEqual([path.name for path in self.folder.iterdir()], ["tool.zip"])

    def test_the_first_place_is_enough_when_it_works(self):
        self.assert_only_the_file_is_there(self.fetch({self.FIRST: self.GOOD, self.SECOND: self.GOOD}))
        self.assertEqual(self.web.asked, [self.FIRST])

    def test_a_place_that_is_gone_or_blocked(self):
        gone = urllib.error.HTTPError(self.SECOND, 404, "Not Found", {}, None)
        self.assert_only_the_file_is_there(self.fetch({self.SECOND: gone, self.THIRD: self.GOOD}))
        self.assertEqual(self.web.asked, [self.FIRST, self.SECOND, self.THIRD])
        self.assertEqual(len(self.warnings), 2)

    def test_a_faked_file_of_the_same_size_is_never_used(self):
        faked = self.GOOD.replace(b"right", b"wrong")
        self.assert_only_the_file_is_there(self.fetch({self.FIRST: faked, self.SECOND: self.GOOD}))
        self.assertIn("trying github.com", self.warnings[0])

    def test_faked_everywhere_is_an_error_and_leaves_nothing(self):
        with self.assertRaisesRegex(SetupError, "tool.zip couldn't be downloaded"):
            self.fetch(dict.fromkeys((self.FIRST, self.SECOND, self.THIRD), b"something else   "))
        self.assertEqual(list(self.folder.iterdir()), [])

    def test_a_download_that_is_cut_off(self):
        half = FakeWeb.reply(self.GOOD[:5], self.FIRST, len(self.GOOD))
        self.assert_only_the_file_is_there(self.fetch({self.FIRST: half, self.SECOND: self.GOOD}))

    def test_a_download_that_never_ends_is_stopped(self):
        class Endless(io.RawIOBase):
            headers: dict = {}
            given = 0

            def geturl(self):
                return FallbackTests.FIRST

            def read(self, size=-1):
                Endless.given += size
                return b"x" * size
        self.assert_only_the_file_is_there(self.fetch({self.FIRST: Endless(), self.SECOND: self.GOOD}))
        self.assertLess(Endless.given, 10 << 20)

    def test_a_redirect_over_plain_http_is_refused_before_it_is_asked(self):
        """Also one that would end on https again."""
        asked = []

        class Secure(urllib.request.BaseHandler):
            def https_open(self, request):
                asked.append(request.full_url)
                headers = email.message.Message()
                headers["Location"] = "http://plain.invalid/step"
                reply = urllib.response.addinfourl(io.BytesIO(), headers, request.full_url, 302)
                reply.msg = "Found"
                return reply

        class Plain(urllib.request.BaseHandler):
            def http_open(self, request):
                asked.append(request.full_url)
                raise urllib.error.URLError("the plain step was asked")

        with mock.patch.object(urllib.request, "HTTPSHandler", Secure), \
                mock.patch.object(urllib.request, "HTTPHandler", Plain), self.assertRaises(SetupError) as error:
            common.download(self.FIRST, self.folder / "tool.zip", self.log, threading.Event(), approval=self.approval)
        self.assertEqual(asked, [self.FIRST])
        self.assertIn("without https", str(error.exception))

    def test_a_no_from_the_user_ends_it(self):
        common.APPROVAL._approved.discard(self.approval.key)
        with mock.patch.object(common.APPROVAL, "ask", lambda items: False), self.assertRaises(NotApproved):
            self.fetch({self.FIRST: self.GOOD})
        self.assertEqual(self.web.asked, [])

    def test_a_changed_file_on_disk_is_downloaded_again(self):
        (self.folder / "tool.zip").write_bytes(b"changed by somebody")
        self.assert_only_the_file_is_there(self.fetch({self.FIRST: self.GOOD}))


class OwnDownloadTests(Downloading):
    """What the user puts into the input folder (owner, 2026-12-22: "Allow for the user to supply the github zip
    downloads themselves within input in their setup-tool folder")."""

    GOOD = b"the one right file"

    def setUp(self):
        super().setUp()
        self.input = self.folder / "input"
        (self.input / "my downloads").mkdir(parents=True)
        self.downloads = self.folder / "downloads"
        self.downloader.own_downloads = UserDownloads(self.input)
        common.APPROVAL._approved.discard(self.approval.key)   # nothing is downloaded, so nothing is asked
        self.file = PinnedFile("tool.zip", len(self.GOOD), hashlib.sha256(self.GOOD).hexdigest(),
                               ("https://github.com/maker/tool.zip",))

    def test_the_users_file_is_used_without_the_internet(self):
        web = self.use_web({})
        own = self.input / "my downloads" / "tool (1).zip"
        own.write_bytes(self.GOOD)
        got = self.downloader.fetch(self.file, self.downloads, self.approval)
        self.assertEqual((got.name, got.read_bytes()), ("tool.zip", self.GOOD))
        self.assertEqual(web.asked, [])
        self.assertTrue(own.is_file())   # the user's files are only read

    def test_another_version_is_said_and_not_used(self):
        common.APPROVAL._approved.add(self.approval.key)
        web = self.use_web({self.file.addresses[0]: self.GOOD})
        (self.input / "tool.zip").write_bytes(self.GOOD.replace(b"right", b"wrong"))
        got = self.downloader.fetch(self.file, self.downloads, self.approval)
        self.assertEqual(got.read_bytes(), self.GOOD)
        self.assertEqual(web.asked, list(self.file.addresses))
        self.assertIn("isn't the file the build needs", self.warnings[0])

    def test_when_nothing_answers_it_says_what_to_download(self):
        common.APPROVAL._approved.add(self.approval.key)
        self.use_web({})
        with self.assertRaises(SetupError) as error:
            self.downloader.fetch(self.file, self.downloads, self.approval)
        self.assertIn(str(self.input), str(error.exception))
        self.assertIn(self.file.addresses[0], str(error.exception))


class SourceFromFiles(Downloading):
    """A made-up source with one commit, and a fetcher that knows that commit's text."""

    def setUp(self):
        super().setUp()
        self.input = self.folder / "input"
        self.input.mkdir()
        self.project = self.folder / "project"
        self.project.mkdir()
        self.git("init", "-q")
        (self.project / ".gitattributes").write_bytes(b"*.vcxproj text eol=crlf\n")
        (self.project / "ä b.txt").write_bytes(b"text\n")
        (self.project / "run.sh").write_bytes(b"#!/bin/sh\n")
        (self.project / "windows.vcxproj").write_bytes(b"one\r\ntwo\r\n")
        self.git("add", ".")
        self.git("update-index", "--chmod=+x", "run.sh")
        self.git("update-index", "--add", "--cacheinfo", f"160000,{'1' * 40},other")
        self.git("commit", "-q", "-m", "first")
        self.commit = self.git("rev-parse", "HEAD").decode().strip()
        self.source = PinnedSource("project", self.commit, ("https://github.com/maker/project.git",))
        record = SourceRecord(self.git("cat-file", "commit", "HEAD"), {"other": "1" * 40})
        patch = mock.patch.object(DependencyTable, "source_record", staticmethod(lambda source: record))
        patch.start()
        self.addCleanup(patch.stop)
        self.fetcher = SourceFetcher(self.folder / "tools", Path(shutil.which("git")),
                                               common.Runner(self.log, threading.Event()), self.log,
                                               settings=["-c", "protocol.file.allow=always"])
        self.fetcher.own_downloads = UserDownloads(self.input)

    def git(self, *arguments: str) -> bytes:
        names = ["-c", "user.name=t", "-c", "user.email=t@example.invalid", "-c", "core.autocrlf=false"]
        return subprocess.run(["git", *names, *arguments], cwd=self.project, check=True, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE).stdout

    def fetch(self) -> Path:
        folder = self.folder / "checkout"
        folder.mkdir()
        subprocess.run(["git", "init", "-q", str(folder)], check=True)
        self.fetcher.fetch(self.source, folder)
        return folder

    def files_of(self, folder: Path) -> bytes:
        return subprocess.run(["git", "-C", str(folder), "ls-tree", "-r", self.commit], check=True,
                              stdout=subprocess.PIPE).stdout


@unittest.skipUnless(shutil.which("git"), "git is not installed")
class SourceZipTests(SourceFromFiles):
    """GitHub's zip of a source: only the pinned commit's files are taken."""

    def zip_as_github_makes_it(self) -> Path:
        path = self.input / "project-main (2).zip"
        self.git("archive", "--format=zip", f"--prefix=project-{self.commit}/", "-o", str(path), "HEAD")
        return path

    def test_the_right_zip_gives_exactly_the_commit(self):
        self.zip_as_github_makes_it()
        folder = self.fetch()
        self.assertEqual(self.files_of(folder), self.git("ls-tree", "-r", "HEAD"))   # names, modes, contents, parts

    def test_a_zip_with_one_changed_file_is_refused(self):
        """Its comment still names the right commit; only the content gives it away."""
        path = self.zip_as_github_makes_it()
        with zipfile.ZipFile(path) as archive:
            comment, files = archive.comment, {entry: archive.read(entry) for entry in archive.infolist()}
        with zipfile.ZipFile(path, "w") as archive:
            for entry, content in files.items():
                archive.writestr(entry, content.replace(b"/bin/sh", b"/bin/zz"))
            archive.comment = comment
        self.assertIsNone(self.fetcher.own_address(self.source))
        self.assertIn("its files differ", self.warnings[-1])
        self.assertEqual(list((self.folder / "tools" / "own-sources").iterdir()), [])

    def test_a_zip_of_the_newest_version_is_said_and_not_used(self):
        path = self.zip_as_github_makes_it()
        path.write_bytes(path.read_bytes()[:-40] + b"0" * 40)
        self.assertIsNone(self.fetcher.own_address(self.source))
        self.assertIn(f"/archive/{self.commit}.zip", self.warnings[-1])

    def test_a_zip_that_claims_small_sizes_cant_fill_the_memory(self):
        path = self.input / "project-main.zip"
        with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as archive:
            archive.writestr(f"project-{self.commit}/big", bytes(128 << 20))
            archive.comment = self.commit.encode()
        data = bytearray(path.read_bytes())
        for signature, offset in ((b"PK\3\4", 22), (b"PK\1\2", 24)):   # the file's size, in both places it is named
            struct.pack_into("<I", data, data.index(signature) + offset, 10)
        path.write_bytes(data)
        tracemalloc.start()
        self.addCleanup(tracemalloc.stop)
        self.assertIsNone(self.fetcher.own_address(self.source))
        self.assertLess(tracemalloc.get_traced_memory()[1], 32 << 20)
        self.assertIn("can't be read", self.warnings[-1])

    def test_a_damaged_zip_is_refused(self):
        (self.input / "project-main.zip").write_bytes(b"PK\3\4" + b"x" * 100 + self.commit.encode())
        self.assertIsNone(self.fetcher.own_address(self.source))
        self.assertIn("can't be read", self.warnings[-1])


@unittest.skipUnless(shutil.which("git"), "git is not installed")
class SourceArchiveTests(SourceFromFiles):
    """A release archive as a source's further place, for when no git server has the commit."""

    ADDRESS = "https://example.org/archives/project-1.0.tar.gz"

    def setUp(self):
        super().setUp()
        self.gone = (self.folder / "no such project").as_uri()

    def release_archive(self, change: bytes = b"") -> PinnedFile:
        """The archive where the download would put it, so that nothing has to come from the internet."""
        if change:
            (self.project / "ä b.txt").write_bytes(change)
            self.git("add", ".")
            self.git("commit", "-q", "-m", "another")
        folder = self.folder / "tools" / "source-archives" / f"project-{self.commit[:12]}"
        folder.mkdir(parents=True)
        path = folder / "project-1.0.tar.gz"
        self.git("archive", "--format=tar.gz", "--prefix=project-1.0/", "-o", str(path), "HEAD")
        content = path.read_bytes()
        return PinnedFile(path.name, len(content), hashlib.sha256(content).hexdigest(), (self.ADDRESS,))

    def test_the_archive_is_used_when_no_git_place_has_the_commit(self):
        self.source = PinnedSource("project", self.commit, (self.gone,), (self.release_archive(),))
        folder = self.fetch()
        self.assertEqual(self.files_of(folder), self.git("ls-tree", "-r", "HEAD"))
        self.assertIn(f"didn't come from {self.gone}", self.warnings[0])

    def test_an_archive_with_other_files_is_refused_even_with_the_right_checksum(self):
        archive = self.release_archive(change=b"changed")
        self.source = PinnedSource("project", self.commit, (self.gone,), (archive,))
        with self.assertRaisesRegex(SetupError, "couldn't be fetched"):
            self.fetch()
        self.assertTrue(any("its files differ" in warning for warning in self.warnings), self.warnings)

    def test_a_damaged_archive_is_refused(self):
        folder = self.folder / "tools" / "source-archives" / f"project-{self.commit[:12]}"
        folder.mkdir(parents=True)
        (folder / "project-1.0.tar.gz").write_bytes(b"not an archive")
        broken = PinnedFile("project-1.0.tar.gz", 14, hashlib.sha256(b"not an archive").hexdigest(), (self.ADDRESS,))
        self.source = PinnedSource("project", self.commit, (self.gone,), (broken,))
        with self.assertRaisesRegex(SetupError, "couldn't be fetched"):
            self.fetch()
        self.assertTrue(any("can't be read" in warning for warning in self.warnings), self.warnings)

    def test_the_places_are_counted_on_from_the_git_ones(self):
        archive = self.release_archive()
        source = PinnedSource("project", self.commit, ("https://github.com/maker/project.git",), (archive,))
        self.assertEqual(self.fetcher.next_place(source, 0).address, "https://github.com/maker/project.git")
        place = self.fetcher.next_place(source, 1)
        self.assertEqual((place.number, place.shown), (1, self.ADDRESS))
        self.assertTrue(place.address.startswith("file://"))
        self.assertIsNone(self.fetcher.next_place(source, 2))
        self.assertEqual(source.sites_text(), "github.com, or example.org if that fails")


class TableTests(unittest.TestCase):
    """The rules for data/dependencies.json."""
    MOVING = re.compile(r"latest|(?<!/pool)/(?:master|main|trunk|head|continuous|nightly|current)(?:/|$)", re.I)

    def setUp(self):
        self.table = DependencyTable.of_this_tool()
        self.files = [(program, system, program.file(system)) for program in self.table.programs.values()
                      for system in program.systems]

    def test_every_file_is_pinned(self):
        for program, system, file in self.files:
            with self.subTest(program=program.name, system=system):
                self.assertRegex(file.sha256, r"^[0-9a-f]{64}$")
                self.assertGreater(file.size, 0)
                self.assertRegex(program.version, r"\d")
                self.assertNotIn("{", file.name + "".join(file.addresses) + program.folder(system)
                                 + program.what(system) + program.checksum_list())
                self.assertRegex(file.name, r"^[\w.+-]+$")   # also a file name on every system
                self.assertNotRegex(program.folder(system), r"\.\./|^/")
                self.assertTrue(file.addresses, program.name)

    def test_no_place_moves_and_every_site_is_explained(self):
        sources = [*self.table.sources.values(), *self.table.sdk_parts.values()]
        for source in sources:
            self.assertRegex(source.commit, r"^[0-9a-f]{40}$", source.name)
            for archive in source.archives:
                self.assertRegex(archive.sha256, r"^[0-9a-f]{64}$", source.name)
                self.assertGreater(archive.size, 0, source.name)
        addresses = [address for _, _, file in self.files for address in file.addresses]
        addresses += [address for source in sources for file in source.archives for address in file.addresses]
        addresses += [address for source in sources for address in source.addresses]
        # The rippers whose makers replace their file: the user is asked before a changed one is used.
        changing = [program.current_release for program in self.table.programs.values() if program.current_release]
        self.assertLessEqual(len(changing), 1)
        for address in addresses:
            with self.subTest(address=address):
                self.assertTrue(address.startswith("https://"))
                if address not in changing:
                    self.assertNotRegex(address, self.MOVING)
                self.assertIn(site_of(address), self.table.data["sites"])

    def test_every_place_was_downloaded_from_and_compared(self):
        rows = [line.split("\t") for line in
                (TABLE_FILE.parent / "download_checks.tsv").read_text(encoding="utf-8").splitlines()[1:]]
        passed = {(row[2], row[3]) for row in rows if row[0] == "same"}
        crates = PinnedCrates(Path("."), TOOL.parent / "engine" / "Cargo.lock").files()
        for file in [file for _, _, file in self.files] + crates:
            for address in file.addresses:
                self.assertIn((file.sha256, address), passed, "run tools/update_dependency.py check")
        for source in [*self.table.sources.values(), *self.table.sdk_parts.values()]:
            for address in source.addresses:
                self.assertIn((source.commit, address), passed, "run tools/update_dependency.py check")
            for archive in source.archives:
                self.assertIn((archive.sha256, archive.addresses[0]), passed, "run tools/update_dependency.py check")

    def test_every_sources_commit_text_is_there_and_right(self):
        """data/source_commits.json: the text's SHA-1, as git works it out, is the pinned commit id."""
        for source in [*self.table.sources.values(), *self.table.sdk_parts.values()]:
            record = self.table.source_record(source)
            text = b"commit %d\0" % len(record.commit_text) + record.commit_text
            self.assertEqual(hashlib.sha1(text).hexdigest(), source.commit, source.name)
            self.assertRegex(record.tree, r"^[0-9a-f]{40}$")
        sdk = self.table.source_record(self.table.sources["rexglue-sdk"]).submodules
        self.assertEqual(sdk, {f"thirdparty/{name}": source.commit for name, source in self.table.sdk_parts.items()})

    def test_the_code_names_no_version_or_checksum_of_its_own(self):
        """So that a new version changes the data file alone."""
        known = {file.sha256 for _, _, file in self.files} | \
                {source.commit for source in [*self.table.sources.values(), *self.table.sdk_parts.values()]}
        for path in sorted((TOOL / "c3w").glob("*.py")):
            text = path.read_text(encoding="utf-8")
            self.assertEqual([value for value in known if value in text], [], path.name)

    def test_a_damaged_table_is_said_plainly(self):
        with tempfile.TemporaryDirectory() as folder:
            damaged = Path(folder) / "dependencies.json"
            for text in ("", "{}", '{"programs": {"x": {}}}'):
                damaged.write_text(text, encoding="utf-8")
                with self.assertRaisesRegex(SetupError, "missing or damaged"):
                    DependencyTable.read(damaged)

    def test_a_system_finds_its_file(self):
        cmake = self.table.programs["cmake"]
        self.assertIn("macos", cmake.file("macos aarch64").name)   # the one for both kinds of Mac
        self.assertTrue(self.table.programs["libsodium"].has("linux aarch64"))
        with self.assertRaisesRegex(SetupError, "no innoextract for linux"):
            self.table.programs["innoextract"].file("linux x86_64")
        for platform, machine, name in (("win32", "AMD64", "windows x86_64"), ("darwin", "arm64", "macos aarch64"),
                                        ("darwin", "x86_64", "macos x86_64"), ("linux", "x86_64", "linux x86_64")):
            with mock.patch.object(sys, "platform", platform), mock.patch("platform.machine", return_value=machine), \
                    mock.patch("sysconfig.get_config_var", return_value=None):
                self.assertEqual(ThisSystem.name(), name)
                self.assertIsNotNone(PinnedCapstone().wheel())


class RipperTests(Downloading):
    """A ripper whose makers replace their file under the same address."""

    ADDRESS = "https://example.org/ripper/develop-latest/ripper.zip"

    def ripper(self):
        tested = b"the tested ripper"
        return DependencyTable({"sources": {}, "sdk_parts": {}, "programs": {"ripper": {
            "what": "a ripper", "licence": "MIT", "version": "5", "maker": "Its makers", "places": [],
            "current_release": self.ADDRESS, "files": {"any": {
                "name": "ripper.zip", "size": len(tested), "sha256": hashlib.sha256(tested).hexdigest()}}}}}
        ).programs["ripper"]

    def fetch(self, served, answer):
        """(what is in the file that is used, the questions asked)"""
        questions = []
        confirm = None if answer is None else lambda question: questions.append(question) or answer
        with mock.patch.object(common.HttpsOnlyRedirects, "open", FakeWeb({self.ADDRESS: served}).open):
            try:
                path = RipperDownload(self.downloader, confirm).fetch(self.ripper(), "linux x86_64", self.folder,
                                                                      self.approval)
                return path.read_bytes(), questions
            except SetupError as problem:
                return str(problem), questions

    def test_the_tested_file_is_taken_without_a_question(self):
        self.assertEqual(self.fetch(b"the tested ripper", True), (b"the tested ripper", []))

    def test_a_replaced_file_is_used_only_after_a_yes(self):
        used, questions = self.fetch(b"a newer ripper", True)
        self.assertEqual((used, len(questions)), (b"a newer ripper", 1))
        for part in ("Its makers", "version 5", self.ADDRESS, hashlib.sha256(b"a newer ripper").hexdigest(),
                     "isn't the one we tested", "couldn't be downloaded"):
            self.assertIn(part, questions[0])
        self.assertEqual(self.fetch(urllib.error.URLError("offline"), False), (b"a newer ripper", []))   # remembered

    def test_a_no_leaves_nothing_behind(self):
        used, questions = self.fetch(b"a newer ripper", False)
        self.assertIn("wasn't allowed", used)
        self.assertEqual([path for path in self.folder.rglob("*") if path.is_file()], [])

    def test_without_a_way_to_ask_it_is_refused(self):
        self.assertIn("couldn't be downloaded", self.fetch(b"a newer ripper", None)[0])

    def test_an_unreachable_tested_file_isnt_called_replaced(self):
        question = self.fetch(b"a newer ripper", True)[1][0]
        self.assertNotIn("replaced", question)

    def test_the_tested_file_from_the_present_address_needs_no_yes(self):
        """The tested file's own places failed, then the maker's present address handed out exactly that file."""
        answers = iter((urllib.error.URLError("offline"),))
        web = FakeWeb({})
        web.open = lambda request, timeout=None: self._first_fails(answers, request)
        questions = []
        with mock.patch.object(common.HttpsOnlyRedirects, "open", web.open):
            path = RipperDownload(self.downloader, questions.append).fetch(self.ripper(), "linux x86_64", self.folder,
                                                                          self.approval)
        self.assertEqual((path, path.read_bytes(), questions),
                         (self.folder / "ripper.zip", b"the tested ripper", []))

    def _first_fails(self, answers, request):
        answer = next(answers, None)
        if answer:
            raise answer
        return FakeWeb.reply(b"the tested ripper", request.full_url)

    def test_a_damaged_note_of_a_yes_asks_again(self):
        self.fetch(b"a newer ripper", True)
        (self.folder / "untested" / "ripper.zip.allowed").write_bytes(b"\xff\xfe")
        self.assertEqual(len(self.fetch(b"a newer ripper", True)[1]), 1)

    def test_a_yes_counts_for_that_one_file(self):
        self.fetch(b"a newer ripper", True)
        (self.folder / "untested" / "ripper.zip").write_bytes(b"changed on the disk")
        used, questions = self.fetch(b"an even newer ripper", True)
        self.assertEqual((used, len(questions)), (b"an even newer ripper", 1))


class ArchiveMaker:
    """Small archives in the shape of the real ones."""

    @staticmethod
    def tar(files: dict, mode: str) -> bytes:
        data = io.BytesIO()
        with tarfile.open(fileobj=data, mode=mode) as tar:
            for name, text in files.items():
                entry = tarfile.TarInfo(name)
                entry.size, entry.mode = len(text), 0o755
                tar.addfile(entry, io.BytesIO(text.encode()))
        return data.getvalue()


class RustTests(Downloading):
    """Rust from its parts, without rustup."""

    def rust_of_test_parts(self, system: str, files: dict) -> PinnedRust:
        """A Rust whose parts are small archives, each with an installation list as Rust's own have."""
        rust = PinnedRust(self.folder / "rust", system)
        answers, parts = {}, {}
        for part, content in files.items():
            name = part.replace(" ", "-") + ".tar.xz"
            top, component = name[:-len(".tar.xz")], part.split()[0]
            inside = {f"{top}/components": component + "\n",
                      f"{top}/{component}/manifest.in": "".join(f"file:{path}\n" for path in content),
                      **{f"{top}/{component}/{path}": text for path, text in content.items()}}
            data = ArchiveMaker.tar(inside, "w:xz")
            address = f"https://static.rust-lang.org/{name}"
            answers[address] = data
            parts[part] = PinnedFile(name, len(data), hashlib.sha256(data).hexdigest(), (address,))
        rust.release = mock.Mock(file=parts.__getitem__)
        self.web = self.use_web(answers)
        return rust

    def test_the_parts_come_together_in_one_folder(self):
        rust = self.rust_of_test_parts(LINUX, {
            f"rustc {LINUX}": {"bin/rustc": "compiler"}, f"cargo {LINUX}": {"bin/cargo": "cargo"},
            f"rust-std {LINUX}": {"lib/std.rlib": "std"}, f"rust-std {WINDOWS}": {"lib/windows/std.rlib": "std"}})
        self.assertFalse(rust.is_ready())
        rust.install(self.folder / "downloads", self.downloader, self.approval, self.log)
        self.assertTrue(rust.is_ready())
        self.assertEqual((rust.cargo.read_text(), rust.rustc.read_text()), ("cargo", "compiler"))
        self.assertEqual(rust.missing([WINDOWS]), [f"rust-std {WINDOWS}"])   # only that is fetched for the .exe
        asked = len(self.web.asked)
        rust.install(self.folder / "downloads", self.downloader, self.approval, self.log, [WINDOWS])
        self.assertEqual(len(self.web.asked), asked + 1)
        self.assertEqual(rust.missing([WINDOWS]), [])

    def test_windows_gets_the_rust_that_brings_its_own_linker(self):
        parts = PinnedRust(self.folder, WINDOWS).wanted()
        self.assertIn(f"rust-mingw {WINDOWS}", parts)
        self.assertFalse([part for part in parts if "msvc" in part])

    def test_the_real_release_has_every_part(self):
        for system in (LINUX, WINDOWS, "x86_64-apple-darwin", "aarch64-apple-darwin"):
            rust = PinnedRust(self.folder, system)
            for part in rust.wanted([WINDOWS]):
                self.assertIn(rust.release.version, rust.release.file(part).name)


class CratesTests(Downloading):
    LOCK = '''version = 4

[[package]]
name = "rip"
version = "0.1.0"
dependencies = [
 "little",
]

[[package]]
name = "little"
version = "1.2.3"
source = "registry+https://github.com/rust-lang/crates.io-index"
checksum = "%s"
'''

    def test_cargo_gets_what_the_lock_file_names(self):
        data = ArchiveMaker.tar({"little-1.2.3/Cargo.toml": "[package]", "little-1.2.3/src/lib.rs": ""}, "w:gz")
        checksum = hashlib.sha256(data).hexdigest()
        (self.folder / "Cargo.lock").write_text(self.LOCK % checksum, encoding="utf-8")
        self.use_web({"https://static.crates.io/crates/little/little-1.2.3.crate": data})
        crates = PinnedCrates(self.folder / "crates", self.folder / "Cargo.lock")
        crates.prepare(self.folder / "downloads", self.downloader, self.approval, self.log)
        unpacked = self.folder / "crates" / "little-1.2.3"
        self.assertTrue((unpacked / "src" / "lib.rs").is_file())
        self.assertEqual(json.loads((unpacked / ".cargo-checksum.json").read_text())["package"], checksum)
        self.assertIn("--offline", crates.cargo_arguments())

    def test_cargo_looks_itself_when_they_cant_be_had(self):
        self.use_web({})
        tool = self.folder / "tool"
        engine = rippers.engine_dir(tool)
        engine.mkdir(parents=True)
        (engine / "Cargo.lock").write_text(self.LOCK % ("0" * 64), encoding="utf-8")
        runner = mock.Mock(cancel=threading.Event())
        with mock.patch.object(common.APPROVAL, "require"), \
                mock.patch.dict(rippers.CHOSEN_BY_USER, clear=True):
            self.assertEqual(rippers.library_arguments(tool, self.folder / "tools", runner, self.log), [])
        self.assertIn("Letting cargo get the libraries itself", self.warnings[-1])


if __name__ == "__main__":
    unittest.main()

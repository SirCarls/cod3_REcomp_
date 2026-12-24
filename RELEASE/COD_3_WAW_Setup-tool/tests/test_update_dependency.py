"""tools/update_dependency.py: a dependency moves to a new version only when everything adds up. No internet."""
import hashlib
import importlib.util
import json
import sys
import tempfile
import unittest
from pathlib import Path

PROJECT = Path(__file__).resolve().parents[2]
SCRIPT = PROJECT / "tools" / "update_dependency.py"


def load_script():
    spec = importlib.util.spec_from_file_location("update_dependency_under_test", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module   # its dataclasses look themselves up here
    spec.loader.exec_module(module)
    return module


class MadeUpWeb:
    """Hands out what a test put at each address."""

    def __init__(self, script, content):
        self.script = script
        self.content = content

    def receive(self, address, keep_in=None):
        if address not in self.content:
            raise self.script.NotThere(f"{address}: not found")
        content = self.content[address]
        if keep_in:
            keep_in.write_bytes(content)
        return self.script.Received(hashlib.sha256(content).hexdigest(), len(content), self.script.site_of(address))

    def text(self, address):
        return self.content[address].decode()


class MadeUpGit:
    """Servers that have only the commits a test names."""

    def __init__(self, commits):
        self.commits = commits

    def has(self, address, commit):
        return commit in self.commits.get(address, ())


@unittest.skipUnless(SCRIPT.is_file(), "tools/update_dependency.py is not next to the setup tool")
class MoveTests(unittest.TestCase):
    MAKER = "https://github.com/maker/tool/releases/download/v2.0/tool-2.0.zip"
    SECOND = "https://downloads.sourceforge.net/project/tool.mirror/v2.0/tool-2.0.zip"
    LIST = "https://github.com/maker/tool/releases/download/v2.0/SHA256SUMS"
    NEW = b"the new version"

    def setUp(self):
        self.script = load_script()
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.table_file = Path(folder.name) / "dependencies.json"
        file = {"name": "tool-{version}.zip", "size": 3, "sha256": "a" * 64}
        self.table_file.write_text(json.dumps({"programs": {"tool": {
            "what": "Tool {version}", "licence": "MIT", "version": "1.0",
            "places": [self.MAKER.replace("2.0", "{version}").replace("tool-{version}.zip", "{name}"),
                       self.SECOND.replace("2.0", "{version}").replace("tool-{version}.zip", "{name}")],
            "checksum_list": self.LIST.replace("2.0", "{version}"), "files": {"any": file}}},
            "sites": {"example.org": {}, "github.com": {}}, "sources": {"project": {"version": "1", "commit": "1" * 40,
                                    "places": ["https://github.com/maker/project.git"]}}, "sdk_parts": {}}))
        self.downloads = self.script.DownloadList(self.table_file, Path(folder.name) / "Cargo.lock")
        self.sums = (hashlib.sha256(self.NEW).hexdigest() + "  tool-2.0.zip").encode()

    def move(self, content, version="2.0", values=None):
        web = MadeUpWeb(self.script, content)
        return self.script.ProgramMove(self.downloads, web).new_data("tool", version, values or {})["programs"]["tool"]

    def test_the_new_version_is_written_with_its_checksum(self):
        entry = self.move({self.MAKER: self.NEW, self.SECOND: self.NEW, self.LIST: self.sums})
        self.assertEqual(entry["version"], "2.0")
        self.assertEqual(entry["files"]["any"], {"name": "tool-{version}.zip", "size": len(self.NEW),
                                                 "sha256": hashlib.sha256(self.NEW).hexdigest()})

    def test_a_second_place_without_the_new_version_is_left_out(self):
        entry = self.move({self.MAKER: self.NEW, self.LIST: self.sums})
        self.assertEqual(entry["files"]["any"]["not_at"], ["downloads.sourceforge.net"])

    def test_what_doesnt_add_up_is_refused(self):
        for said, content in (("isn't the same file", {self.MAKER: self.NEW, self.SECOND: b"another", self.LIST: self.sums}),
                              ("isn't in", {self.MAKER: b"faked", self.SECOND: b"faked", self.LIST: self.sums}),
                              ("not found", {self.SECOND: self.NEW, self.LIST: self.sums})):
            with self.subTest(said), self.assertRaisesRegex(self.script.UpdateError, said):
                self.move(content)
        with self.assertRaisesRegex(self.script.UpdateError, "needs these words"):
            self.move({}, values={"digits": "20"})
        self.assertEqual(json.loads(self.table_file.read_text())["programs"]["tool"]["version"], "1.0")

    def test_a_moved_source_loses_the_release_archives_of_its_old_commit(self):
        archive = {"address": "https://example.org/project-1.tar.gz", "size": 1, "sha256": "b" * 64}
        self.downloads.data["sources"]["project"]["archives"] = [archive]
        old, new = "1" * 40, "2" * 40
        mover = self.script.SourceMove(self.downloads, MadeUpGit({"https://github.com/maker/project.git": [old, new]}))
        self.assertNotIn("archives", mover.new_data("project", new)["sources"]["project"])
        self.assertEqual(mover.new_data("project", old)["sources"]["project"]["archives"], [archive])

    def test_mirrors_of_python_packages_follow_the_makers_new_address(self):
        mirrors = self.script.ProgramMove._mirrors(
            ["https://mirror.example/pypi/web/packages/aa/bb/old/{name}"],
            "https://files.pythonhosted.org/packages/cc/dd/new/{name}")
        self.assertEqual(mirrors, ["https://mirror.example/pypi/web/packages/cc/dd/new/{name}"])

    def test_a_source_moves_only_to_a_full_commit_that_every_place_has(self):
        new = "2" * 40
        mover = self.script.SourceMove(self.downloads, MadeUpGit({"https://github.com/maker/project.git": [new]}))
        self.assertEqual(mover.new_data("project", new)["sources"]["project"]["commit"], new)
        for commit, said in (("main", "full id"), ("3" * 40, "doesn't have")):
            with self.subTest(commit), self.assertRaisesRegex(self.script.UpdateError, said):
                mover.new_data("project", commit)


if __name__ == "__main__":
    unittest.main()

"""Disc images and console packages as places to import from."""
from __future__ import annotations

import io
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock

from c3w.converters.errors import ConversionError
from c3w.converters.sources.archive_opener import ArchiveOpener
from c3w.converters.sources.disc_images.disc_images import DiscImages
from c3w.converters.sources.disc_images.file_pieces import FilePieces
from c3w.converters.sources.disc_images.file_view import FileView
from c3w.converters.sources.source_finder import SourceFinder
from disc_image_test_files import SECTOR, MadeUpDvd, MadeUpXboxDisc, MadeUpXboxPackage

FILES = {"default.xex": b"program", "maps/mp/mp_made_up.ff": bytes(range(256)) * 50, "main/iw_00.iwd": b"PK"}


class DiscImagesTest(unittest.TestCase):
    def _files(self, data: bytes) -> dict:
        """What the tool finds in this image: {path: bytes}."""
        image = io.BytesIO(data)
        kind = DiscImages.kind_of(image)
        self.assertIsNotNone(kind)
        return {file.path: file.pieces.read(image, 0, file.pieces.size) for file in kind.files(image)}

    def test_xbox_discs_old_and_new(self) -> None:
        for partition in (0, 0x2080000):
            with self.subTest(partition=partition):
                self.assertEqual(self._files(MadeUpXboxDisc(FILES, partition).data), FILES)

    def test_a_dvd_has_names_in_capitals_or_long_ones(self) -> None:
        plain = self._files(MadeUpDvd(FILES).data)
        self.assertEqual({path.lower(): data for path, data in plain.items()}, FILES)
        self.assertIn("DEFAULT.XEX", plain)
        self.assertEqual(self._files(MadeUpDvd(FILES, long_names=True).data), FILES)

    def test_a_dvd_file_in_pieces_and_a_folder_over_several_sectors(self) -> None:
        many = {f"folder/file{number:03}.dat": bytes([number]) * 3 for number in range(120)}
        many["big.dat"] = bytes(range(251)) * 40
        self.assertEqual(self._files(MadeUpDvd(many, long_names=True, piece=2 * SECTOR).data), many)

    def test_packages_of_the_xbox_360(self) -> None:
        for magic in (b"LIVE", b"PIRS", b"CON "):
            for scattered in (False, True):
                with self.subTest(magic=magic, scattered=scattered):
                    self.assertEqual(self._files(MadeUpXboxPackage(FILES, scattered, magic).data), FILES)

    def test_other_files_are_no_disc_images(self) -> None:
        for data in (b"", b"LIV", bytes(100_000), b"IWffu100" + bytes(60_000)):
            self.assertIsNone(DiscImages.kind_of(io.BytesIO(data)))

    def test_a_damaged_image_is_refused_with_words(self) -> None:
        package = MadeUpXboxPackage(FILES).data
        disc = MadeUpXboxDisc(FILES).data
        dvd = MadeUpDvd(FILES).data
        for data in (package[:0x9800], package[:0xA000], dvd[:17 * SECTOR]):
            with self.subTest(size=len(data)), self.assertRaises(ConversionError):
                self._files(data)
        with self.assertRaises(ConversionError):
            self._files(disc[:-2 * SECTOR])

    def test_a_file_of_an_image_opens_like_any_other(self) -> None:
        packed = io.BytesIO()
        with zipfile.ZipFile(packed, "w", zipfile.ZIP_DEFLATED) as archive:
            archive.writestr("images/weapon_camo_made_up.iwi", b"picture" * 1000)
        image = io.BytesIO(MadeUpXboxPackage({"main/iw_00.iwd": packed.getvalue()}, scattered=True).data)
        file, = DiscImages.kind_of(image).files(image)
        with zipfile.ZipFile(FileView(image, file.pieces)) as archive:
            self.assertEqual(archive.read("images/weapon_camo_made_up.iwi"), b"picture" * 1000)


class ArchiveInADiscTest(unittest.TestCase):
    """A game's .iwd lies in its disc image: read where it is when the image is on this computer, copied out when not."""

    def setUp(self) -> None:
        holder = tempfile.TemporaryDirectory()
        self.addCleanup(holder.cleanup)
        self.folder = Path(holder.name)
        packed = io.BytesIO()
        with zipfile.ZipFile(packed, "w", zipfile.ZIP_DEFLATED) as archive:
            archive.writestr("images/a.iwi", b"picture" * 1000)
        self.disc = MadeUpXboxPackage({"main/iw_00.iwd": packed.getvalue()}, scattered=True).data

    def read(self, name: str) -> list:
        with ArchiveOpener(lambda: None, work_in=self.folder / "work") as archives:
            finder = SourceFinder(self.folder / name, lambda path: path.endswith(".iwi"), archives=archives)
            found = [file.read() for file in finder.files()]
        self.assertEqual(finder.refused, [])
        return found

    def test_a_disc_on_this_computer_is_not_copied_out_of(self) -> None:
        (self.folder / "map pack.iso").write_bytes(self.disc)
        with mock.patch.object(ArchiveOpener, "_in_memory_or_on_disk", side_effect=AssertionError("copied")):
            self.assertEqual(self.read("map pack.iso"), [b"picture" * 1000])

    def test_a_disc_in_a_zip(self) -> None:
        with zipfile.ZipFile(self.folder / "download.zip", "w", zipfile.ZIP_DEFLATED) as archive:
            archive.writestr("map pack.iso", self.disc)
        self.assertEqual(self.read("download.zip"), [b"picture" * 1000])


class FilePiecesTest(unittest.TestCase):
    def test_reads_across_pieces_and_stops_at_the_end(self) -> None:
        image = io.BytesIO(b"0123456789abcdef")
        pieces = FilePieces([(8, 2), (10, 1), (0, 3)])
        self.assertEqual(pieces.size, 6)
        self.assertEqual(pieces.read(image, 0, 6), b"89a012")
        self.assertEqual(pieces.read(image, 2, 2), b"a0")
        self.assertEqual(pieces.read(image, 5, 100), b"2")
        self.assertEqual(pieces.read(image, 6, 1), b"")


if __name__ == "__main__":
    unittest.main()

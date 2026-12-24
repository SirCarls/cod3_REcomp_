"""Black Ops II's picture packs (.ipak): read by our own tool, because the ripper leaves out those of the updates."""
import base64
import random
import struct
import tempfile
import unittest
from pathlib import Path

from c3w.converters.errors import ConversionError, ImportEnded
from c3w.converters.pictures.packs.lzo_block import LzoBlock
from c3w.converters.pictures.packs.picture_pack import PicturePack
from c3w.converters.pictures.packs.picture_packs import PicturePacks
from c3w.converters.rippers.open_asset_tools import OpenAssetTools
from made_up_picture_pack import MadeUpPicturePack, PackedText
from test_converters_rippers import RipperCase

AS_IT_IS, PACKED, SKIPPED = PicturePack.AS_IT_IS, PicturePack.PACKED, 0xCF


class LzoBlockTest(unittest.TestCase):
    """The packed texts were made with the LZO library itself (python-lzo), the one with a middling repeat by hand and
    unpacked with that library to compare."""
    END = bytes((0x11, 0, 0))
    FAR = ("03LI6VRCc;2M!b-ATBpBHA+H8PI`4vQ&y<Hq^9HG;o|0|qN1T-Z+>iEsJ^cN001BW" + "0" * 96
           + "80b_5C8xG" + "0" * 78 + "2UAUPNlbVCl~;NjxtrlO*uU~hhGUZ}pW5dZ)")

    @staticmethod
    def noise(length: int) -> bytes:
        return bytes((i * i >> 3 ^ i * 7) & 255 for i in range(length))

    def test_short_and_near_repeats(self):
        self.assertEqual(LzoBlock.unpack(base64.b85decode(PackedText.PACKED), 250), PackedText.text())

    def test_long_and_far_repeats(self):
        noise = self.noise(40)
        text = b"start" + noise + bytes(20000) + noise + bytes(17000) + b"start" + noise
        self.assertEqual(LzoBlock.unpack(base64.b85decode(self.FAR), len(text)), text)

    def test_a_middling_repeat_behind_a_long_run(self):
        noise = self.noise(2100)
        packed = bytes((0, *bytes(8), 42)) + noise + bytes((2 << 2 | 1, 5)) + b"Z" + self.END
        start = 2100 - ((5 << 2) + 2 + 2049)
        self.assertEqual(LzoBlock.unpack(packed, 4000), noise + noise[start:start + 3] + b"Z")

    def test_nothing_but_the_end(self):
        self.assertEqual(LzoBlock.unpack(self.END, 0), b"")

    def test_what_is_not_whole_is_refused(self):
        packed = base64.b85decode(PackedText.PACKED)
        for end in range(len(packed)):
            with self.subTest(end=end), self.assertRaises(ConversionError):
                LzoBlock.unpack(packed[:end], 250)

    def test_a_block_that_grows_past_its_room_is_refused(self):
        with self.assertRaises(ConversionError):
            LzoBlock.unpack(base64.b85decode(PackedText.PACKED), 249)
        with self.assertRaises(ConversionError):      # a count that goes on for ever
            LzoBlock.unpack(bytes(1 << 20), 1 << 16)

    def test_a_repeat_from_before_the_start_is_refused(self):
        with self.assertRaises(ConversionError):
            LzoBlock.unpack(bytes((18, 65, 0x40, 9)) + self.END, 100)

    def test_random_damage_gives_only_our_own_error(self):
        chance, packed = random.Random(3), base64.b85decode(PackedText.PACKED)
        for _ in range(3000):
            damaged = bytearray(packed)
            for _ in range(chance.randrange(1, 4)):
                damaged[chance.randrange(len(damaged))] = chance.randrange(256)
            try:
                self.assertLessEqual(len(LzoBlock.unpack(bytes(damaged), 1000)), 1000)
            except ConversionError:
                pass


class PicturePackCase(unittest.TestCase):
    def setUp(self):
        place = tempfile.TemporaryDirectory()
        self.addCleanup(place.cleanup)
        self.folder = Path(place.name)

    def pack(self, data: bytes) -> PicturePack:
        path = self.folder / "mp.ipak"
        path.write_bytes(data)
        return PicturePack(path)


class PicturePackTest(PicturePackCase):
    def test_reads_what_it_has_and_knows_what_it_has_not(self):
        pack = self.pack(MadeUpPicturePack.file({"camo_gold_c": b"gold" * 50, "camo_ice_c": b"ice"}))
        self.assertEqual(pack.read("camo_gold_c"), b"gold" * 50)
        self.assertEqual(pack.read("CAMO_Ice_c"), b"ice")
        self.assertNotIn("camo_lost_c", pack)

    def test_the_number_of_a_name(self):
        """33 times the number so far, mixed with the next letter: "ab" is 33 * 97 ^ 98."""
        self.assertEqual(PicturePack.number_of("ab"), 33 * 97 ^ 98)
        self.assertEqual(PicturePack.number_of("~-gHands_C"), PicturePack.number_of("~-ghands_c"))
        self.assertLess(PicturePack.number_of("a_very_long_name" * 9), 1 << 32)

    def test_parts_as_they_are_packed_and_to_be_skipped_over_several_blocks(self):
        packed = base64.b85decode(PackedText.PACKED)
        pack = self.pack(MadeUpPicturePack.file({
            "camo": [[(AS_IT_IS, b"head"), (SKIPPED, b"never looked at"), (PACKED, packed)],
                     [(PACKED, packed), (AS_IT_IS, b"tail")]]}))
        self.assertEqual(pack.read("camo"), b"head" + PackedText.text() * 2 + b"tail")

    def test_a_block_that_belongs_somewhere_else_is_refused(self):
        data = bytearray(MadeUpPicturePack.file({"camo": [[(AS_IT_IS, b"one")], [(AS_IT_IS, b"two")]]}))
        second = data.index(b"two") - 128
        struct.pack_into("<I", data, second, 1 << 24 | 99)
        with self.assertRaises(ConversionError):
            self.pack(bytes(data)).read("camo")

    def test_other_files_are_refused(self):
        good = MadeUpPicturePack.file({"camo": b"gold"})
        console = b"IPAK" + struct.pack(">3I", 0x50000, len(good), 2) + good[16:]
        for what, data in {"empty": b"", "a console's": console, "another version": MadeUpPicturePack.file({}, 0x60000),
                           "only the head": good[:16], "cut in its list": good[:50], "text": b"KAPI" * 40}.items():
            with self.subTest(what), self.assertRaises(ConversionError):
                self.pack(data)

    def test_a_pack_cut_in_its_data_gives_what_is_whole(self):
        pack = self.pack(MadeUpPicturePack.file({"camo_a": b"first", "camo_b": b"second"})[:-100])
        self.assertEqual(pack.read("camo_a"), b"first")
        try:
            self.assertEqual(pack.read("camo_b"), b"second")
        except ConversionError:
            pass

    def test_a_list_with_a_count_that_cannot_be_right(self):
        for count in (1000, 0xFFFFFFFF):
            data = bytearray(MadeUpPicturePack.file({"camo": b"gold"}))
            struct.pack_into("<I", data, 28, count)
            with self.subTest(count), self.assertRaises(ConversionError):
                self.pack(bytes(data))

    def test_a_picture_said_to_lie_behind_the_data_is_not_there(self):
        data = bytearray(MadeUpPicturePack.file({"camo": b"gold"}))
        struct.pack_into("<I", data, 48 + 8, 1 << 30)
        self.assertNotIn("camo", self.pack(bytes(data)))

    def test_random_damage_gives_only_our_own_error(self):
        chance = random.Random(5)
        packed = base64.b85decode(PackedText.PACKED)
        good = MadeUpPicturePack.file({"camo": [[(AS_IT_IS, b"head"), (PACKED, packed)], [(PACKED, packed)]]})
        for _ in range(1500):
            damaged = bytearray(good)
            for _ in range(chance.randrange(1, 5)):
                damaged[chance.randrange(len(damaged))] = chance.randrange(256)
            try:
                pack = self.pack(bytes(damaged))
                if "camo" in pack:
                    pack.read("camo")
            except ConversionError:
                pass


class PicturePacksTest(PicturePackCase):
    def pictures(self, *names) -> dict:
        return dict(PicturePacks(self.folder).pictures(names))

    def put(self, place: str, pictures: dict) -> Path:
        MadeUpPicturePack.write(self.folder / place, pictures)
        return self.folder / place

    def test_an_update_takes_the_place_of_the_older_picture(self):
        self.put("zone/all/mp.ipak", {"camo_gold": b"old", "camo_ice": b"ice"})
        self.put("zone/all/patch_mp.ipak", {"camo_gold": b"new"})
        self.assertEqual(self.pictures("camo_gold", "camo_ice", "camo_lost"), {"camo_gold": b"new", "camo_ice": b"ice"})

    def test_a_damaged_pack_or_picture_is_looked_for_in_the_others(self):
        self.put("all/a.ipak", {"camo_gold": [[(PACKED, b"damaged")]]})
        self.put("all/b.ipak", {"camo_gold": b"gold"})
        (self.folder / "all" / "0.ipak").write_bytes(b"not a pack at all")
        (self.folder / "all" / "folder.ipak").mkdir()
        self.assertEqual(self.pictures("camo_gold"), {"camo_gold": b"gold"})

    def test_a_pack_with_its_ending_in_capitals(self):
        self.put("all/MP.IPAK", {"camo_gold": b"gold"})
        self.assertEqual(self.pictures("camo_gold"), {"camo_gold": b"gold"})

    def test_a_game_without_packs(self):
        self.assertEqual(self.pictures("camo_gold"), {})


class PicturesOfALockedGameTest(RipperCase):
    """What OpenAssetTools' part does with the packs."""

    def ripper(self) -> OpenAssetTools:
        never_started = self.program("raise SystemExit(1)")
        return OpenAssetTools(never_started, "t6", self.game, self.work, self.PLENTY)

    def test_written_under_names_that_every_system_takes(self):
        MadeUpPicturePack.write(self.game / "zone" / "all" / "patch.ipak",
                                {"~-gHands*Snow_c": b"sleeves", "../../out": b"never", "camo": b"gold"})
        ripper = self.ripper()
        written = ripper.write_loose_pictures(["~-gHands*Snow_c", "../../out", "camo_lost"])
        self.assertEqual(written, {"~-gHands*Snow_c"})
        (picture,) = [path for path in self.folder.rglob("*") if path.is_file() and path.suffix == ".iwi"]
        self.assertEqual((picture.name, picture.read_bytes()), ("~-ghands_snow_c.iwi", b"sleeves"))
        self.assertTrue(picture.is_relative_to(ripper.written))

    def test_a_full_disk_ends_it_before_anything_is_written(self):
        MadeUpPicturePack.write(self.game / "mp.ipak", {"camo": b"gold"})
        ripper = OpenAssetTools(self.program(""), "t6", self.game, self.work, 1 << 62)
        with self.assertRaises(ImportEnded):
            ripper.write_loose_pictures(["camo"])


if __name__ == "__main__":
    unittest.main()

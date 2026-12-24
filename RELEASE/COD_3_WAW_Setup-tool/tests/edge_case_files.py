"""One small good file of every kind the converters read, and ways to damage them."""
import errno
import io
import json
import os
import random
import struct
import zipfile
from typing import Dict, Iterator
from unittest import mock

from arms_test_models import TestArms
from console_file_test_files import TestConsoleFile
from converter_test_files import TestBmp, TestDds, TestGif, TestIwi, TestPixels, TestPng, TestTga, TestXpak
from disc_image_test_files import MadeUpXboxDisc, MadeUpXboxPackage, made_up_title, made_up_xex
from fast_file_test_files import TestFastFile
from model_test_files import TestCast, TestSemodel, TestXmodelExport
from valve_test_files import TestKeyValues3, TestResource, TestVpk, TestVtex, TestVtf

from c3w.converters.models.fast_files.zone_format import ZoneFormat, ZoneFormats
from c3w.converters.models.material import Material


class GoodFiles:
    SIDE = 8
    CONSOLE_GAME = made_up_title(0x4156081C)                      # World at War

    @classmethod
    def pictures(cls) -> Dict[str, bytes]:
        """Name -> file. All show the same, so their readers can be held against each other."""
        side, rgba = cls.SIDE, TestPixels.rgba(cls.SIDE, cls.SIDE)
        blocks = [TestPixels.colour_blocks(side, side, 8)]
        moving = TestGif(side, side, [(0, 0, 0), (255, 0, 0), (0, 255, 0), (0, 0, 255)])
        for colour in (1, 2, 3):
            moving.add(bytes((colour,)) * (side * side), side, side)
        files = {f"iwi_{version}_c.iwi": TestIwi.file(version, 11, side, side, blocks)
                 for version in TestIwi.HEADER_BYTES}
        files.update({
            "dds_c.dds": TestDds.four_cc(b"DXT1", side, side, blocks),
            "dds_new_c.dds": TestDds.extra_header(98, side, side, [
                (bytes((64,)) + bytes(15)) * (side * side // 16)]),
            "tga_c.tga": TestTga.file(2, 32, side, side, TestPixels.reordered(rgba, "BGRA"), True),
            "tga_runs_c.tga": TestTga.file(10, 32, side, side,
                                           TestTga.runs(TestPixels.reordered(rgba, "BGRA"), 4), True),
            "png_c.png": TestPng.of_pixels(side, side),
            "bmp_c.bmp": TestBmp.file(side, side, rgba),
            "moving_c.gif": moving.file(),
            "vtf_c.vtf": TestVtf.file(side, side, TestVtf.RGBA, [rgba]),
            "vtex_c.vtex_c": TestVtex.file(side, side, TestVtex.RGBA, [rgba], pack=True)})
        return files

    @classmethod
    def models(cls) -> Dict[str, bytes]:
        model = TestArms().model(materials=[Material("skin", {Material.COLOUR: "png_c.png"})])
        return {"hands_a.semodel": TestSemodel.file(model), "hands_b.cast": TestCast.file(model),
                "hands_c.xmodel_export": TestXmodelExport.file(model)}

    @staticmethod
    def materials() -> Dict[str, bytes]:
        """What the models wear, as OpenAssetTools writes it."""
        content = {"textures": [{"semantic": "colorMap", "image": "png_c"},
                                {"semantic": "normalMap", "image": "dds_c"}],
                   "stateBitsEntry": [0, 0, -1],
                   "stateBits": [{"alphaTest": "ge128", "blendOpRgb": "disabled", "cullFace": "none"}]}
        return {"materials/skin.json": json.dumps(content).encode()}

    @classmethod
    def archives(cls) -> Dict[str, bytes]:
        packed = io.BytesIO()
        with zipfile.ZipFile(packed, "w", zipfile.ZIP_DEFLATED) as archive:
            for name, data in cls.pictures().items():
                archive.writestr(f"images/camo_{name}", data)
        blocks = TestPixels.colour_blocks(64, 64, 16)
        return {"packed.zip": packed.getvalue(), "game.iwd": packed.getvalue(),
                "mod.xpak": TestXpak.file([("i_camo_dragon_c", "BC7_SRGB", "diffuseMap", 64, 64, 1, blocks)])}

    @classmethod
    def valve_files(cls) -> Dict[str, bytes]:
        """The archive of a made-up Counter-Strike 2 with one weapon finish, all its files in it."""
        material = {"m_vectorParams": [{"m_name": f"g_vColor{number}", "m_value": [0.25 * number, 0.5, 0.0, 0.0]}
                                       for number in range(4)],
                    "m_textureParams": [{"m_name": "g_tPattern", "m_pValue": "paints/wave.vtex"}]}
        steps = {"m_strSpecificContainerMaterial": "paints/hy_wave.vmat"}
        items = (b'"items_game" { "paint_kits" { "2" { "name" "hy_wave" "style" "2" "description_tag" "#wave" '
                 b'"composite_material_path" "paints/hy_wave.vcompmat" } } }')
        files = {"scripts/items/items_game.txt": items,
                 "resource/csgo_english.txt": b'"lang" { "Tokens" { "wave" "Wave" } }',
                 "paints/wave.vtex_c": cls.pictures()["vtex_c.vtex_c"],
                 "paints/hy_wave.vcompmat_c": TestResource.file({b"DATA": TestKeyValues3.file(steps, 4)}),
                 "paints/hy_wave.vmat_c": TestResource.file({b"DATA": TestKeyValues3.file(material)})}
        return {"pak01_dir.vpk": TestVpk.file(files)}

    @classmethod
    def game_files(cls) -> Dict[str, bytes]:
        """A level's file, and a picture archive on a disc, in a console's package and in that game's update."""
        arms = TestArms().model("viewhands_test", (Material("mc/skin", {Material.COLOUR: "~-gviewarm_c"}),))
        level = TestFastFile(ZoneFormats.of_game("Black Ops"), [bone.name for bone in arms.skeleton.bones])
        level.add_model(arms)
        packed = io.BytesIO()
        with zipfile.ZipFile(packed, "w", zipfile.ZIP_DEFLATED) as archive:
            archive.writestr("images/weapon_camo_a.iwi", TestIwi.file(6, 1, 8, 8, [TestPixels.rgba(8, 8)]))
        inside = {"main/iw_00.iwd": packed.getvalue()}
        disc = {"default.xex": made_up_xex(cls.CONSOLE_GAME), **inside}
        return {"level.ff": level.file(), "disc.iso": MadeUpXboxDisc(disc).data,
                "0123456789ABCDEF0123456789ABCDEF0123456741": MadeUpXboxPackage(inside, scattered=True).data,
                "0123456789ABCDEF0123456789ABCDEF0123456742": MadeUpXboxPackage(
                    inside, kind=MadeUpXboxPackage.UPDATE, title=cls.CONSOLE_GAME).data}

    @classmethod
    def console_files(cls) -> Dict[str, bytes]:
        """Levels of two Xbox 360 games, and the files beside them with the larger sizes of their pictures."""
        level = cls._console_level("Call of Duty 4", "weapon_camo_b")
        in_parts = cls._console_level("Modern Warfare 2", "weapon_camo_d", in_parts=("weapon_camo_d",))
        return {"console/level.ff": level.file(signed=True), "console/newer.ff": in_parts.file(),
                "console/highmip/weapon_camo_b.hi": TestConsoleFile.larger_size("weapon_camo_b"),
                "console/imagefile1.pak": bytes(in_parts.pak)}

    @staticmethod
    def _console_level(game: str, camo: str, **options) -> TestConsoleFile:
        arms = TestArms().model("viewhands_test", (Material("mc/skin", {Material.COLOUR: "viewarm_c"}),
                                                   Material("mc/gun", {Material.COLOUR: camo})))
        level = TestConsoleFile(ZoneFormats.of_game(game, ZoneFormat.XBOX_360),
                                [bone.name for bone in arms.skeleton.bones], **options)
        level.add_model(arms)
        return level

    @staticmethod
    def settings() -> Dict[str, bytes]:
        return {"png_c.camo.txt": b"name = Dragon\nscale = 2\ncrawl = 0.1 0.2\n"}


class Damage:
    """Ways a file goes bad: cut short, bytes changed, numbers in it made huge, a piece missing or there twice. The
    same seed gives the same damage, so whatever fails can be made to fail again."""
    HUGE = (0xFFFFFFFF, 0x7FFFFFFF, 0x80000000, 0, 0xFFFF, 0x00010000)

    def __init__(self, seed: int) -> None:
        self._chance = random.Random(seed)

    def of(self, data: bytes, count: int) -> Iterator[bytes]:
        ways = (self._cut, self._changed, self._changed, self._with_a_huge_number, self._with_a_huge_number,
                self._without_a_piece, self._with_a_piece_twice)
        for number in range(count):
            yield ways[number % len(ways)](data)

    def _place(self, data: bytes) -> int:
        """Half of the time near the start, where a file's sizes are."""
        return self._chance.randrange(min(len(data), 160) if self._chance.random() < 0.5 else len(data))

    def _cut(self, data: bytes) -> bytes:
        return data[:self._place(data)]

    def _changed(self, data: bytes) -> bytes:
        changed = bytearray(data)
        for _time in range(self._chance.randint(1, 6)):
            changed[self._place(data)] = self._chance.randrange(256)
        return bytes(changed)

    def _with_a_huge_number(self, data: bytes) -> bytes:
        at, number = self._place(data), self._chance.choice(self.HUGE)
        layout = self._chance.choice(("<I", ">I", "<H", ">H"))
        packed = struct.pack(layout, number & (0xFFFFFFFF if layout[1] == "I" else 0xFFFF))
        return data[:at] + packed + data[at + len(packed):]

    def _without_a_piece(self, data: bytes) -> bytes:
        at = self._place(data)
        return data[:at] + data[at + self._chance.randint(1, 64):]

    def _with_a_piece_twice(self, data: bytes) -> bytes:
        at = self._place(data)
        return data[:at] + data[max(0, at - self._chance.randint(1, 64)):]


class FailingDrive:
    """`with` it, write number `number` of the libraries fails, and all after it: the drive is full or locked."""

    def __init__(self, number: int, code: int = errno.ENOSPC) -> None:
        self.has_failed = False
        self._number, self._code, self._done, self._replace = number, code, 0, os.replace
        self._patch = mock.patch("c3w.converters.asset_library.os.replace", side_effect=self._put_there)

    def _put_there(self, source, target) -> None:
        self._done += 1
        if self._done > self._number:
            self.has_failed = True
            raise OSError(self._code, os.strerror(self._code))
        self._replace(source, target)

    def __enter__(self) -> "FailingDrive":
        self._patch.start()
        return self

    def __exit__(self, *_) -> None:
        self._patch.stop()

"""Tests for the camo converter GUI (gui_camos_pool.py, gui_camos_gloves.py) and its PoolLook/SourceFinder fixes."""
from __future__ import annotations

import shutil
import sys
import tempfile
import threading
import unittest
import zipfile
from pathlib import Path
from unittest import mock

_TOOL_ROOT = Path(__file__).resolve().parent.parent
if str(_TOOL_ROOT) not in sys.path:
    sys.path.insert(0, str(_TOOL_ROOT))

from converter_test_files import TestPng

from c3w.camos_gloves import Sources
from c3w.converters.errors import ImportEnded
from c3w.converters.pool.found_thing import FoundThing
from c3w.converters.pool.pool_contents import PlaceContents, PoolContents
from c3w.converters.pool.pool_look import PoolLook
from c3w.converters.sources.archive_opener import ArchiveOpener
from c3w.converters.sources.source_finder import SourceFinder
from c3w.converters.sources.source_list import SourceList
from c3w.converters.unsure_shelf import UnsureThing


class PoolLookAndCancelTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.game = self.root / "game"
        (self.game / "data" / "cod3").mkdir(parents=True)
        self.pack = self.root / "pack"
        self.pack.mkdir()
        (self.pack / "camo_gold.png").write_bytes(TestPng.of_pixels(4, 4, bytes((255, 200, 0, 255)) * 16))
        SourceList.in_game_folder(self.game).add([self.pack])

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def test_cancel_during_gloves_does_not_start_camos(self) -> None:
        cancel = threading.Event()
        calls = []

        def fake_gloves_look(self_conv, *_args, **_kw):
            calls.append("gloves")
            cancel.set()
            from c3w.converters.gloves.glove_converter import GloveReport
            return GloveReport("gloves")

        def fake_camos_look(self_conv, *_args, **_kw):
            calls.append("camos")
            from c3w.converters.camos.camo_converter import CamoReport
            return CamoReport("camos")

        look = PoolLook(self.game)
        with mock.patch("c3w.converters.pool.pool_look.GloveConverter.look", fake_gloves_look), \
                mock.patch("c3w.converters.pool.pool_look.CamoConverter.look", fake_camos_look):
            look.run(should_stop=cancel.is_set)
        self.assertEqual(calls, ["gloves"])
        self.assertEqual([PlaceContents.NOT_LOOKED], [p.state for p in look.contents().places])

    def test_status_callback_reports_place_and_converter(self) -> None:
        seen_status = []
        look = PoolLook(self.game)
        look.run(status=seen_status.append)
        self.assertTrue(any("pack" in s and "gloves" in s for s in seen_status), seen_status)
        self.assertTrue(any("pack" in s and "camos" in s for s in seen_status), seen_status)

    def test_stored_size_handles_non_png_and_source2_headers(self) -> None:
        from c3w.converters.pool.stored_size import StoredSize
        raw = b"\x00\x00\x00\x00\x0c\x00\x01\x00" + b"\x00" * 16
        self.assertIsNone(StoredSize.sides(raw))
        self.assertEqual(StoredSize.of(raw), len(raw))
        other = b"\x11\x22\x33\x44" + b"\x00" * 20
        self.assertIsNone(StoredSize.sides(other))
        self.assertEqual(StoredSize.of(other), len(other))

    def test_seen_things_hashes_and_sizes_console_pictures_distinctly(self) -> None:
        from types import SimpleNamespace
        from c3w.converters.camos.camo_file import CamoMap
        from c3w.converters.camos.camo_origin import CamoOrigin
        from c3w.converters.camos.camo_set import CamoSet
        from c3w.converters.errors import ConversionError
        from c3w.converters.models.fast_files.console_picture import ConsolePicture
        from c3w.converters.models.material import Material
        from c3w.converters.pictures import pixel_format
        from c3w.converters.pictures.frame_sequence import FrameSequence
        from c3w.converters.pictures.picture import Picture
        from c3w.converters.pool.seen_things import SeenThings

        def make_pic(name: str, rgba: bytes, require_normal: bool = False) -> ConsolePicture:
            cp = object.__new__(ConsolePicture)
            cp.path = f"images/{name}"
            cp.pack = "test_disc"
            cp.pack_title = "Test Disc"
            cp.picked = self.pack
            cp.known_identity = ""
            cp.known_name = ""
            cp.size = len(rgba)
            cp.read = lambda: b""
            pic = Picture(pixel_format.RGBA8, 2, 2, [rgba * 4])

            def read_frames(reader, p=pic):
                if require_normal and not reader.takes_normal_maps:
                    raise ConversionError("normal maps disabled")
                return FrameSequence.still(p)

            cp.read_frames = read_frames
            return cp

        seen = SeenThings(self.root / "pics")
        c1 = make_pic("camo_red", bytes((255, 0, 0, 255)))
        c2 = make_pic("camo_blue", bytes((0, 0, 255, 255)))
        cs1 = CamoSet(CamoOrigin(c1, "Red"))
        cs1.files[CamoMap.COLOUR] = c1
        cs2 = CamoSet(CamoOrigin(c2, "Blue"))
        cs2.files[CamoMap.COLOUR] = c2
        seen.camo(cs1, False)
        seen.camo(cs2, False)
        norm = make_pic("hands_n", bytes((128, 128, 255, 255)), require_normal=True)
        seen.arms("arms_11111111", "Hands", self.pack, SimpleNamespace(surfaces=[]),
                  [(Material.COLOUR, 10, c1), (Material.NORMAL, 10, norm)], "", False)
        self.assertEqual(len(seen.things), 3)
        self.assertNotEqual(seen.things[0].contents, seen.things[1].contents)
        self.assertEqual(seen.things[0].bytes_needed, 16)
        self.assertEqual(seen.things[1].bytes_needed, 16)
        self.assertEqual(seen.things[2].bytes_needed, 32)
        self.assertIsNotNone(seen.things[0].picture)
        self.assertTrue(seen.things[0].picture.is_file())
        self.assertIsNotNone(seen.things[2].picture)
        self.assertTrue(seen.things[2].picture.is_file())

    def test_source_finder_skips_cod3_xbox360_disc(self) -> None:
        from c3w.converters.sources.archive import Archive
        from c3w.converters.sources.disc_images.xbox_360_title import Xbox360Title

        class FakeCod3Disc(Archive):
            def _entries(self):
                self.title = Xbox360Title("415607e1", "", 0, 1, 1)
                return []

        finder = SourceFinder(self.root, lambda _p: True)
        self.assertEqual(finder._files_of(FakeCod3Disc("")), [])

    def test_tiles_in_rows_fast_matches_reference_and_fallbacks(self) -> None:
        from c3w.converters.pictures.xbox_360.tiles import Tiles

        for width, height, pitch, bb, start in (
            (64, 64, 64, 4, (0, 0)),
            (64, 32, 96, 8, (0, 0)),
            (32, 64, 64, 16, (0, 0)),
            (40, 20, 64, 4, (4, 3)),
        ):
            total_tiles = ((start[1] + height + 31) // 32) * ((pitch + 31) // 32)
            data = bytes((i * 37 + 13) & 255 for i in range(total_tiles * 32 * 32 * bb))
            # Compare against the exact reference mapping directly.
            pattern = Tiles._pattern(bb)
            tiles_across = (pitch + 31) // 32
            ref = b"".join(
                data[(((y // 32) * tiles_across + x // 32) * 1024 + pattern[y % 32][x % 32]) * bb:][:bb]
                for y in range(start[1], start[1] + height)
                for x in range(start[0], start[0] + width)
            )
            self.assertEqual(Tiles.in_rows(data, width, height, pitch, bb, start), ref)
        with self.assertRaises(ValueError):
            Tiles.in_rows(b"\x00" * 16, 32, 32, 32, 4)

    def test_pool_look_persists_cache_portably(self) -> None:
        look1 = PoolLook(self.game)
        thumb = self.game / "camo_look" / "pictures" / "1" / "1.png"
        thumb.parent.mkdir(parents=True, exist_ok=True)
        thumb.write_bytes(b"\x89PNG\r\n\x1a\n")
        thing = FoundThing(FoundThing.CAMO, "Gold", self.pack, FoundThing.NEW, "", False, 64, thumb, "abc", "camo_1")
        stamp = "stamp-1"
        look1._looked[self.pack] = look1._looked.get(self.pack) or __import__(
            "c3w.converters.pool.pool_look", fromlist=["LookedAt"]).LookedAt(
            stamp, PlaceContents(self.pack, PlaceContents.LOOKED, (thing,)), {}, frozenset(), False)
        look1._save_cache()

        look2 = PoolLook(self.game)
        self.assertIn(self.pack, look2._looked)
        loaded = look2._looked[self.pack].contents.things[0]
        self.assertEqual(loaded.name, "Gold")
        self.assertEqual(loaded.picture, thumb.resolve())
        self.assertEqual(look2._pictures_folders, 1)

        look2.clear()
        self.assertFalse((self.game / "camo_look" / "cache.json").exists())

    def test_quick_extract_dedups_and_skips_cod3_and_unpacked_zip(self) -> None:
        from c3w.converters.quick_extract import QuickExtract
        from disc_image_test_files import MadeUpXboxDisc, made_up_title, made_up_xex

        folder = self.root / "discs"
        folder.mkdir()
        cod3_bytes = MadeUpXboxDisc({"default.xex": made_up_xex(made_up_title(0x415607E1, 1, 1, 1, 1))}).data
        cod4_bytes = MadeUpXboxDisc({"default.xex": made_up_xex(made_up_title(0x415607E6, 1, 1, 1, 1))}).data
        bo1_bytes = MadeUpXboxDisc({"default.xex": made_up_xex(made_up_title(0x41560855, 1, 1, 1, 1))}).data
        (folder / "cod3_a.iso").write_bytes(cod3_bytes)
        (folder / "cod4_a.iso").write_bytes(cod4_bytes)
        (folder / "cod4_copy.iso").write_bytes(cod4_bytes)
        (folder / "bo1.iso").write_bytes(bo1_bytes)
        with zipfile.ZipFile(folder / "cod3_backup.zip", "w") as zf:
            zf.writestr("cod3_a.iso", cod3_bytes)
        with zipfile.ZipFile(folder / "extra_pack.zip", "w") as zf:
            zf.writestr("camo_gold.png", b"png")

        items = QuickExtract(self.game).discover([folder])
        by_name = {Path(i.path).name: i for i in items}
        self.assertEqual(by_name["cod3_a.iso"].action, "skip")
        self.assertEqual(by_name["cod4_a.iso"].action, "extract")
        self.assertEqual(by_name["cod4_copy.iso"].action, "skip")
        self.assertEqual(by_name["bo1.iso"].action, "skip")
        self.assertEqual(by_name["cod3_backup.zip"].action, "skip")
        self.assertEqual(by_name["extra_pack.zip"].action, "extract")

    def test_log_append_batch_groups_same_tag_and_counts(self) -> None:
        from c3w.gui_log import LEVEL_GROUPS, LogPage

        calls = []

        class FakeText:
            def yview(self):
                return (0.0, 1.0)

            def configure(self, **kw):
                calls.append(("cfg", kw))

            def index(self, _idx):
                return "1.0"

            def insert(self, _pos, text, tag):
                calls.append(("ins", tag, text))

            def see(self, _pos):
                calls.append(("see",))

        class FakeVar:
            def __init__(self, v):
                self._v = v

            def get(self):
                return self._v

            def set(self, v):
                self._v = v

        page = object.__new__(LogPage)
        page.log_lines = []
        page._log_detail_n = 0
        page.txt = FakeText()
        page.v_log_query = FakeVar("")
        page.v_log_count = FakeVar("")
        page.v_level = {g: FakeVar(True) for g in LEVEL_GROUPS}
        page._log_path = lambda: None
        page._append_batch([("info", "a"), ("info", "b"), ("warn", "w"), ("info", "c")])
        inserts = [c for c in calls if c[0] == "ins"]
        self.assertEqual(inserts, [
            ("ins", "info", "a\nb\n"),
            ("ins", "warn", "WARNING: w\n"),
            ("ins", "info", "c\n"),
        ])
        self.assertEqual(sum(1 for c in calls if c[0] == "see"), 1)

    def test_one_and_two_channel_block_decoders(self) -> None:
        from c3w.converters.pictures.plain_copy import PlainCopy
        from c3w.converters.pictures.stored_pixels import OneChannelBlocks, TwoChannelBlocks

        # TwoChannelBlocks fast path matches reference byte-for-byte (including f0>s0 and f0<=s0 blocks).
        b0 = bytes((200, 50, 0x24, 0x92, 0x49, 0x24, 0x92, 0x49,
                    30, 180, 0x55, 0xAA, 0xF0, 0x0F, 0x33, 0xCC))
        b1 = bytes((10, 220, 0xFF, 0x00, 0xAA, 0x55, 0x0F, 0xF0,
                    240, 10, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66))
        bc5 = b0 + b1
        two = TwoChannelBlocks()
        ref = PlainCopy.of_blocks(bc5, 8, 4, 16, two._pixels)
        self.assertEqual(two.level(bc5, 8, 4), ref)

        # OneChannelBlocks (DXT5A/BC4) expands single channel to opaque grayscale RGBA8.
        bc4 = bytes((200, 100, 0, 0, 0, 0, 0, 0))
        one = OneChannelBlocks()
        rgba = one.level(bc4, 4, 4)
        self.assertEqual(len(rgba), 64)
        self.assertEqual(rgba[:4], bytes((200, 200, 200, 255)))
        with self.assertRaises(ValueError):
            one.level(b"\x00" * 4, 4, 4)

    def test_struct_layout_compiled_fast_and_nested(self) -> None:
        import struct
        from c3w.converters.byte_stream import ByteStream
        from c3w.converters.models.fast_files.struct_layout import StructLayout

        flat = StructLayout(12, a=(0, "I"), b=(4, "2H"), c=(10, "B"))
        raw = struct.pack(">I2H2xBB", 0x12345678, 7, 9, 42, 0)
        obj = flat.read(ByteStream(raw, "flat", byte_order=">"))
        self.assertEqual((obj.a, obj.b, obj.c), (0x12345678, (7, 9), 42))

        nested = StructLayout(8, pair=(0, StructLayout(4, x=(0, "H"), y=(2, "H")), 2))
        nraw = struct.pack(">4H", 1, 2, 3, 4)
        nobj = nested.read(ByteStream(nraw, "nested", byte_order=">"))
        self.assertEqual([(p.x, p.y) for p in nobj.pair], [(1, 2), (3, 4)])

    def test_zone_pictures_single_gap_alignment_and_ambiguous_refusal(self) -> None:
        from types import SimpleNamespace
        from c3w.converters.models.fast_files.file_head import PicturePart
        from c3w.converters.models.fast_files.zone_picture import LargerSize, ZonePicture
        from c3w.converters.models.fast_files.zone_pictures import ZonePictures

        def mk_pic(name: str, count: int) -> ZonePicture:
            larger = tuple(LargerSize(32, 32, 1024) for _ in range(count)) + tuple(
                LargerSize(0, 0, 0) for _ in range(4 - count))
            return ZonePicture(name, larger=larger)

        def mk_grp(fn: int, count: int):
            return [PicturePart(fn, i, i + 1) for i in range(count)] + [PicturePart(0, 0, 0) for _ in range(4 - count)]

        pics = [mk_pic("a", 3), mk_pic("b", 2), mk_pic("c", 4)]
        parts = mk_grp(2, 3) + mk_grp(1, 1) + mk_grp(1, 1) + mk_grp(3, 2) + mk_grp(4, 4)
        zp = object.__new__(ZonePictures)
        zp._zone = SimpleNamespace(picture_parts=parts)
        zp._parts = {}
        zp.note = ""
        zp._share_out_parts(pics)
        self.assertEqual(zp.note, "")
        self.assertEqual(zp._parts["a"][0].file_number, 2)
        self.assertEqual(zp._parts["b"][0].file_number, 3)
        self.assertEqual(zp._parts["c"][0].file_number, 4)

        # Ambiguous mismatch still sets note and refuses guessing.
        bad_parts = mk_grp(2, 4) + mk_grp(1, 1) + mk_grp(3, 3) + mk_grp(4, 2)
        zp2 = object.__new__(ZonePictures)
        zp2._zone = SimpleNamespace(picture_parts=bad_parts)
        zp2._parts = {}
        zp2.note = ""
        zp2._share_out_parts(pics)
        self.assertEqual(zp2.note, "its pictures' parts can't be told apart")
        self.assertEqual(zp2._parts, {})

    def test_quick_extract_skips_unsupported_stfs_dlc_zip(self) -> None:
        from c3w.converters.quick_extract import QuickExtract
        from disc_image_test_files import MadeUpXboxPackage, made_up_title

        folder = self.root / "dlc"
        folder.mkdir()
        bo1_pkg = MadeUpXboxPackage({"a.ff": b"x"}, kind=MadeUpXboxPackage.UPDATE,
                                    title=made_up_title(0x41560855, 1), magic=b"PIRS").data
        cod4_pkg = MadeUpXboxPackage({"a.ff": b"x"}, kind=MadeUpXboxPackage.UPDATE,
                                     title=made_up_title(0x415607E6, 1), magic=b"PIRS").data
        with zipfile.ZipFile(folder / "bo1_dlc.zip", "w") as zf:
            zf.writestr("41560855/000b0000/pkg", bo1_pkg)
        with zipfile.ZipFile(folder / "cod4_dlc.zip", "w") as zf:
            zf.writestr("415607E6/000b0000/pkg", cod4_pkg)

        items = QuickExtract(self.game).discover([folder])
        by_name = {Path(i.path).name: i for i in items}
        self.assertEqual(by_name["bo1_dlc.zip"].action, "skip")
        self.assertEqual(by_name["cod4_dlc.zip"].action, "extract")

    def test_why_no_job_uses_supplied_free_bytes_and_pool_places(self) -> None:
        sources = Sources(self.game)
        thing = FoundThing(FoundThing.CAMO, "Gold", self.pack, FoundThing.NEW, "", False, 1024, None, "abc", "gold")
        pool = PoolContents([PlaceContents(self.pack, PlaceContents.LOOKED, (thing,))])
        with mock.patch.object(Sources, "free_bytes", side_effect=AssertionError("disk_usage called")), \
                mock.patch.object(Sources, "places", side_effect=AssertionError("places read from disk")):
            self.assertEqual("", sources.why_no_job(pool, free_bytes=4096))
            self.assertIn("Make", sources.why_no_job(pool, free_bytes=0))

    def test_source_finder_stops_inside_archive_loop(self) -> None:
        archive_path = self.root / "many.zip"
        with zipfile.ZipFile(archive_path, "w") as zf:
            for i in range(600):
                zf.writestr(f"camo_{i}.png", b"not-a-png")
        checks = {"n": 0}

        def should_stop() -> bool:
            checks["n"] += 1
            return checks["n"] >= 2

        opener = ArchiveOpener(should_stop=should_stop)
        try:
            finder = SourceFinder(archive_path, lambda p: p.endswith(".png"), archives=opener)
            with self.assertRaises(ImportEnded):
                list(finder.files())
        finally:
            opener.close()

    def test_pool_look_concurrent_contents_and_note_converted(self) -> None:
        look = PoolLook(self.game)
        look.run()
        errors = []
        stop = threading.Event()

        def reader():
            try:
                while not stop.is_set():
                    look.contents()
            except Exception as e:
                errors.append(e)

        t = threading.Thread(target=reader)
        t.start()
        try:
            for _ in range(30):
                look.note_converted()
                look.forget([self.pack])
        finally:
            stop.set()
            t.join(timeout=5)
        self.assertEqual(errors, [])


class CamoGuiWidgetTests(unittest.TestCase):
    def setUp(self) -> None:
        import tkinter as tk
        try:
            self.root = tk.Tk()
        except tk.TclError as exc:
            self.skipTest(f"Tk display unavailable: {exc}")
        self.root.withdraw()
        self._tmp = tempfile.TemporaryDirectory()
        self.tmp = Path(self._tmp.name)

    def tearDown(self) -> None:
        if hasattr(self, "root"):
            self.root.destroy()
        if hasattr(self, "_tmp"):
            self._tmp.cleanup()

    def test_pool_rows_skip_unchanged_and_preserve_selection(self) -> None:
        from tkinter import ttk
        from c3w.gui_camos_pool import PoolRows

        body = ttk.Frame(self.root)
        rows = PoolRows(body, lambda: None, lambda: None)
        p1, p2 = self.tmp / "a", self.tmp / "b"
        t1 = FoundThing(FoundThing.CAMO, "Gold", p1, FoundThing.NEW, "", False, 100, None, "1", "gold")
        pool1 = PoolContents([PlaceContents(p1, PlaceContents.LOOKED, (t1,)),
                              PlaceContents(p2, PlaceContents.NOT_LOOKED)])
        rows.show(pool1)
        rows.tree.selection_set("p0")
        with mock.patch.object(rows.tree, "delete", wraps=rows.tree.delete) as delete_spy:
            rows.show(pool1)
            self.assertEqual(delete_spy.call_count, 0)
        self.assertEqual(rows.chosen_places(), [p1])
        t2 = FoundThing(FoundThing.CAMO, "Red", p2, FoundThing.NEW, "", False, 100, None, "2", "red")
        pool2 = PoolContents([PlaceContents(p1, PlaceContents.LOOKED, (t1,)),
                              PlaceContents(p2, PlaceContents.LOOKED, (t2,))])
        rows.show(pool2)
        self.assertEqual(rows.chosen_places(), [p1])

    def test_picture_list_handles_duplicate_asset_ids_and_lazy_loads(self) -> None:
        from tkinter import ttk
        from c3w.gui_camos_gloves import PictureList

        pic = self.tmp / "thumb.png"
        pic.write_bytes(TestPng.of_pixels(4, 4, bytes((10, 200, 30, 255)) * 16))
        body = ttk.Frame(self.root)
        plist = PictureList(body, 4, lambda: None)
        things = [
            UnsureThing("same_id", "Camo A", "4x4", "maybe uniform", pic),
            UnsureThing("same_id", "Glove A", "4x4", "maybe hands", pic),
        ]
        with mock.patch.object(plist, "_picture_of", wraps=plist._picture_of) as load_spy:
            plist.show(things)
            self.root.update_idletasks()
            # Unmapped widget has no visible rows yet, so nothing is decoded eagerly.
            self.assertEqual(load_spy.call_count, 0)
        self.assertEqual(len(plist._tree.get_children()), 2)
        plist._tree.selection_set(plist._tree.get_children())
        self.assertEqual(plist.chosen(), ["same_id"])

        # Cache survives show() until clear_cache() is called.
        plist._cache[pic] = mock.Mock()
        plist.show(things)
        self.assertIn(pic, plist._cache)
        plist.clear_cache()
        self.assertEqual(plist._cache, {})

    def test_drop_line_tracks_changed_tools_dir_and_extra_targets(self) -> None:
        import queue
        from tkinter import ttk
        from c3w.gui_camos_pool import DropLine

        tools_a = self.tmp / "work_a" / "tools"
        tools_b = self.tmp / "work_b" / "tools"
        state = {"tools": tools_a}
        tk_root = self.root

        class FakeApp:
            root = tk_root
            q = queue.Queue()
            log = mock.Mock()
            cancel = threading.Event()
            def _tools_dir(self):
                return state["tools"]
            def _job_running(self):
                return False

        body = ttk.Frame(self.root)
        dl = DropLine(FakeApp(), body, 0, [body], lambda _paths: None)
        self.assertEqual(dl._download._tools_folder, tools_a)
        state["tools"] = tools_b
        dl.refresh()
        self.assertEqual(dl._download._tools_folder, tools_b)
        extra = ttk.Frame(body)
        dl.add_targets([extra])
        self.assertIn(extra, dl._drop_onto)

    def test_pool_part_convert_guard_and_one_shot_newest(self) -> None:
        import queue
        from tkinter import ttk
        from c3w.gui_camos_pool import PoolPart

        out = self.tmp / "out"
        tools_dir = self.tmp / "tools"
        tk_root = self.root
        (out / "data" / "cod3").mkdir(parents=True)
        pack = self.tmp / "pack"
        pack.mkdir()

        class FakeApp:
            root = tk_root
            q = queue.Queue()
            log = mock.Mock()
            cancel = threading.Event()
            worker = None
            v_status = mock.Mock()
            def _out_path(self):
                return out
            def _tools_dir(self):
                return tools_dir
            def _job_running(self):
                return False
            def _start_task(self, *_args, **_kw):
                raise AssertionError("should not start")

        parent = ttk.Frame(self.root)
        part = PoolPart(FakeApp(), parent, 0)
        part._newest = pack
        part.refresh()
        self.assertIsNone(part._newest)
        # _convert with no output folder does nothing cleanly instead of crashing on look=None.
        part._app._out_path = lambda: None
        part._convert()


if __name__ == "__main__":
    unittest.main()

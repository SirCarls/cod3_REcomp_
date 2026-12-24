"""What differs between the fast files of the games this tool reads. They all come from one family, so one reader does
for all; only the sizes and places in these tables are different.

The names of the structures' parts follow OpenAssetTools' description of the format. The numbers of World at War and
Black Ops were worked out from the games' own files and checked by reading all their first-person arms with them
(2026-11 and 2026-12). Those of Call of Duty 4 and Modern Warfare 2 and 3 follow that description and were checked by
reading arms and guns out of 20 of the games' own files (2026-12-22)."""
from __future__ import annotations

from typing import Dict, Optional

from .memory_blocks import MemoryBlocks
from .struct_layout import StructLayout


class ZoneFormat:
    """The structures of one game's zones."""

    def __init__(self, game: str, version: int, blocks: MemoryBlocks, model: StructLayout, surface: StructLayout,
                 material: StructLayout, picture_row: StructLayout, image: StructLayout, pixel_head: StructLayout,
                 surface_set: Optional[StructLayout] = None, joint_place_bytes: int = 16,
                 has_a_date: bool = False) -> None:
        self.game = game
        self.version = version        # the number in a fast file's head that says which game it is of
        self.blocks = blocks
        self.model = model
        self.surface = surface
        self.material = material
        self.picture_row = picture_row  # one of a material's pictures
        self.image = image
        self.pixel_head = pixel_head  # what stands before an image's pixels when they are in the zone
        self.surface_set = surface_set  # the surfaces for one distance, in the games that keep these apart
        self.joint_place_bytes = joint_place_bytes
        self.has_a_date = has_a_date  # whether a fast file's head goes on with the time it was made


# joint_parts: the pointers to the joints' names, parents, turns, places, kinds and rest pose. near_surfaces: how many
# surfaces the model has up close, and the first of them.
_MODEL_FIELDS = dict(name=(0, "I"), joints=(4, "B"), roots=(5, "B"), surfaces=(6, "B"), joint_parts=(8, "6I"),
                     surfaces_part=(32, "I"), materials_part=(36, "I"), near_surfaces=(44, "2H"))
# word: says what the picture is for (PictureRowName). kind: the game's number for colours, normals, shine, ...
_ROW_FIELDS = dict(word=(0, "I"), kind=(7, "B"))

CALL_OF_DUTY_4 = ZoneFormat(
    "Call of Duty 4", 5,
    blocks=MemoryBlocks(9, address_bits=28, lists=4, corners=7, triangles=8),
    model=StructLayout(220, **_MODEL_FIELDS),
    surface=StructLayout(56, corners=(2, "H"), triangles=(4, "H"), triangles_part=(12, "I"), tied_corners=(16, "4H"),
                         ties_part=(24, "I"), corners_part=(28, "I"), groups=(32, "I"), groups_part=(36, "I")),
    material=StructLayout(80, name=(0, "I"), state_of_each_way=(24, "34B"), pictures=(58, "B"), constants=(59, "B"),
                          states=(60, "B"), technique=(64, "I"), pictures_part=(68, "I"), constants_part=(72, "I"),
                          states_part=(76, "I")),
    picture_row=StructLayout(12, **_ROW_FIELDS, picture=(8, "I")),
    image=StructLayout(36, pixels_part=(4, "I"), name=(32, "I")),
    pixel_head=StructLayout(16, pixel_bytes=(12, "I")))

# A model's surfaces for one distance: how many, and where they are.
_DISTANCE = StructLayout(44, surfaces=(4, "H"), set_part=(8, "I"))

MODERN_WARFARE_2 = ZoneFormat(
    "Modern Warfare 2", 276, has_a_date=True,
    blocks=MemoryBlocks(8, address_bits=28, lists=3, corners=6, triangles=7),
    model=StructLayout(304, name=(0, "I"), joints=(4, "B"), roots=(5, "B"), surfaces=(6, "B"), joint_parts=(36, "6I"),
                       materials_part=(60, "I"), near_surfaces=(68, "2H"), distances=(64, _DISTANCE, 4)),
    joint_place_bytes=12,
    surface_set=StructLayout(36, name=(0, "I"), surfaces_part=(4, "I")),
    surface=StructLayout(64, corners=(2, "H"), triangles=(4, "H"), triangles_part=(12, "I"), tied_corners=(16, "4H"),
                         ties_part=(24, "I"), corners_part=(28, "I"), groups=(32, "I"), groups_part=(36, "I")),
    material=StructLayout(96, name=(0, "I"), state_of_each_way=(24, "48B"), pictures=(72, "B"), constants=(73, "B"),
                          states=(74, "B"), technique=(80, "I"), pictures_part=(84, "I"), constants_part=(88, "I"),
                          states_part=(92, "I")),
    picture_row=StructLayout(12, **_ROW_FIELDS, picture=(8, "I")),
    image=StructLayout(32, pixels_part=(0, "I"), name=(28, "I")),
    pixel_head=StructLayout(16, pixel_bytes=(12, "I")))

MODERN_WARFARE_3 = ZoneFormat(
    "Modern Warfare 3", 1, has_a_date=True,
    blocks=MemoryBlocks(9, address_bits=28, lists=3, corners=6, triangles=7),
    model=StructLayout(308, name=(0, "I"), joints=(4, "B"), roots=(5, "B"), surfaces=(6, "B"), joint_parts=(36, "6I"),
                       materials_part=(60, "I"), near_surfaces=(68, "2H"), distances=(64, _DISTANCE, 4)),
    joint_place_bytes=12,
    surface_set=StructLayout(36, name=(0, "I"), surfaces_part=(4, "I")),
    surface=StructLayout(68, corners=(2, "H"), triangles=(4, "H"), triangles_part=(16, "I"), tied_corners=(20, "4H"),
                         ties_part=(28, "I"), corners_part=(32, "I"), groups=(36, "I"), groups_part=(40, "I")),
    material=StructLayout(104, name=(0, "I"), state_of_each_way=(24, "54B"), pictures=(78, "B"), constants=(79, "B"),
                          states=(80, "B"), technique=(84, "I"), pictures_part=(88, "I"), constants_part=(92, "I"),
                          states_part=(96, "I")),
    picture_row=StructLayout(12, **_ROW_FIELDS, picture=(8, "I")),
    image=StructLayout(32, pixels_part=(0, "I"), name=(28, "I")),
    pixel_head=StructLayout(16, pixel_bytes=(12, "I")))

WORLD_AT_WAR = ZoneFormat(
    "World at War", 387,
    blocks=MemoryBlocks(7, address_bits=29, lists=4),
    model=StructLayout(228, **_MODEL_FIELDS),
    surface=StructLayout(64, corners=(2, "H"), triangles=(4, "H"), triangles_part=(12, "I"), tied_corners=(16, "4H"),
                         ties_part=(24, "I"), corners_part=(28, "I"), groups=(36, "I"), groups_part=(40, "I")),
    material=StructLayout(112, name=(0, "I"), state_of_each_way=(32, "59B"), pictures=(91, "B"), constants=(92, "B"),
                          states=(93, "B"), technique=(96, "I"), pictures_part=(100, "I"), constants_part=(104, "I"),
                          states_part=(108, "I")),
    picture_row=StructLayout(16, **_ROW_FIELDS, picture=(12, "I")),
    image=StructLayout(36, pixels_part=(4, "I"), name=(32, "I")),
    pixel_head=StructLayout(16, pixel_bytes=(12, "I")))

BLACK_OPS = ZoneFormat(
    "Black Ops", 473,
    blocks=MemoryBlocks(7, address_bits=29, lists=4),
    model=StructLayout(252, **_MODEL_FIELDS),
    surface=StructLayout(68, corners=(4, "H"), triangles=(6, "H"), triangles_part=(12, "I"), tied_corners=(16, "4H"),
                         ties_part=(24, "I"), stretch_part=(28, "I"), corners_part=(32, "I"), groups=(1, "B"),
                         groups_part=(40, "I")),
    material=StructLayout(192, name=(0, "I"), state_of_each_way=(40, "130B"), pictures=(170, "B"),
                          constants=(171, "B"), states=(172, "B"), technique=(176, "I"), pictures_part=(180, "I"),
                          constants_part=(184, "I"), states_part=(188, "I")),
    picture_row=StructLayout(16, **_ROW_FIELDS, picture=(12, "I")),
    image=StructLayout(52, pixels_part=(0, "I"), name=(44, "I")),
    pixel_head=StructLayout(12, pixel_bytes=(8, "I")))

FORMATS: Dict[int, ZoneFormat] = {one.version: one for one in (
    CALL_OF_DUTY_4, WORLD_AT_WAR, MODERN_WARFARE_2, BLACK_OPS, MODERN_WARFARE_3)}

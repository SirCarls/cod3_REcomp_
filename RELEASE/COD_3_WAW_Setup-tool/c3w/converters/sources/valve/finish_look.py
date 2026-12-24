"""What a weapon finish of Counter-Strike looks like: which pattern it has, and how the pattern is put on the gun.

CS:GO says it in its list of items. Counter-Strike 2 has a material for each finish, and the list names only that."""
from __future__ import annotations

import math
from typing import Any, Dict, Iterator, NamedTuple, Optional

from ...errors import ConversionError
from ...format_tables import FormatTables
from ...pictures.colour_block import Colour
from ...pictures.finish import Finish
from ..source_file import SourceFile
from .game_files import ValveGameFiles
from .key_values_3 import KeyValues3
from .paint_kit import FinishStyle, PaintKit
from .resource_file import ResourceFile


class FinishLook(NamedTuple):
    """pattern: None for a finish of one colour, which is `colour` then."""
    pattern: Optional[SourceFile]
    colour: Colour
    finish: Finish
    scale: float                      # how often the pattern repeats


class FinishLooks:
    """Finds out what a game's finishes look like; one kind for each of the two games."""
    _TABLE = FormatTables.read("valve_finishes")
    TITLE = ""
    OF_GLOVES = "for gloves, not for guns"

    def __init__(self, files: ValveGameFiles) -> None:
        self._files = files

    def of(self, kit: PaintKit) -> FinishLook:
        """Raises ConversionError, with the reason, for a finish that can't be a camo."""
        raise NotImplementedError

    def _look(self, style: FinishStyle, pattern: Optional[SourceFile], colours: list, metal: Optional[float],
              blur: Optional[float], scale: Optional[float]) -> FinishLook:
        if style.uses != FinishStyle.PICTURE and None in colours[:1 if style.uses == FinishStyle.ONE_COLOUR else 4]:
            raise ConversionError("without its colours in the game's files")
        if style.uses != FinishStyle.ONE_COLOUR and pattern is None:
            raise ConversionError("without its pattern in the game's files")
        finish = Finish(colours if style.uses == FinishStyle.MASK else None,
                        self._share(metal, style.metal), self._share(blur, style.blur))
        if style.uses == FinishStyle.ONE_COLOUR:
            return FinishLook(None, colours[0], finish, 1.0)
        return FinishLook(pattern, (0, 0, 0), finish, scale if scale is not None and scale > 0.0 else 1.0)

    @staticmethod
    def _share(own: Optional[float], usual: float) -> float:
        return usual if own is None else min(1.0, max(0.0, own))


class CsgoLooks(FinishLooks):
    """Those of CS:GO: the list of items has the pattern's name and the colours."""
    TITLE = "CS:GO"

    def of(self, kit: PaintKit) -> FinishLook:
        if kit.names_gloves(kit.text("vmt_path")):
            raise ConversionError(self.OF_GLOVES)
        style = kit.style
        if style.left_out:
            raise ConversionError(style.left_out)
        pattern = kit.text("pattern")
        file = self._files.file(f"{self._TABLE['pattern_folder']}/{style.folder}/{pattern}.vtf") if pattern else None
        return self._look(style, file, [kit.colour(f"color{number}") for number in range(4)], None, None,
                          kit.number("pattern_scale"))


class Cs2Looks(FinishLooks):
    """Those of Counter-Strike 2. A finish's row names a file of steps, which names the material."""
    TITLE = "CS2"
    STEPS, MATERIAL = ".vcompmat", ".vmat"
    COMPILED = "_c"
    DEEPEST = 32

    def of(self, kit: PaintKit) -> FinishLook:
        steps_path = kit.text("composite_material_path")
        steps = (self._files.file(steps_path + self.COMPILED) if steps_path else None) \
            or self._files.named(kit.name + self.STEPS + self.COMPILED)
        material_path = self._material_in(self._read(steps)) if steps is not None else None
        material = (self._files.file(material_path + self.COMPILED) if material_path else None) \
            or self._files.named(kit.name + self.MATERIAL + self.COMPILED)
        if any(kit.names_gloves(path) for path in (steps_path, steps.path if steps else "", material_path or "")):
            raise ConversionError(self.OF_GLOVES)
        style = kit.style
        if style.left_out:
            raise ConversionError(style.left_out)
        if material is None:
            raise ConversionError("without its material in the game's files")
        return self._look_of(style, MaterialValues(self._read(material)))

    def _look_of(self, style: FinishStyle, values: "MaterialValues") -> FinishLook:
        names = self._TABLE["material"]
        pattern = values.texts.get(names["pattern"], "")
        return self._look(style, self._files.file(pattern + self.COMPILED) if pattern else None,
                          [values.colour(name) for name in names["colours"]], values.numbers.get(names["metal"]),
                          values.numbers.get(names["blur"]), values.numbers.get(names["scale"]))

    @staticmethod
    def _read(file: SourceFile) -> Any:
        return KeyValues3.read(ResourceFile(file.read()).main)

    @classmethod
    def _material_in(cls, steps: Any) -> Optional[str]:
        """The first material that the steps name."""
        return next((text for text in cls._texts_in(steps, cls.DEEPEST) if text.lower().endswith(cls.MATERIAL)), None)

    @classmethod
    def _texts_in(cls, value: Any, deepest: int) -> Iterator[str]:
        if isinstance(value, str):
            yield value
        elif isinstance(value, (dict, list)) and deepest:
            for inner in value.values() if isinstance(value, dict) else value:
                yield from cls._texts_in(inner, deepest - 1)


class MaterialValues:
    """The values in a material of the Source 2 engine, by their names."""

    def __init__(self, material: Any) -> None:
        self.texts: Dict[str, str] = {name: value for name, value in self._rows(material, "m_textureParams", "m_pValue")
                                      if isinstance(value, str)}
        self.numbers: Dict[str, float] = {
            name: float(value) for name, value in self._rows(material, "m_floatParams", "m_flValue")
            if self._is_number(value)}
        self._groups: Dict[str, list] = {
            name: value for name, value in self._rows(material, "m_vectorParams", "m_value")
            if isinstance(value, list) and len(value) >= 3 and all(map(self._is_number, value))}

    def colour(self, name: str) -> Optional[Colour]:
        """Kept as shares from 0 to 1."""
        group = self._groups.get(name)
        return tuple(round(255 * min(1.0, max(0.0, share))) for share in group[:3]) if group else None

    @staticmethod
    def _is_number(value: Any) -> bool:
        return isinstance(value, (int, float)) and math.isfinite(value)

    @staticmethod
    def _rows(material: Any, group: str, field: str) -> Iterator[tuple]:
        rows = material.get(group) if isinstance(material, dict) else None
        for row in rows if isinstance(rows, list) else ():
            if isinstance(row, dict) and isinstance(row.get("m_name"), str):
                yield row["m_name"], row.get(field)

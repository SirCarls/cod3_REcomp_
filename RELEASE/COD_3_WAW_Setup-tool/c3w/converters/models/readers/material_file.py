"""A material that a ripper wrote out: "materials/<its name>.json", beside the folder with the models."""
from __future__ import annotations

import json
import posixpath
from collections import Counter
from typing import Dict, List

from ...errors import ConversionError
from ..material import Material


class MaterialFile:
    """What a model's own file doesn't say: the pictures for the bumps and the shine, and how the material is drawn.
    OpenAssetTools says all of it; a file the player exported that says only the pictures is read too."""
    FOLDER, ENDING = "materials", ".json"
    PICTURES = ("textures", "textureTable")           # OpenAssetTools' word, and other exporters'
    # What a picture is for: a word of OpenAssetTools, or the game's own number, the same one in all of these games.
    USES = {"colorMap": Material.COLOUR, "normalMap": Material.NORMAL, "specularMap": Material.SPECULAR,
            2: Material.COLOUR, 5: Material.NORMAL, 8: Material.SPECULAR}
    LARGEST_BYTES = 1 << 20                           # real ones have a few thousand
    NOT_DONE = "disabled"

    @classmethod
    def wants(cls, path: str) -> bool:
        """path: in small letters."""
        return path.endswith(cls.ENDING) and cls.FOLDER in path.split("/")[:-1]

    @classmethod
    def path_from_model(cls, material: str) -> str:
        """Where it is, seen from the folder with the model."""
        return posixpath.join("..", cls.FOLDER, cls.name_in_files(material) + cls.ENDING)

    @staticmethod
    def name_in_files(name: str) -> str:
        """A "*" can't be in a file's name."""
        return name.replace("*", "_")

    @classmethod
    def read(cls, data: bytes, name: str) -> Material:
        if len(data) > cls.LARGEST_BYTES:
            raise ConversionError("is too large for a material")
        try:
            content = json.loads(data.decode("utf-8"))
        except (UnicodeDecodeError, ValueError, RecursionError) as error:
            raise ConversionError(f"is no whole material ({type(error).__name__})")
        if not isinstance(content, dict):
            raise ConversionError("is something else than a material")
        state = cls._state_in_the_light(content)
        return Material(name, cls._pictures(content), cls._look(state), state.get("cullFace") == "none")

    @classmethod
    def _state_in_the_light(cls, content: dict) -> dict:
        """See MaterialStates: the state that most of the game's ways of drawing use. {} when it can't be told."""
        states, ways = cls._rows(content, "stateBits"), content.get("stateBitsEntry")
        if not states or not isinstance(ways, list):
            return {}
        used = Counter(state for state in ways if isinstance(state, int) and 0 <= state < len(states))
        return states[used.most_common(1)[0][0]] if used else {}

    @staticmethod
    def _rows(content: dict, key: str) -> List[dict]:
        rows = content.get(key)
        return [row for row in rows if isinstance(row, dict)] if isinstance(rows, list) else []

    @classmethod
    def _pictures(cls, content: dict) -> Dict[str, str]:
        """The first of a kind: what comes behind it is a layer on top."""
        pictures: Dict[str, str] = {}
        for row in (row for key in cls.PICTURES for row in cls._rows(content, key)):
            meant, picture = row.get("semantic"), row.get("image")
            use = cls.USES.get(meant) if isinstance(meant, (str, int)) else None
            if use and isinstance(picture, str) and picture:
                pictures.setdefault(use, picture)
        return pictures

    @classmethod
    def _look(cls, state: dict) -> str:
        if state.get("blendOpRgb", cls.NOT_DONE) != cls.NOT_DONE:
            return Material.SEE_THROUGH
        return Material.SOLID if state.get("alphaTest", cls.NOT_DONE) == cls.NOT_DONE else Material.CUT_OUT

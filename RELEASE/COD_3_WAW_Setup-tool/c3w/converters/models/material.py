"""What a surface of a model looks like: the pictures it uses, and how it is drawn."""
from __future__ import annotations

from typing import Dict


class Material:
    """What a surface of a model looks like: the pictures it uses, and how it is drawn."""
    # What a picture is for. A model file names more kinds; the rest are left out.
    COLOUR, NORMAL, SPECULAR = "colour", "normal", "specular"
    # How it is drawn. Solid: all of it. Cut-out: nothing where its colour picture's alpha is under a half, as with
    # leaves and netting. See-through: as much as that alpha says, as with glass and hair.
    SOLID, CUT_OUT, SEE_THROUGH = "solid", "cut-out", "see-through"

    def __init__(self, name: str, pictures: Dict[str, str] = None, look: str = SOLID,
                 both_sides: bool = False) -> None:
        self.name = name
        # use -> the picture as the model's file names it: a path beside the model, or a game's own picture name.
        # "" is a picture that the file has but doesn't name.
        self.pictures: Dict[str, str] = dict(pictures or {})
        self.look = look
        self.both_sides = both_sides      # also drawn when seen from behind

    @property
    def colour_picture(self) -> str:
        return self.pictures.get(self.COLOUR, "")

    @property
    def is_known(self) -> bool:
        """False when it, or one of its pictures, has no name yet."""
        return bool(self.name) and all(self.pictures.values())

    def with_what_is_known_of(self, other: "Material") -> "Material":
        """This material and, if the other is the same one read from another file, the pictures only that one names."""
        if not self.name:
            return other
        if self.is_known or other.name != self.name:
            return self
        if not any(self.pictures.values()) and any(other.pictures.values()):
            return other                  # of this one no more is known than its name
        uses = dict.fromkeys((*self.pictures, *other.pictures))
        pictures = {use: self.pictures.get(use) or other.pictures.get(use, "") for use in uses}
        return Material(self.name, pictures, self.look, self.both_sides)

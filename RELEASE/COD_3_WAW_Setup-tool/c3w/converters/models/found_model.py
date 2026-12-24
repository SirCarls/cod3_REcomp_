"""A model found in the player's files, not read yet."""
from __future__ import annotations

from typing import Callable

from ..sources.source_file import SourceFile
from .model import Model


class FoundModel:
    """A model found in the player's files, not read yet."""

    def __init__(self, name: str, file: SourceFile, read: Callable[[], Model], game: str = "",
                 is_one_of_many: bool = False) -> None:
        """is_one_of_many: the file holds other models too."""
        self.name = name              # as its game or its exporter names it
        self.game = game              # the game whose own files it is in; "" for an exported model
        self.file = file              # where it is; its pictures are looked for from here
        self.doubt = ""               # why it may be no pair of arms, for the player to look at; "" when it is sure
        self.is_known_by_its_bones = False    # and not by its name (see ModelFinder)
        self._read = read
        self._is_one_of_many = is_one_of_many

    @property
    def is_picked_itself(self) -> bool:
        """True when the player picked this very model, not a folder or a file with many."""
        picked = self.file.picked
        return not self._is_one_of_many and picked is not None and picked.name == self.file.path and picked.is_file()

    @property
    def place(self) -> str:
        """Where it is, for the log."""
        return f"{self.file.path}/{self.name}" if self._is_one_of_many else self.file.path

    def read(self) -> Model:
        return self._read()

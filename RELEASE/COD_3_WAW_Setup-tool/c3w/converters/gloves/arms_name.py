"""The name a player sees for a pair of arms: "usa marine, World at War" for viewmodel_usa_marine_arms."""
from __future__ import annotations

import re


class ArmsName:
    """Makes the name a player sees for a pair of arms out of the model's own."""
    # Every game puts such words around the name of the one whose arms they are.
    BEFORE = re.compile(r"^(viewmodel|viewhands?|viewarms?|view)[\W_]+", re.IGNORECASE)
    BEHIND = re.compile(r"[\W_]+(view)?(arms?|hands?)$", re.IGNORECASE)

    def __init__(self, model_name: str, game: str = "") -> None:
        """game: the one whose own files the model came from; "" for an exported model."""
        self._model_name = model_name
        self._game = game

    @property
    def shown(self) -> str:
        whose = self.BEHIND.sub("", self.BEFORE.sub("", self._model_name)) or self._model_name
        whose = re.sub(r"[\W_]+", " ", whose).strip() or "arms"
        return f"{whose}, {self._game}" if self._game else whose

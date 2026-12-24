"""The pictures of one source file: one for a still picture, several for a moving one (an animated .gif)."""
from __future__ import annotations

from typing import List

from .picture import Picture


class FrameSequence:
    """The pictures of one source file: one of a still picture, several of a moving one."""

    def __init__(self, frames: List[Picture], frames_per_second: float = 0.0, note: str = "") -> None:
        self.frames = frames                          # in the order they are shown
        self.frames_per_second = frames_per_second    # 0 for a still picture
        self.note = note                              # anything the player should know

    @classmethod
    def still(cls, picture: Picture) -> "FrameSequence":
        return cls([picture], 0.0, picture.note)

    @property
    def first(self) -> Picture:
        return self.frames[0]

    @property
    def moves(self) -> bool:
        return len(self.frames) > 1

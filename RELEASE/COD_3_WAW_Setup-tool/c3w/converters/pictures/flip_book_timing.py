"""Turns frames that are each shown for a time of their own into evenly timed ones.

The frames of a .c3camo flip book all last equally long; those of a .gif need not. The timeline is cut into equal
steps, as long as the shortest frame, and each step shows the frame that was on screen in its middle. A frame that
lasts three times as long as the shortest is therefore simply there three times."""
from __future__ import annotations

from typing import List

from ..safety_limits import SafetyLimits


class FlipBookTiming:
    """Turns frames that are each shown for a time of their own into evenly timed ones."""
    TICKS_A_SECOND = 100     # a .gif counts in hundredths of a second

    def __init__(self, durations: List[int], most_frames: int) -> None:
        """durations: how long each frame is shown, in ticks, all above 0."""
        whole = sum(durations)
        wanted = max(1, round(whole / min(durations)))
        steps = min(wanted, most_frames)
        self.was_thinned = steps < wanted             # True when frames had to be left out
        self.frame_numbers = self._shown_at([(step + 0.5) * whole / steps for step in range(steps)], durations)
        frames_per_second = steps * self.TICKS_A_SECOND / whole
        self.frames_per_second = min(SafetyLimits.FASTEST_FRAMES_PER_SECOND,
                                     max(SafetyLimits.SLOWEST_FRAMES_PER_SECOND, frames_per_second))

    @staticmethod
    def _shown_at(times: List[float], durations: List[int]) -> List[int]:
        """The number of the frame on screen at each time. The times go up."""
        shown = []
        number, ends_at = 0, durations[0]
        for time in times:
            while time >= ends_at and number + 1 < len(durations):
                number += 1
                ends_at += durations[number]
            shown.append(number)
        return shown

"""Where the first-person animations of a game put each joint."""
from __future__ import annotations

from typing import Dict, Iterable, Optional

from ..rotation import Vector
from .animation_file import AnimationFile


class UsualPlaces:
    """Animations differ a little (a shoulder sways, a sleeve is pulled up), so for each joint this keeps the place
    most of them give."""

    SAME_TO_DECIMALS = 2                              # places that agree to 1/100 inch count as one

    def __init__(self, animations: Iterable[AnimationFile]) -> None:
        votes: Dict[str, Dict[Vector, list]] = {}     # joint -> rounded place -> [votes, the place itself]
        for animation in animations:
            for joint, place in animation.places.items():
                rounded = tuple(round(number, self.SAME_TO_DECIMALS) for number in place)
                votes.setdefault(joint, {}).setdefault(rounded, [0, place])[0] += 1
        self._places = {joint: max(places.values(), key=lambda vote: vote[0])[1] for joint, places in votes.items()}

    def of(self, joint: str) -> Optional[Vector]:
        """Where the joint is inside its parent, or None when no animation says."""
        return self._places.get(joint.lower())

"""The languages of discs and map packs, read from the names their games gave the files. Where each game keeps them was read from
real discs on 2026-12-22. Call of Duty 2, Call of Duty 4 and World at War show it nowhere, so nothing is said about them."""
from __future__ import annotations

import re
from typing import Dict, Iterable, Sequence, Tuple


class Languages:
    """The languages the games came in, and how the window names them."""
    NAMES: Dict[str, str] = {"en": "English", "de": "German", "fr": "French", "es": "Spanish", "it": "Italian",
                             "pt": "Portuguese", "pl": "Polish", "cs": "Czech", "ru": "Russian", "ja": "Japanese",
                             "ko": "Korean", "zh": "Chinese"}

    @classmethod
    def code(cls, said: str) -> str:
        """"french", "FR" -> "fr"; "" when it's no language."""
        said = said.lower()
        return said if said in cls.NAMES else next((code for code, name in cls.NAMES.items() if name.lower() == said), "")

    @classmethod
    def said(cls, codes: Sequence[str]) -> str:
        """"French, Spanish, Italian"."""
        return ", ".join(cls.NAMES[code] for code in codes)

    @classmethod
    def sorted(cls, codes: Iterable[str]) -> Tuple[str, ...]:
        found = set(codes)
        return tuple(code for code in cls.NAMES if code in found)


class LanguageNames:
    """File names that carry a language. (Not every name that looks like one does: "german" and "russian" are also armies.)"""
    PATTERNS = tuple(re.compile(pattern, re.IGNORECASE) for pattern in (
        r"(?:^|/)snd(?:_\w+)?\.(\w+)\.pak$",         # Black Ops and its packs: snd.english.pak, snd_dlc3.french.pak
        r"^textures/(\w\w)/",                        # Big Red One: textures/de/...
        r"^audio/(\w+)/",                            # Finest Hour: AUDIO/FRENCH/...
        r"^movies/.+-(\w\w)\.wma$",                  # Call of Duty 3: movies/intro-es.wma
    ))

    @classmethod
    def of_files(cls, names: Iterable[str]) -> Tuple[str, ...]:
        return Languages.sorted(code for name in names for pattern in cls.PATTERNS
                                if (match := pattern.search(name)) and (code := Languages.code(match.group(1))))


class TaggedName:
    """What a download calls itself: "First Strike [FR]"."""
    TAG = re.compile(r"\s*\[(\w\w)\]$")

    def __init__(self, display_name: str) -> None:
        tag = self.TAG.search(display_name)
        self.language = Languages.code(tag.group(1)) if tag else ""
        self.name = self.TAG.sub("", display_name) if self.language else display_name

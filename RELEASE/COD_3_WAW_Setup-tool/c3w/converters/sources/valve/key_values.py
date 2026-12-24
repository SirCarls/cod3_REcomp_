"""Reads Valve's plain lists of settings ("KeyValues"): names and values in quotes, and lists of them in braces."""
from __future__ import annotations

import re
from typing import Dict, Iterator, List, Union

from ...errors import ConversionError


class KeyValues:
    """One list, read into dicts. A name that is there twice, as "paint_kits" is, keeps all that is under it."""
    # A quoted text, a brace, or a word without quotes. What isn't caught is a comment, or a condition such as [$X360].
    WORDS = re.compile(r'"((?:[^"\\]|\\.)*)"|([{}])|//[^\n]*|\[[^\]\n]*\]|([^\s"{}\[]+)', re.DOTALL)
    ESCAPED = re.compile(r'\\([nt"\\])')
    MEANS = {"n": "\n", "t": "\t", '"': '"', "\\": "\\"}
    DEEPEST = 64

    Values = Dict[str, Union[str, "KeyValues.Values"]]

    @classmethod
    def read(cls, data: bytes) -> "KeyValues.Values":
        """All names in small letters: the games don't tell them apart either."""
        text = data.decode("utf-16" if data[:2] in (b"\xff\xfe", b"\xfe\xff") else "utf-8-sig", "replace")
        whole: dict = {}
        around: List[dict] = [whole]
        name = None
        for word, brace in cls._words(text):
            if brace == "{":
                if name is None or len(around) > cls.DEEPEST:
                    raise ConversionError("a damaged list of settings")
                inner = around[-1].get(name)
                if not isinstance(inner, dict):
                    inner = around[-1][name] = {}
                around.append(inner)
                name = None
            elif brace == "}":
                if name is not None or len(around) == 1:
                    raise ConversionError("a damaged list of settings")
                around.pop()
            elif name is None:
                name = word.lower()
            else:
                around[-1].setdefault(name, word)
                name = None
        if len(around) != 1 or name is not None:
            raise ConversionError("a list of settings that is cut short")
        return whole

    @classmethod
    def _words(cls, text: str) -> Iterator[tuple]:
        """(a word, "") or ("", a brace)"""
        for found in cls.WORDS.finditer(text):
            quoted, brace, plain = found.groups()
            if brace:
                yield "", brace
            elif quoted is not None:
                yield (cls.ESCAPED.sub(lambda mark: cls.MEANS[mark[1]], quoted) if "\\" in quoted else quoted), ""
            elif plain is not None:
                yield plain, ""

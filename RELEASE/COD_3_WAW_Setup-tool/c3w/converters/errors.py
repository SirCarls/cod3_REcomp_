"""The errors of the converters."""
from __future__ import annotations

import traceback
from pathlib import Path
from typing import Callable, Iterable, Iterator


class ConversionError(ValueError):
    """A file that can't be used. The message says why in a few plain words, for the log the player reads."""


class ImportEnded(Exception):
    """Ends an import before all its files are done; what was made until then is kept. The message says why."""


class Fault:
    """The rule for what nobody thought of, whatever it is: the one thing it happened to is left, what was made is
    kept, and one plain sentence says so."""
    OWN = "a fault in this tool, please report it"

    @classmethod
    def words(cls, error: BaseException) -> str:
        if isinstance(error, MemoryError):
            return "there isn't enough memory for it"
        if isinstance(error, OSError):
            return f"the computer can't read or write it ({error.strerror or error})"
        if isinstance(error, ConversionError):
            return str(error)
        where = traceback.extract_tb(error.__traceback__)[-1]
        return f"{cls.OWN} ({type(error).__name__}: {error}, in {Path(where.filename).name} line {where.lineno})"

    @classmethod
    def guard(cls, things: Iterable, left: Callable[[str], None]) -> Iterator:
        """Gives the things one by one. A fault in getting at them ends this one source of them, and says why."""
        try:
            yield from things
        except ImportEnded:
            raise
        except Exception as error:
            left(cls.words(error))

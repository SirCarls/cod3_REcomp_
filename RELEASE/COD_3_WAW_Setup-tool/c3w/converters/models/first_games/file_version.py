"""The version number every model file of the first games starts with."""
from __future__ import annotations

from ...byte_stream import ByteStream
from ...errors import ConversionError


class FileVersion:
    """Checks the version number that every model file of the first games starts with."""
    FIRST_GAME = 14               # Call of Duty and United Offensive
    SECOND_GAME = 20              # Call of Duty 2
    LATER = {25: "Call of Duty 4's and World at War's mod tools"}
    GAMES = {FIRST_GAME: "Call of Duty", SECOND_GAME: "Call of Duty 2"}

    @classmethod
    def read(cls, stream: ByteStream, what: str) -> int:
        """The file's version. what: for the error text, "a bones file"."""
        version = stream.number("H")
        if version not in (cls.FIRST_GAME, cls.SECOND_GAME):
            whose = f" ({cls.LATER[version]})" if version in cls.LATER else ""
            raise ConversionError(f"{what} of version {version}{whose}; this tool reads version {cls.FIRST_GAME} "
                                  f"(Call of Duty, United Offensive) and {cls.SECOND_GAME} (Call of Duty 2)")
        return version

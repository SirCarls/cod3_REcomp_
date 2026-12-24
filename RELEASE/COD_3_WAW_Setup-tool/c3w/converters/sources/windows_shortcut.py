"""What a Windows shortcut (.lnk) points to. Dragging a shortcut hands over the .lnk file itself, so the pool has to
read it to find the game behind it. Layout: Microsoft's "Shell Link (.LNK) Binary File Format" ([MS-SHLLINK])."""
from __future__ import annotations

import ntpath
import struct
from pathlib import Path
from typing import List, Optional


class WindowsShortcut:
    ENDING = ".lnk"
    MOST_BYTES = 1 << 20                      # a real one is a few kilobytes
    HEADER_SIZE = 0x4C
    MARK = bytes.fromhex("4c000000" "0114020000000000c000000000000046")      # header size and the format's id
    HAS_ID_LIST, HAS_LINK_INFO, HAS_NAME, HAS_RELATIVE_PATH, IS_UNICODE = 0x01, 0x02, 0x04, 0x08, 0x80
    ON_A_DRIVE, ON_THE_NETWORK = 0x01, 0x02
    LEAST_LINK_INFO = 0x1C                    # bytes of numbers that every link info begins with
    UNICODE_HEADER = 0x24                     # a link info header this long has the paths in Unicode too

    def __init__(self, file: Path) -> None:
        self._file = Path(file)

    def targets(self) -> List[str]:
        """Where it may lead, the likeliest first; none when the file names no place or is damaged. The paths are as
        written in the shortcut: whether something is there is for the caller to see."""
        try:
            with self._file.open("rb") as stream:
                data = stream.read(self.MOST_BYTES)
            return self._read(data)
        except (OSError, struct.error, ValueError, IndexError, UnicodeDecodeError):
            return []

    def _read(self, data: bytes) -> List[str]:
        if not data.startswith(self.MARK):
            return []
        flags = struct.unpack_from("<I", data, 20)[0]
        at = self.HEADER_SIZE
        if flags & self.HAS_ID_LIST:
            at += 2 + struct.unpack_from("<H", data, at)[0]
        found: List[str] = []
        if flags & self.HAS_LINK_INFO:
            size = struct.unpack_from("<I", data, at)[0]
            if at + size > len(data):
                return []                              # cut off: half a path could name another folder
            path = self._link_info(data[at:at + size])
            if path:
                found.append(path)
            at += size
        if flags & self.HAS_NAME:
            at = self._string(data, at, flags)[1]
        if flags & self.HAS_RELATIVE_PATH:
            relative = self._string(data, at, flags)[0]
            if relative:
                found.append(str(self._file.parent.joinpath(*relative.replace("\\", "/").split("/"))))
        return found

    def _link_info(self, info: bytes) -> Optional[str]:
        _size, header, kind, _volume, local, network, suffix = struct.unpack_from("<7I", info, 0)
        if header >= self.UNICODE_HEADER:
            wide_local, wide_suffix = struct.unpack_from("<2I", info, 28)
            rest = self._wide(info, wide_suffix)
        else:
            wide_local, rest = 0, self._narrow(info, suffix)
        if kind & self.ON_A_DRIVE:
            start = self._wide(info, wide_local) if wide_local else self._narrow(info, local)
            return start + rest if start else None
        if kind & self.ON_THE_NETWORK:
            share = self._narrow(info, network + struct.unpack_from("<I", info, network + 8)[0])
            if not share:
                return None
            return ntpath.join(share, rest) if rest else share
        return None

    @classmethod
    def _check_start(cls, at: int) -> None:
        if at < cls.LEAST_LINK_INFO:
            raise ValueError("a text that begins among the numbers")

    @staticmethod
    def _narrow(data: bytes, at: int) -> str:
        """A text in the Windows code page, ended by a zero."""
        WindowsShortcut._check_start(at)
        text = data[at:data.index(0, at)]
        try:
            return text.decode("mbcs")                  # only Windows has this one
        except LookupError:
            return text.decode("cp1252", errors="replace")

    @staticmethod
    def _wide(data: bytes, at: int) -> str:
        """A UTF-16 text ended by a zero."""
        WindowsShortcut._check_start(at)
        end = at
        while data[end:end + 2] != b"\0\0":
            if end >= len(data):
                raise ValueError("a text without its end")
            end += 2
        return data[at:end].decode("utf-16-le")

    def _string(self, data: bytes, at: int, flags: int):
        """One of the texts after the link info, and where the next one starts."""
        count = struct.unpack_from("<H", data, at)[0]
        width = 2 if flags & self.IS_UNICODE else 1
        if at + 2 + count * width > len(data):
            raise ValueError("a text that is cut off")
        raw = data[at + 2:at + 2 + count * width]
        text = raw.decode("utf-16-le") if width == 2 else raw.decode("cp1252", errors="replace")
        return text, at + 2 + count * width

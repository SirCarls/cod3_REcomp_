"""A Windows shortcut (.lnk) to a game, made with Windows' own ShellLink object. [portable-1221] 2026-12-22

It was made through PowerShell, which keeps caches of its own in the user's profile. The shortcut also holds the way
from its own folder to the game, so it still finds the game after the whole folder was moved; and no folder to start
in, because the games find their files from the folder their program is in."""
from __future__ import annotations

import ctypes
import os
import uuid
from ctypes import c_int, c_long, c_ulong, c_void_p, c_wchar_p
from pathlib import Path

from .common import UNDER_WINE

SHELL_LINK_CLASS = uuid.UUID("00021401-0000-0000-c000-000000000046")
SHELL_LINK = uuid.UUID("000214f9-0000-0000-c000-000000000046")      # IShellLinkW
PERSIST_FILE = uuid.UUID("0000010b-0000-0000-c000-000000000046")    # IPersistFile
IN_THIS_PROCESS = 1
ON_ONE_THREAD = 2   # how the Shell's own objects want COM started
# Where each function is in its interface's table (shobjidl_core.h, objidl.h).
QUERY_INTERFACE, RELEASE = 0, 2
SET_RELATIVE_PATH, SET_PATH = 18, 20
SAVE = 6


class _ComObject:
    """One interface of a COM object; let go of at the end of a `with`."""

    def __init__(self, pointer: c_void_p) -> None:
        self._pointer = pointer

    def call(self, index: int, argument_types: tuple, *arguments) -> None:
        """Calls the interface's function number `index`; an OSError when it fails."""
        table = ctypes.cast(self._pointer, ctypes.POINTER(ctypes.POINTER(c_void_p)))[0]
        function = ctypes.WINFUNCTYPE(c_long, c_void_p, *argument_types)(table[index])
        _check(function(self._pointer, *arguments))

    def interface(self, wanted: uuid.UUID) -> "_ComObject":
        found = c_void_p()
        self.call(QUERY_INTERFACE, (c_void_p, c_void_p), _guid(wanted), ctypes.byref(found))
        return _ComObject(found)

    def __enter__(self) -> "_ComObject":
        return self

    def __exit__(self, *exc) -> None:
        table = ctypes.cast(self._pointer, ctypes.POINTER(ctypes.POINTER(c_void_p)))[0]
        ctypes.WINFUNCTYPE(c_ulong, c_void_p)(table[RELEASE])(self._pointer)


def _guid(value: uuid.UUID):
    return ctypes.create_string_buffer(value.bytes_le, 16)


def _check(result: int) -> None:
    if result < 0:
        raise OSError(f"Windows' shortcut maker answered 0x{result & 0xFFFFFFFF:08X}")


def create(target: Path, link: Path) -> None:
    """Writes the shortcut file `link` to the program `target` (both with their full paths); replaces an old one."""
    ole32 = ctypes.WinDLL("ole32")
    started = ole32.CoInitializeEx(None, ON_ONE_THREAD) >= 0   # refused where this thread has it another way
    try:
        made = c_void_p()
        _check(c_long(ole32.CoCreateInstance(_guid(SHELL_LINK_CLASS), None, IN_THIS_PROCESS, _guid(SHELL_LINK),
                                             ctypes.byref(made))).value)
        with _ComObject(made) as shortcut:
            shortcut.call(SET_PATH, (c_wchar_p,), str(target))
            same_drive = os.path.splitdrive(target)[0].lower() == os.path.splitdrive(link)[0].lower()
            if same_drive and not UNDER_WINE:   # Wine 9.0 takes the shortcut's own path for the program's here
                shortcut.call(SET_RELATIVE_PATH, (c_wchar_p, c_ulong), str(link), 0)
            with shortcut.interface(PERSIST_FILE) as file:
                file.call(SAVE, (c_wchar_p, c_int), str(link), 1)
    finally:
        if started:
            ole32.CoUninitialize()


__all__ = ["create"]

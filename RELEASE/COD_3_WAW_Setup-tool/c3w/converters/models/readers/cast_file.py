"""Reads the structure of a .cast file: nodes inside nodes, each with named values. What the nodes mean is
cast_reader.py's job. Written from the format as its author publishes it (dtzxporter/cast;
docs/formats/camos_and_arms.md, "Sources")."""
from __future__ import annotations

import struct
from typing import Dict, List, Optional

from ...byte_cursor import ByteCursor
from ...errors import ConversionError


class CastNode:
    """One node of a .cast file, with its named values and the nodes inside it."""

    def __init__(self, kind: bytes, own_hash: int) -> None:
        self.kind = kind                          # its four letters: b"mesh", b"bone", ...
        self.own_hash = own_hash                  # other nodes point at it with this number
        self.values: Dict[str, tuple] = {}        # name -> its numbers, vectors one after the other
        self.texts: Dict[str, str] = {}
        self.children: List["CastNode"] = []

    def number(self, name: str, otherwise=None):
        """The first number of a value."""
        return self.values[name][0] if self.values.get(name) else otherwise

    def whole_numbers(self, name: str) -> tuple:
        """A value that counts or points at something. A damaged file can say that it holds fractions."""
        numbers = self.values.get(name, ())
        if not all(isinstance(number, int) for number in numbers):
            raise ConversionError(f"a .cast value '{name}' that is no whole number")
        return numbers

    def whole_number(self, name: str, otherwise: int) -> int:
        return (self.whole_numbers(name) or (otherwise,))[0]

    def children_of(self, kind: bytes) -> List["CastNode"]:
        return [child for child in self.children if child.kind == kind]

    def child_with(self, own_hash: Optional[int]) -> Optional["CastNode"]:
        return next((child for child in self.children if child.own_hash == own_hash), None)


class CastFile:
    """Reads the structure of a .cast file: nodes inside nodes."""
    MAGIC = b"cast"
    HEADER_BYTES, NODE_HEADER_BYTES = 16, 24
    # A value's kind -> (how one number is stored, numbers in one element)
    NUMBERS = {b"b\0": ("B", 1), b"h\0": ("H", 1), b"i\0": ("I", 1), b"l\0": ("Q", 1), b"f\0": ("f", 1),
               b"d\0": ("d", 1), b"2v": ("f", 2), b"3v": ("f", 3), b"4v": ("f", 4)}
    TEXT = b"s\0"
    DEEPEST = 32

    def __init__(self, data: bytes) -> None:
        self._cursor = ByteCursor(data, "a .cast file")
        _magic, _version, root_count, _flags = self._cursor.unpack("<4sIII", 0)
        self.roots: List[CastNode] = []
        at = self.HEADER_BYTES
        while len(self.roots) < root_count and at < len(data):
            node, at = self._node(at, len(data), 0)
            self.roots.append(node)

    def _node(self, at: int, room_until: int, depth: int):
        """room_until: where the node around it ends. If a node could reach behind that, what lies there would be read
        again for every node around it, and a small file could keep the tool busy for hours."""
        kind, size, own_hash, value_count, child_count = self._cursor.unpack("<4sIQII", at)
        end = at + size
        if size < self.NODE_HEADER_BYTES or end > room_until or depth > self.DEEPEST:
            raise ConversionError("a .cast node of the wrong size")
        node = CastNode(kind, own_hash)
        at += self.NODE_HEADER_BYTES
        for _ in range(value_count):
            at = self._value(node, at, end)
        for _ in range(child_count):
            if at >= end:
                raise ConversionError("a .cast node that ends inside its children")
            child, at = self._node(at, end, depth + 1)
            node.children.append(child)
        return node, end

    def _value(self, node: CastNode, at: int, room_until: int) -> int:
        """Puts it into the node and gives where the next one starts."""
        kind, name_bytes, count = self._cursor.unpack("<2sHI", at)
        at += 8
        name = self._cursor.take(at, name_bytes).decode("utf-8", errors="replace")
        at += name_bytes
        if kind == self.TEXT:
            for _ in range(count):                       # the first text of a list is the one kept
                end = self._cursor.data.find(b"\0", at, room_until)
                if end < 0:
                    raise ConversionError("a .cast text without an end")
                node.texts.setdefault(name, self._cursor.data[at:end].decode("utf-8", errors="replace"))
                at = end + 1
            return at
        if kind not in self.NUMBERS:
            raise ConversionError(f"a .cast value of kind {kind!r}")
        letter, numbers = self.NUMBERS[kind]
        layout = f"<{count * numbers}{letter}"
        if at + struct.calcsize(layout) > room_until:
            raise ConversionError("a .cast node that ends inside its values")
        node.values[name] = self._cursor.unpack(layout, at)
        return at + struct.calcsize(layout)

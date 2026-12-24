"""Where the few numbers this reader needs sit inside one of the game's own structures."""
from __future__ import annotations

import struct
from collections import namedtuple
from typing import Any, Callable, Dict, Tuple, Union

from ...byte_stream import ByteStream


class StructLayout:
    """A field is (where it starts, its layout as struct writes it), or, for a row of smaller structures, (where it
    starts, their layout, how many)."""

    def __init__(self, size: int, **fields: Union[Tuple[int, str], Tuple[int, "StructLayout", int]]) -> None:
        """size: of the whole structure, in bytes."""
        self.size = size
        self.fields = fields
        self._has_nested = any(isinstance(item[1], StructLayout) for item in fields.values())
        self._result = namedtuple("Struct", tuple(fields.keys())) if fields else None
        self._compiled: Dict[str, Callable[[bytes, int], Any]] = {}

    @classmethod
    def from_table(cls, table: dict) -> "StructLayout":
        """table: as tables/fast_files.json has it."""
        return cls(table["size"], **{
            name: (start, cls.from_table(numbers) if isinstance(numbers, dict) else numbers, *how_many)
            for name, (start, numbers, *how_many) in table["fields"].items()})

    def has(self, field: str) -> bool:
        return field in self.fields

    def offset(self, field: str) -> int:
        """Where in the structure the field starts."""
        return self.fields[field][0]

    def read(self, stream: ByteStream) -> Any:
        """The next structure of this kind, its fields by name. A field of several numbers is a tuple, one of several
        structures a list."""
        data = stream.bytes(self.size)
        reader = self._compiled.get(stream.byte_order)
        if reader is None:
            reader = self._compile(stream.byte_order)
            self._compiled[stream.byte_order] = reader
        return reader(data, 0)

    def _in(self, data: bytes, start: int, byte_order: str) -> Any:
        reader = self._compiled.get(byte_order)
        if reader is None:
            reader = self._compile(byte_order)
            self._compiled[byte_order] = reader
        return reader(data, start)

    def _compile(self, byte_order: str) -> Callable[[bytes, int], Any]:
        result = self._result
        if result is None:
            return lambda _data, _start: None
        if not self._has_nested:
            # Precompile a single struct.Struct with padding when fields are non-overlapping and in order.
            ordered = sorted(self.fields.items(), key=lambda kv: kv[1][0])
            pos = 0
            fmt_parts = [byte_order]
            arities = []
            can_pack = True
            for _name, (offset, layout, *_) in ordered:
                if offset < pos:
                    can_pack = False
                    break
                if offset > pos:
                    fmt_parts.append(f"{offset - pos}x")
                sub = struct.Struct(byte_order + layout)
                fmt_parts.append(layout)
                arities.append(len(struct.unpack(byte_order + layout, bytes(sub.size))))
                pos = offset + sub.size
            if can_pack and pos <= self.size:
                if pos < self.size:
                    fmt_parts.append(f"{self.size - pos}x")
                unpack_all = struct.Struct("".join(fmt_parts)).unpack_from
                names_order = tuple(name for name, _ in ordered)
                orig_names = tuple(self.fields.keys())
                remap = names_order != orig_names
                if all(a == 1 for a in arities) and not remap:
                    return lambda data, start, u=unpack_all, r=result: r._make(u(data, start))
                if not remap:
                    slices = []
                    cur = 0
                    for a in arities:
                        slices.append((cur, a))
                        cur += a

                    def reader_grouped(data: bytes, start: int, u=unpack_all, sl=slices, r=result):
                        vals = u(data, start)
                        return r._make(vals[i] if a == 1 else vals[i:i + a] for i, a in sl)

                    return reader_grouped

        specs = []
        for _name, (offset, layout, *count) in self.fields.items():
            if isinstance(layout, StructLayout):
                specs.append((True, offset, layout, count[0], layout.size))
            else:
                sub = struct.Struct(byte_order + layout)
                is_single = len(struct.unpack(byte_order + layout, bytes(sub.size))) == 1
                specs.append((False, offset, sub.unpack_from, is_single, 0))

        def reader_general(data: bytes, start: int, sp=tuple(specs), bo=byte_order, r=result):
            out = []
            for is_sub, offset, fn, extra, step in sp:
                if is_sub:
                    out.append([fn._in(data, start + offset + n * step, bo) for n in range(extra)])
                else:
                    nums = fn(data, start + offset)
                    out.append(nums[0] if extra else nums)
            return r._make(out)

        return reader_general

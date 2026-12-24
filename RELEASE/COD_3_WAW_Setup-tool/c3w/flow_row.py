"""A row of buttons that takes more rows when the page is too narrow for one."""
from __future__ import annotations

from tkinter import ttk
from typing import List, Optional

from .scaling import px


class FlowRow:
    """Places the children of `frame`. It is found again there as `frame.c3w_flow`; a child with `c3w_flow_skip` is left out.

    Each row is a frame of its own, so a long button doesn't push apart the ones above it."""
    BETWEEN_ROWS = 4

    def __init__(self, frame, gap: int) -> None:
        self._frame = frame
        self._gap = gap
        self._shape: Optional[tuple] = None
        self._rows: List[ttk.Frame] = []
        for child in frame.pack_slaves():
            child.pack_forget()
        frame.c3w_flow = self

    def least(self) -> int:
        return max((child.winfo_reqwidth() for child in self._children()), default=0)

    def natural(self) -> int:
        widths = [child.winfo_reqwidth() for child in self._children()]
        return sum(widths) + px(self._gap) * max(0, len(widths) - 1)

    def place_again(self) -> None:
        """After its children were replaced."""
        self._shape = None
        self.place(None)

    def place(self, room: Optional[int]) -> bool:
        """In rows no wider than `room` (None: one row). Whether that changed anything."""
        rows = self._sorted_into_rows(room)
        shape = tuple(len(row) for row in rows)
        if shape == self._shape:
            return False
        self._shape = shape
        old, self._rows = self._rows, []
        for number, members in enumerate(rows):
            row = ttk.Frame(self._frame, style=str(self._frame.cget("style")))
            row.c3w_flow_skip = True
            row.grid(row=number, column=0, sticky="w", pady=(px(self.BETWEEN_ROWS) if number else 0, 0))
            self._rows.append(row)
            for place, child in enumerate(members):
                child.pack(in_=row, side="left", padx=(px(self._gap) if place else 0, 0), pady=0)
                child.lift(row)
        for row in old:
            row.destroy()
        return True

    def _sorted_into_rows(self, room: Optional[int]) -> List[list]:
        rows: List[list] = []
        used = 0
        for child in self._children():
            wide = child.winfo_reqwidth()
            if rows and (room is None or used + px(self._gap) + wide <= room):
                rows[-1].append(child)
                used += px(self._gap) + wide
            else:
                rows.append([child])
                used = wide
        return rows

    def _children(self) -> list:
        """In the order they were made. (Tk's own list is in the order they lie on each other.)"""
        return [child for child in self._frame.children.values() if not getattr(child, "c3w_flow_skip", False)]

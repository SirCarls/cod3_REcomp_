"""Fits what stands on a page to the page's width, whatever the window's size, the desktop's scaling or the language.

Every part of a page says how wide it would like to be and how narrow it can get: a text wraps, a field shows fewer letters, a
row of buttons takes more rows. PageFit shares the room out between them, from the page down to its smallest parts. In a
wide window everything has the size its page gave it."""
from __future__ import annotations

import tkinter.font as tkfont
from tkinter import ttk
from typing import Dict, List, Tuple

from .drop_down import DropDownList
from .flow_row import FlowRow
from .scaling import px
from .text_wrap import TextWrap


class PageFit:
    """Shares one page's width out among everything that stands on it."""

    def __init__(self, page) -> None:
        self._page = page
        self._look = Look(page)

    def fit(self, room: int) -> bool:
        """Whether anything on the page changed its size."""
        return PartMaker(self._look).part(self._page).give(room)

    def measure_again(self) -> None:
        """The fonts may have changed. (Measuring is most of the work, so a window being dragged reuses it.)"""
        self._look = Look(self._page)


class Look:
    """What the look of a kind of widget adds around its text, and how wide its font writes."""

    def __init__(self, page) -> None:
        self._page = page
        self._fonts: Dict[str, tkfont.Font] = {}
        self._around: Dict[str, int] = {}
        self._widths: Dict[Tuple[str, str], int] = {}

    def text_width(self, widget, text: str) -> int:
        """Of its longest line."""
        font = self._font_name(widget)
        if (font, text) not in self._widths:
            self._widths[font, text] = max(self._font(font).measure(line) for line in text.split("\n"))
        return self._widths[font, text]

    def around_text(self, widget) -> int:
        """The width of the same widget without a text: its box, borders and paddings."""
        style = TextWrap.page_style(widget)
        if style not in self._around:
            sample = type(widget)(self._page, style=style)
            self._around[style] = sample.winfo_reqwidth()
            sample.destroy()
        return self._around[style]

    @staticmethod
    def _font_name(widget) -> str:
        own = str(widget.cget("font")) if "font" in widget.keys() else ""
        return own or str(ttk.Style(widget).lookup(TextWrap.page_style(widget), "font")) or "TkDefaultFont"

    def _font(self, name: str) -> tkfont.Font:
        if name not in self._fonts:
            # A named font as it is: a copy takes the size the system reports, which can be a point off.
            named = name in tkfont.names(self._page)
            self._fonts[name] = tkfont.Font(self._page, name=name, exists=True) if named else tkfont.Font(self._page, font=name)
        return self._fonts[name]


class Part:
    """One that keeps its size: a button, a picture."""

    def __init__(self, widget) -> None:
        self.widget = widget
        self.least = self.natural = widget.winfo_reqwidth()

    def give(self, room: int) -> bool:
        """Takes the width it is given, `least` at least. Whether its size changed."""
        return False


class TextPart(Part):
    """A text: it wraps when the page gets narrower."""
    KINDS = frozenset({"TLabel", "TCheckbutton", "TRadiobutton"})
    NARROWEST = 110
    LONGEST_WORD = 200           # a longer one (a folder's path) is broken in two

    @staticmethod
    def can_wrap(widget) -> bool:
        """Not a picture, and not one with a width its page set. One that is still empty can: its text may come later."""
        return not str(widget.cget("image")) and not str(widget.cget("width"))

    def __init__(self, widget, look: Look) -> None:
        super().__init__(widget)
        self._wrap = TextWrap(widget)
        self._around = look.around_text(widget)
        text = str(widget.cget("text"))
        if text:
            self._line = look.text_width(widget, text)
            word = look.text_width(widget, "\n".join(text.split()) or " ")
        else:
            self._line = 0
            word = look.text_width(widget, " ")
        self._narrowest = max(px(self.NARROWEST), min(word, px(self.LONGEST_WORD)))
        self._limit = self._wrap.limit()
        self.natural = self._around + min(self._line, self._limit or self._line)
        self.least = min(self.natural, self._around + self._narrowest)

    def give(self, room: int) -> bool:
        room -= self._around
        if self._limit is None and self._line <= room:
            return self._wrap.set_width(0)
        return self._wrap.set_width(max(self._narrowest, min(room, self._limit or room)))


class FieldPart(Part):
    """A field, a drop-down or a list: it shows fewer letters when there is less room."""
    KINDS = frozenset({"TEntry", "TCombobox", "TSpinbox", "Listbox"})
    FEWEST_LETTERS = 9

    def __init__(self, widget, look: Look) -> None:
        super().__init__(widget)
        self._letter = max(1, look.text_width(widget, "0"))
        now = int(widget.cget("width"))
        if now != getattr(widget, "c3w_fitted_letters", None):
            widget.c3w_letters = now                 # what its page wants; not a width given here
        self._letters = widget.c3w_letters
        self._around = self.natural - now * self._letter
        self.natural = self._around + self._letters * self._letter
        self.least = self._around + min(self._letters, self.FEWEST_LETTERS) * self._letter
        if widget.winfo_class() == "TCombobox":
            DropDownList.of(widget)

    def give(self, room: int) -> bool:
        fit = max(min(self._letters, self.FEWEST_LETTERS), min(self._letters, (room - self._around) // self._letter))
        self.widget.c3w_fitted_letters = fit
        if fit == int(self.widget.cget("width")):
            return False
        self.widget.configure(width=fit)
        return True


class FlowPart(Part):
    """A row of buttons that goes on in a new row when it's full."""

    def __init__(self, widget) -> None:
        super().__init__(widget)
        self.least, self.natural = widget.c3w_flow.least(), widget.c3w_flow.natural()

    def give(self, room: int) -> bool:
        return self.widget.c3w_flow.place(room)


class Columns:
    """The least and the natural widths of things side by side, and how they share a room."""

    def __init__(self, count: int) -> None:
        self.least = [0] * count
        self.natural = [0] * count

    def need(self, first: int, count: int, least: int, natural: int) -> None:
        for widths, wanted in ((self.least, least), (self.natural, natural)):
            missing = wanted - sum(widths[first:first + count])
            if missing > 0:
                widths[first + count - 1] += missing

    def shared(self, room: int) -> List[int]:
        least, natural = sum(self.least), sum(self.natural)
        if natural <= room or natural <= least:
            return list(self.natural)
        part = max(0.0, (room - least) / (natural - least))
        return [low + int((high - low) * part) for low, high in zip(self.least, self.natural)]


class BoxPart(Part):
    """A frame. `_children`: each part in it, with the free space beside it."""
    KINDS = frozenset({"TFrame", "Frame", "TLabelframe"})

    def __init__(self, widget) -> None:
        super().__init__(widget)
        self._own_space = self._padding()

    def _padding(self) -> int:
        if isinstance(self.widget, ttk.Widget):
            sides = [self.widget.winfo_fpixels(str(side))
                     for side in self.widget.tk.splitlist(self.widget.cget("padding"))]
            return int(sides[0] + sides[min(2, len(sides) - 1)] if len(sides) != 2 else 2 * sides[0]) if sides else 0
        edge = sum(self.widget.winfo_fpixels(str(self.widget.cget(name))) for name in ("bd", "highlightthickness"))
        return int(2 * (edge + self.widget.winfo_fpixels(str(self.widget.cget("padx")))))

    def _beside(self, info: dict) -> int:
        """The free space left and right of a child, together."""
        pad = info["padx"]
        sides = pad if isinstance(pad, tuple) else (pad, pad)
        return int(sum(self.widget.winfo_fpixels(str(side)) for side in sides) +
                   2 * self.widget.winfo_fpixels(str(info["ipadx"])))


class LabelColumns:
    """The widths a page asks for its columns, so that the fields of all its sections begin at one line. That is for looks:
    when a section has too little room for it, it goes without."""

    def __init__(self, grid) -> None:
        self._grid = grid
        if not hasattr(grid, "c3w_column_wishes"):
            grid.c3w_column_wishes = {}                 # column: (asked for, set here)

    def wish(self, column: int) -> int:
        now = int(self._grid.tk.call("grid", "columnconfigure", self._grid, column, "-minsize"))
        asked, set_here = self._grid.c3w_column_wishes.get(column, (now, now))
        return asked if now == set_here else now        # anything else is a new wish of the page

    def follow(self, wishes: List[int], heeded: bool) -> bool:
        changed = False
        for column, asked in enumerate(wishes):
            width = asked if heeded else 0
            if asked and width != int(self._grid.tk.call("grid", "columnconfigure", self._grid, column, "-minsize")):
                self._grid.columnconfigure(column, minsize=width)
                changed = True
            self._grid.c3w_column_wishes[column] = (asked, width)
        return changed


class GridPart(BoxPart):
    """A frame laid out as a table: its columns share the width."""

    def __init__(self, widget, maker: "PartMaker") -> None:
        super().__init__(widget)
        self._children: List[Tuple[Part, int, int, int]] = []        # part, space beside it, first column, columns
        for child in widget.grid_slaves():
            info = child.grid_info()
            self._children.append((maker.part(child), self._beside(info), int(info["column"]),
                                   int(info["columnspan"])))
        count = max(first + columns for _, _, first, columns in self._children)
        self._labels = LabelColumns(widget)
        self._wishes = [self._labels.wish(number) for number in range(count)]
        self._as_asked, self._tight = self._measured(self._wishes), self._measured([0] * count)
        self.least = self._own_space + sum(self._tight.least)
        self.natural = self._own_space + sum(self._as_asked.natural)

    def _measured(self, wishes: List[int]) -> Columns:
        columns = Columns(len(wishes))
        for number, width in enumerate(wishes):
            columns.need(number, 1, width, width)
        for part, beside, first, count in sorted(self._children, key=lambda child: child[3]):
            columns.need(first, count, part.least + beside, part.natural + beside)
        return columns

    def give(self, room: int) -> bool:
        room -= self._own_space
        as_asked = room >= sum(self._as_asked.least)
        widths = (self._as_asked if as_asked else self._tight).shared(room)
        spare = max(0, room - sum(widths))
        changed = self._labels.follow(self._wishes, as_asked)
        for part, beside, first, count in self._children:
            changed = part.give(sum(widths[first:first + count]) + spare - beside) or changed
        return changed


class PackedPart(BoxPart):
    """A row of things that keep their size (buttons, boxes) becomes a FlowRow the first time it has too little room."""
    SIDEWAYS = ("left", "right")
    GAP = 6                      # between buttons, as widgets.button_row() has it

    def __init__(self, widget, maker: "PartMaker") -> None:
        super().__init__(widget)
        self._can_flow = all(child.pack_info()["side"] == "left" and not int(child.pack_info()["expand"])
                             for child in widget.pack_slaves())
        self._children: List[Tuple[Part, int, int]] = []       # part, space beside it, its column (-1: takes a row)
        sideways = 0
        for child in widget.pack_slaves():
            info = child.pack_info()
            in_a_row = info["side"] in self.SIDEWAYS
            self._children.append((maker.part(child), self._beside(info), sideways if in_a_row else -1))
            sideways += in_a_row
        self._columns = Columns(sideways)
        self.least = self.natural = 0
        for part, beside, column in self._children:
            if column >= 0:
                self._columns.need(column, 1, part.least + beside, part.natural + beside)
            before = slice(0, column + 1) if column >= 0 else slice(0, self._columns_before(part))
            own = 0 if column >= 0 else 1
            self.least = max(self.least, sum(self._columns.least[before]) + own * (part.least + beside))
            self.natural = max(self.natural, sum(self._columns.natural[before]) + own * (part.natural + beside))
        self._one_row = self.least
        if self._can_flow:
            self.least = max(self._columns.least)
        self.least += self._own_space
        self.natural += self._own_space

    def _columns_before(self, wanted: Part) -> int:
        """How many children stood beside each other before `wanted` took the rest of the room."""
        count = 0
        for part, _, column in self._children:
            if part is wanted:
                break
            count += column >= 0
        return count

    def give(self, room: int) -> bool:
        room -= self._own_space
        if self._can_flow and room < self._one_row:
            return FlowRow(self.widget, self.GAP).place(room)
        widths = self._columns.shared(room)
        spare = max(0, room - sum(widths))
        changed = False
        for part, beside, column in self._children:
            if column >= 0:
                own = widths[column] + spare
            else:
                own = room - sum(widths[:self._columns_before(part)])
            changed = part.give(own - beside) or changed
        return changed


class PartMaker:
    """Picks the kind of part that fits each widget on a page."""

    def __init__(self, look: Look) -> None:
        self._look = look

    def part(self, widget) -> Part:
        if hasattr(widget, "c3w_flow"):
            return FlowPart(widget)
        kind = widget.winfo_class()
        if kind in TextPart.KINDS and TextPart.can_wrap(widget):
            return TextPart(widget, self._look)
        if kind in FieldPart.KINDS:
            return FieldPart(widget, self._look)
        if kind in BoxPart.KINDS:
            return self._box(widget)
        return Part(widget)

    def _box(self, widget) -> Part:
        if not int(widget.tk.call("pack", "propagate", widget)):
            return Part(widget)                      # it has the size its page set
        if widget.pack_slaves():
            return PackedPart(widget, self)
        if widget.grid_slaves():
            return GridPart(widget, self)
        return Part(widget)

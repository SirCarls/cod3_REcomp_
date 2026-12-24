#!/usr/bin/env python3
"""Makes the title fonts of the setup tool's pages out of Google Fonts' own files, which hold every weight.

    python3 tools/fonts/make_title_fonts.py "Jost[wght].ttf" Jost-Bold.ttf
    python3 tools/fonts/make_title_fonts.py --tall-figures "Baskervville[wght].ttf" Baskervville-Bold.ttf
    python3 tools/fonts/make_title_fonts.py --regular "Gelasio[wght].ttf" Gelasio-Regular.ttf

Google Fonts' ready-made files leave out the letters of Polish, Czech and Russian; this one keeps every European letter the
font has. Nothing is drawn or changed. --tall-figures: the font's own figures as tall as its capitals take the place of the
small ones it writes otherwise, which look lost among capitals; a program can't choose them in Tk. Needs fontTools; the tool
itself doesn't (the finished fonts lie in COD_3_WAW_Setup-tool/data/fonts/)."""
from __future__ import annotations

import argparse
from pathlib import Path

from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer


class TitleFont:
    """One weight taken out of a font file that holds them all."""
    REGULAR, BOLD = 400, 700
    KEPT = ("U+0020-007E,U+00A0-024F,U+0300-0304,U+0306-030C,U+0326-0328,"        # Latin, and the accents by themselves
            "U+0400-045F,U+0490,U+0491,"                                            # Cyrillic
            "U+1E9E,U+2013,U+2014,U+2018-201E,U+2026,U+20AC,U+2116")                # a capital sharp s, quotes, signs
    FEATURES = ["kern", "mark", "mkmk", "ccmp", "locl"]

    def __init__(self, source: Path, weight: int) -> None:
        self._font = instancer.instantiateVariableFont(TTFont(source), {"wght": weight}, updateFontNames=True)

    def use_tall_figures(self) -> None:
        letters = self._font["GSUB"].table
        tall = {}
        for feature in letters.FeatureList.FeatureRecord:
            if feature.FeatureTag == "lnum":
                for number in feature.Feature.LookupListIndex:
                    for part in letters.LookupList.Lookup[number].SubTable:
                        tall.update(getattr(part, "ExtSubTable", part).mapping)
        for table in self._font["cmap"].tables:
            for figure in range(ord("0"), ord("9") + 1):
                if figure in table.cmap:
                    table.cmap[figure] = tall.get(table.cmap[figure], table.cmap[figure])

    def save(self, target: Path) -> None:
        options = subset.Options()
        options.layout_features = self.FEATURES
        options.name_IDs = ["*"]
        keep = subset.Subsetter(options)
        keep.populate(unicodes=subset.parse_unicodes(self.KEPT))
        keep.subset(self._font)
        self._font.save(target)


if __name__ == "__main__":
    options = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    options.add_argument("--tall-figures", action="store_true")
    options.add_argument("--regular", action="store_true", help="the regular weight; without it the bold one")
    options.add_argument("source", type=Path)
    options.add_argument("target", type=Path)
    chosen = options.parse_args()
    font = TitleFont(chosen.source, TitleFont.REGULAR if chosen.regular else TitleFont.BOLD)
    if chosen.tall_figures:
        font.use_tall_figures()
    font.save(chosen.target)

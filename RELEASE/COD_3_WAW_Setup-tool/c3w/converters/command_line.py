"""Run the converters from a terminal:

    python -m c3w.converters camos  import  FOLDER_OR_FILE [FOLDER_OR_FILE ...]  GAME_FOLDER  [--every-picture]
    python -m c3w.converters gloves import  FOLDER_OR_FILE [FOLDER_OR_FILE ...]  GAME_FOLDER  [--every-model]
    python -m c3w.converters camos|gloves  list    GAME_FOLDER
    python -m c3w.converters camos|gloves  remove  GAME_FOLDER  ID [ID ...]
    python -m c3w.converters models list  FOLDER_OR_FILE [FOLDER_OR_FILE ...]

FOLDER_OR_FILE is the player's own copy: a pack, a game's folder, a folder of exported models, or one file.
GAME_FOLDER is where Call of Duty 3 was set up (the folder that holds data/cod3)."""
from __future__ import annotations

import argparse
import sys
from pathlib import Path
from typing import Iterable, List, Optional

from .asset_library import AssetLibrary
from .camos.camo_converter import CamoConverter
from .camos.camo_library import CamoLibrary
from .errors import ConversionError
from .gloves.arms_library import ArmsLibrary
from .gloves.glove_converter import GloveConverter
from .models.model_finder import ModelFinder
from .sources.source_index import SourceIndex


class Commands:
    """What can be done with one kind of asset. Every method returns the program's exit code."""
    KIND = HELP = ""

    def add_to(self, kinds) -> None:
        """Adds this kind's commands to the program's."""
        raise NotImplementedError

    @staticmethod
    def missing(paths: Iterable[Path]) -> bool:
        """Says which of these the player picked aren't there."""
        gone = [path for path in paths if not path.exists()]
        for path in gone:
            print(f"{path} does not exist", file=sys.stderr)
        return bool(gone)


class LibraryCommands(Commands):
    """Import, list and remove, for a kind of asset that has a folder of its own in the game."""
    LIBRARY = AssetLibrary

    def add_to(self, kinds) -> None:
        actions = kinds.add_parser(self.KIND, help=self.HELP).add_subparsers(dest="action", required=True)
        importing = actions.add_parser("import", help=f"make {self.KIND} from the player's own files")
        self.add_import_options(importing)
        importing.add_argument("game_folder", type=Path)
        importing.set_defaults(run=self.import_files)
        listing = actions.add_parser("list", help=f"list the {self.KIND} the game has")
        listing.add_argument("game_folder", type=Path)
        listing.set_defaults(run=self.list)
        removing = actions.add_parser("remove", help=f"remove {self.KIND} by id")
        removing.add_argument("game_folder", type=Path)
        removing.add_argument("ids", nargs="+")
        removing.set_defaults(run=self.remove)

    def add_import_options(self, importing: argparse.ArgumentParser) -> None:
        raise NotImplementedError

    def import_files(self, options) -> int:
        raise NotImplementedError

    def list(self, options) -> int:
        entries = self.LIBRARY.in_game_folder(options.game_folder).entries()
        print("\n".join(f"{entry.asset_id}  {entry.name}  ({entry.about})" for entry in entries)
              or f"no {self.KIND} yet")
        return 0

    def remove(self, options) -> int:
        library = self.LIBRARY.in_game_folder(options.game_folder)
        for asset_id in options.ids:
            library.remove(asset_id)
        library.save_index()
        return 0


class CamoCommands(LibraryCommands):
    KIND, HELP, LIBRARY = "camos", "camos for the guns", CamoLibrary

    def add_import_options(self, importing: argparse.ArgumentParser) -> None:
        importing.add_argument("sources", type=Path, nargs="+")
        importing.add_argument("--every-picture", action="store_true",
                               help="the folder holds only camos: take every picture, whatever its name")

    def import_files(self, options) -> int:
        if self.missing(options.sources):
            return 2
        every_picture = options.every_picture or all(source.is_file() for source in options.sources)
        converter = CamoConverter(CamoLibrary.in_game_folder(options.game_folder))
        return 0 if converter.convert(options.sources, every_picture, say=print).stored else 1


class GloveCommands(LibraryCommands):
    KIND, HELP, LIBRARY = "gloves", "first-person arms and gloves", ArmsLibrary

    def add_import_options(self, importing: argparse.ArgumentParser) -> None:
        importing.add_argument("sources", type=Path, nargs="+")
        importing.add_argument("--every-model", action="store_true",
                               help="open every model, not only those whose names say arms, hands or gloves")

    def import_files(self, options) -> int:
        if self.missing(options.sources):
            return 2
        converter = GloveConverter(ArmsLibrary.in_game_folder(options.game_folder))
        return 0 if converter.convert(options.sources, options.every_model, say=print).stored else 1


class ModelCommands(Commands):
    """Models are only read so far. A converter for them would get its commands here."""
    KIND, HELP = "models", "look at models (nothing is converted yet)"

    def add_to(self, kinds) -> None:
        actions = kinds.add_parser(self.KIND, help=self.HELP).add_subparsers(dest="action", required=True)
        listing = actions.add_parser("list", help="say what each model holds")
        listing.add_argument("sources", type=Path, nargs="+")
        listing.set_defaults(run=self.list)

    def list(self, options) -> int:
        if self.missing(options.sources):
            return 2
        finder, found_any = ModelFinder(), False
        for model in finder.find(SourceIndex(options.sources, ModelFinder.wants)):
            found_any = True
            try:
                print(f"{model.place}: {model.read().describe()}")
            except ConversionError as error:
                print(f"{model.place}: can't be read: {error}")
        for what, why in finder.refused:
            print(f"{what}: can't be read: {why}")
        return 0 if found_any else 1


class CommandLine:
    COMMANDS = (CamoCommands, GloveCommands, ModelCommands)

    def run(self, arguments: Optional[List[str]] = None) -> int:
        parser = argparse.ArgumentParser(prog="python -m c3w.converters", description=__doc__,
                                         formatter_class=argparse.RawDescriptionHelpFormatter)
        kinds = parser.add_subparsers(dest="kind", required=True)
        for commands in self.COMMANDS:
            commands().add_to(kinds)
        options = parser.parse_args(arguments)
        return options.run(options)


def main() -> int:
    return CommandLine().run()

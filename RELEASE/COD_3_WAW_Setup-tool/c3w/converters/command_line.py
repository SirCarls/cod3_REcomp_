"""Run the converters from a terminal:

    python -m c3w.converters all    import  FOLDER_OR_FILE [FOLDER_OR_FILE ...]  GAME_FOLDER
    python -m c3w.converters camos  import  FOLDER_OR_FILE [FOLDER_OR_FILE ...]  GAME_FOLDER  [--pack | --every-picture]
    python -m c3w.converters gloves import  FOLDER_OR_FILE [FOLDER_OR_FILE ...]  GAME_FOLDER  [--every-model]
    python -m c3w.converters camos|gloves  list    GAME_FOLDER
    python -m c3w.converters camos|gloves  remove  GAME_FOLDER  ID [ID ...]
    python -m c3w.converters models list  FOLDER_OR_FILE [FOLDER_OR_FILE ...]

"all" does what the setup tool's page does: it puts these places on the game's list, goes through the whole list, and
takes every camo and every pair of gloves it finds. The others are for one kind, with more to choose.

FOLDER_OR_FILE is the player's own copy: a pack (a folder, or a .zip, .rar or .7z of one), a game's folder, a folder of
exported models, or one file. GAME_FOLDER is where Call of Duty 3 was set up (the folder that holds data/cod3).
Files ending in .rar and .7z are opened with 7-Zip, which has to be installed for them.
--rippers FOLDER: the programs other people make for the games that keep their files locked (tables/rippers.json lists
them) are looked for in this folder and the folders in it."""
from __future__ import annotations

import argparse
import sys
from pathlib import Path
from typing import Iterable, List, Optional

from .asset_library import AssetLibrary
from .camos.camo_converter import CamoConverter
from .camos.camo_library import CamoLibrary
from .converter import Take
from .errors import ConversionError, ImportEnded
from .gloves.arms_library import ArmsLibrary
from .gloves.glove_converter import GloveConverter
from .models.model_finder import ModelFinder
from .one_press import OnePress
from .rippers.ripper_folders import RipperFolders
from .sources.archive_opener import ArchiveOpener
from .sources.dropped_place import DroppedPlace
from .sources.source_index import SourceIndex
from .sources.source_list import SourceList


class Commands:
    """What can be done with one kind of asset. Every method returns the program's exit code."""
    KIND = HELP = ""

    def add_to(self, kinds) -> None:
        """Adds this kind's commands to the program's."""
        raise NotImplementedError

    @staticmethod
    def add_rippers_option(importing: argparse.ArgumentParser) -> None:
        importing.add_argument("--rippers", type=Path, action="append", default=[], metavar="FOLDER",
                               help="where the rippers for locked games are; can be given more than once")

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
        self.add_rippers_option(importing)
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
        try:
            with self.LIBRARY.in_game_folder(options.game_folder).alone() as library:
                try:
                    for asset_id in options.ids:
                        library.remove(asset_id)
                finally:
                    library.save_index()
        except (ImportEnded, OSError) as error:
            print(f"not all could be removed: {error}", file=sys.stderr)
            return 1
        return 0


class AllCommands(Commands):
    """The command "all": gloves and camos of every place in one go."""
    KIND, HELP = "all", "camos and gloves together, as the setup tool's page does"

    def add_to(self, kinds) -> None:
        actions = kinds.add_parser(self.KIND, help=self.HELP).add_subparsers(dest="action", required=True)
        importing = actions.add_parser("import", help="add places to the game's list and take all they hold")
        importing.add_argument("sources", type=Path, nargs="*")
        self.add_rippers_option(importing)
        importing.add_argument("game_folder", type=Path)
        importing.set_defaults(run=self.import_files)

    def import_files(self, options) -> int:
        if self.missing(options.sources):
            return 2
        sources = SourceList.in_game_folder(options.game_folder)
        try:
            sources.add(DroppedPlace(source).real() or source.absolute() for source in options.sources)
        except OSError as error:
            print(f"the list of places can't be changed: {error}", file=sys.stderr)
            return 1
        one_press = OnePress(options.game_folder, get_ripper=RipperFolders(options.rippers).folder_of)
        report = one_press.run(sources, say=print)
        for place in sources.places():
            print(f"{place}: {report.of(place)}")
        return 0 if report.came_to_something or (report.unchanged and not report.tried) else 1


class CamoCommands(LibraryCommands):
    """The command "camos": import, list and remove camos."""
    KIND, HELP, LIBRARY = "camos", "camos for the guns", CamoLibrary

    def add_import_options(self, importing: argparse.ArgumentParser) -> None:
        importing.add_argument("sources", type=Path, nargs="+")
        which = importing.add_mutually_exclusive_group()
        which.add_argument("--pack", action="store_const", dest="take", const=Take.NAMED_OR_ALL,
                           help="a camo pack: when none of its names says which pictures are camos, take them all")
        which.add_argument("--every-picture", action="store_const", dest="take", const=Take.ALL,
                           help="take every picture, whatever its name")

    def import_files(self, options) -> int:
        if self.missing(options.sources):
            return 2
        all_files = all(source.is_file() for source in options.sources)       # pictures or packs, picked by hand
        take = options.take or (Take.NAMED_OR_ALL if all_files else Take.NAMED)
        converter = CamoConverter(CamoLibrary.in_game_folder(options.game_folder),
                                  get_ripper=RipperFolders(options.rippers).folder_of)
        return 0 if converter.convert(options.sources, take, say=print).came_to_something else 1


class GloveCommands(LibraryCommands):
    """The command "gloves": import, list and remove first-person arms."""
    KIND, HELP, LIBRARY = "gloves", "first-person arms and gloves", ArmsLibrary

    def add_import_options(self, importing: argparse.ArgumentParser) -> None:
        importing.add_argument("sources", type=Path, nargs="+")
        importing.add_argument("--every-model", action="store_const", dest="take", const=Take.ALL, default=Take.NAMED,
                               help="open every model, not only those whose names say arms, hands or gloves")

    def import_files(self, options) -> int:
        if self.missing(options.sources):
            return 2
        converter = GloveConverter(ArmsLibrary.in_game_folder(options.game_folder),
                                   get_ripper=RipperFolders(options.rippers).folder_of)
        return 0 if converter.convert(options.sources, options.take, say=print).came_to_something else 1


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
        with ArchiveOpener() as archives:
            for model in finder.find(SourceIndex(options.sources, ModelFinder.wants, archives=archives)):
                found_any = True
                try:
                    print(f"{model.place}: {model.read().describe()}")
                except ConversionError as error:
                    print(f"{model.place}: can't be read: {error}")
        for what, why in finder.refused:
            print(f"{what}: can't be read: {why}")
        return 0 if found_any else 1


class CommandLine:
    """Runs the converters from a terminal: finds the command that is meant and starts it."""
    COMMANDS = (AllCommands, CamoCommands, GloveCommands, ModelCommands)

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

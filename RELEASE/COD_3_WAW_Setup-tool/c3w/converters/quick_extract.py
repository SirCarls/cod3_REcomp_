"""Fast hash-based discovery, deduplication, and single-pass extraction of camos and first-person arms.

    python3 -m c3w.converters.quick_extract <game_folder> <source>... [--hash] [--dry-run]

Nothing here hard-codes disc checksums or machine-specific paths: every decision comes from file bytes, fast
content hashes (or full SHA-256/SHA-1 with --hash), Xbox 360 title IDs matched against tables/fast_files.json and
tables/games.json, and archive listings. Cache and hash reports stay inside <game_folder>/camo_look/.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import posixpath
import sys
import zipfile
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple

from ..seven_zip import SevenZip, SevenZipError
from .camos.camo_converter import CamoConverter
from .camos.camo_library import CamoLibrary
from .format_tables import FormatTables
from .gloves.arms_library import ArmsLibrary
from .gloves.glove_converter import GloveConverter
from .opened_places import OpenedPlaces
from .sources.disc_image_source import DiscImageSource
from .sources.disc_images.disc_images import DiscImages
from .sources.disc_images.xbox_package import MAGICS as STFS_MAGICS, PackageLabel
from .sources.file_holder import FileHolder
from .sources.known_games import KnownGames
from .rippers.ripper_list import RipperList
from .sources.source_list import SourceList, SourceStamp
from .sources.title_updates import TitleUpdates

FAST_CHUNK = 4 * 1024 * 1024
HASH_REPORT_FILE = ("camo_look", "disc_hashes.json")


@dataclass
class DiscoveredSource:
    path: str
    kind: str                 # "iso", "archive", "folder"
    size: int
    fast_hash: str
    sha1: str = ""
    sha256: str = ""
    title_id: str = ""
    title_name: str = ""
    action: str = "extract"   # "extract" or "skip"
    reason: str = ""


def supported_xbox_title_ids() -> frozenset:
    """Xbox 360 title IDs that both fast_files.json has a layout for and games.json marks directly readable."""
    table = FormatTables.read("fast_files")
    result = set()
    for row in table.get("games", ()):
        num = str(row.get("title_number", "")).lower()
        if not num:
            continue
        known = KnownGames.with_number(num)
        if known is None or known.gives("gloves") or known.gives("camos"):
            result.add(num)
    return frozenset(result)


def fast_file_hash(path: Path, chunk_size: int = FAST_CHUNK) -> str:
    """Deterministic fingerprint from file size + head, middle, and tail chunks (milliseconds per 8 GB ISO)."""
    size = path.stat().st_size
    digest = hashlib.sha256(f"{size}:".encode())
    with path.open("rb") as handle:
        if size <= chunk_size * 3:
            while chunk := handle.read(chunk_size):
                digest.update(chunk)
        else:
            for offset in (0, (size - chunk_size) // 2, size - chunk_size):
                handle.seek(offset)
                digest.update(handle.read(chunk_size))
    return digest.hexdigest()


def full_file_hashes(path: Path, chunk_size: int = 16 * 1024 * 1024) -> Tuple[str, str]:
    """(sha1, sha256) of a whole file."""
    sha1, sha256 = hashlib.sha1(), hashlib.sha256()
    with path.open("rb") as handle:
        while chunk := handle.read(chunk_size):
            sha1.update(chunk)
            sha256.update(chunk)
    return sha1.hexdigest(), sha256.hexdigest()


def peek_xbox_title(path: Path) -> Tuple[str, str]:
    """(title_id, title_name) for an Xbox 360 ISO/package, or ('', '') if not one."""
    try:
        with path.open("rb") as handle:
            kind = DiscImages.kind_of(handle)
            if kind is None:
                return "", ""
            files = kind.files(handle)
            title = kind.title(handle, files)
            if title is None:
                return "", ""
            known = KnownGames.with_number(title.game)
            return title.game.lower(), known.title if known else f"Xbox 360 {title.game}"
    except (OSError, ValueError):
        return "", ""


def _archive_members(path: Path, get_seven_zip: Callable[[], Optional[SevenZip]]) -> Optional[List[Tuple[str, int]]]:
    """Lists (basename_lower, size) for .zip or .7z/.rar without unpacking; None if unavailable."""
    suffix = path.suffix.lower()
    if suffix == ".zip":
        try:
            with zipfile.ZipFile(path) as zf:
                return [(posixpath.basename(info.filename.replace("\\", "/")).lower(), info.file_size)
                        for info in zf.infolist() if not info.is_dir()]
        except (OSError, zipfile.BadZipFile):
            return None
    if suffix in (".7z", ".rar"):
        seven_zip = get_seven_zip()
        if seven_zip is None:
            return None
        try:
            opened = seven_zip.open(path)
            return [(posixpath.basename(entry.name.replace("\\", "/")).lower(), entry.size)
                    for entry in opened.entries]
        except (OSError, SevenZipError):
            return None
    return None


def _zip_package_titles(path: Path) -> Optional[List[Tuple[str, str]]]:
    """For a .zip holding only Xbox 360 STFS packages (and optional .txt notes), return [(title_id, kind), ...].
    Reads only PackageLabel.SIZE (941 bytes) per member. Returns None if it holds any other file."""
    if path.suffix.lower() != ".zip":
        return None
    try:
        with zipfile.ZipFile(path) as zf:
            members = [info for info in zf.infolist() if not info.is_dir()]
            if not members:
                return None
            found: List[Tuple[str, str]] = []
            for info in members:
                name_low = info.filename.lower()
                if name_low.endswith((".txt", ".nfo", ".md")):
                    continue
                if info.file_size < PackageLabel.SIZE:
                    return None
                with zf.open(info) as member:
                    head = member.read(PackageLabel.SIZE)
                if not head.startswith(STFS_MAGICS):
                    return None
                label = PackageLabel(head)
                found.append((label.title.game.lower(), label.kind))
            return found or None
    except Exception:
        return None


def _is_skipped_dir(name: str) -> bool:
    low = name.lower()
    return low.startswith(".") or low in ("$recycle.bin", "system volume information", "camo_look")


class QuickExtract:
    """Scans, hashes, deduplicates, and extracts camos/arms from supported sources in one shared pass."""

    ISO_ENDINGS = DiscImageSource.ENDINGS
    ARCHIVE_ENDINGS = (".7z", ".zip", ".rar")

    def __init__(self, game_folder: Path,
                 get_seven_zip: Callable[[], Optional[SevenZip]] = SevenZip.installed,
                 get_ripper=None, include_all_layouts: bool = False) -> None:
        self.game_folder = Path(game_folder)
        self._get_seven_zip = get_seven_zip
        self._get_ripper = get_ripper
        if include_all_layouts:
            table = FormatTables.read("fast_files")
            self._supported_x360 = frozenset(str(r["title_number"]).lower() for r in table.get("games", ()) if r.get("title_number"))
        else:
            self._supported_x360 = supported_xbox_title_ids()

    def discover(self, roots: Sequence[Path], full_hash: bool = False,
                 say: Optional[Callable[[str], None]] = None,
                 should_stop: Optional[Callable[[], bool]] = None) -> List[DiscoveredSource]:
        """Lists candidate discs, archives, and folders with hashes and extract/skip decisions."""
        def tell(msg: str) -> None:
            if say:
                say(msg)

        items: List[DiscoveredSource] = []
        iso_by_name_size: Dict[Tuple[str, int], str] = {}
        seen_hashes: Dict[str, str] = {}
        raw_files: List[Path] = []
        extra_dirs: List[Path] = []
        seen_dirs: set = set()

        for root in roots:
            root = Path(root)
            if not root.exists():
                items.append(DiscoveredSource(str(root), "missing", 0, "", action="skip", reason="not found"))
                continue
            if root.is_file():
                raw_files.append(root)
                continue
            if self._looks_like_game_folder(root):
                real = os.path.realpath(root)
                if real not in seen_dirs:
                    seen_dirs.add(real)
                    extra_dirs.append(root)
                continue
            root_files_before = len(raw_files)
            root_dirs_before = len(extra_dirs)
            for dirpath, dirnames, filenames in os.walk(root):
                if should_stop and should_stop():
                    return items
                dirnames[:] = sorted(d for d in dirnames if not _is_skipped_dir(d))
                here = Path(dirpath)
                if here != root and self._looks_like_game_folder(here):
                    real = os.path.realpath(here)
                    if real not in seen_dirs:
                        seen_dirs.add(real)
                        extra_dirs.append(here)
                    dirnames[:] = []
                    continue
                for filename in sorted(filenames):
                    path = here / filename
                    if path.suffix.lower() in self.ISO_ENDINGS + self.ARCHIVE_ENDINGS:
                        raw_files.append(path)
            if len(raw_files) == root_files_before and len(extra_dirs) == root_dirs_before:
                real = os.path.realpath(root)
                if real not in seen_dirs:
                    seen_dirs.add(real)
                    extra_dirs.append(root)

        # Evaluate ISOs first so matching .7z backups beside them can be skipped without unpacking.
        isos = [p for p in raw_files if p.suffix.lower() in self.ISO_ENDINGS]
        archives = [p for p in raw_files if p.suffix.lower() in self.ARCHIVE_ENDINGS]

        for path in isos:
            if should_stop and should_stop():
                return items
            try:
                size = path.stat().st_size
                fhash = fast_file_hash(path)
                sha1, sha256 = full_file_hashes(path) if full_hash else ("", "")
            except OSError as error:
                entry = DiscoveredSource(str(path), "iso", 0, "", action="skip", reason=f"can't read ({error})")
                items.append(entry)
                tell(f"SKIP    {path.name}: {entry.reason}")
                continue
            title_id, title_name = peek_xbox_title(path)
            entry = DiscoveredSource(str(path), "iso", size, fhash, sha1, sha256, title_id, title_name)
            dup_key = sha256 or fhash
            iso_by_name_size[(path.name.lower(), size)] = str(path)
            if dup_key in seen_hashes:
                entry.action, entry.reason = "skip", f"duplicate of {Path(seen_hashes[dup_key]).name}"
            elif title_id:
                seen_hashes[dup_key] = str(path)
                known = KnownGames.with_number(title_id)
                if known is not None and known.is_this_game():
                    entry.action, entry.reason = "skip", "Call of Duty 3 itself (nothing to add)"
                elif title_id not in self._supported_x360:
                    known = KnownGames.with_number(title_id)
                    why = known.advice("gloves") if known else f"{title_name} has no supported Xbox 360 fastfile reader"
                    entry.action, entry.reason = "skip", why
                else:
                    entry.action, entry.reason = "extract", f"supported Xbox 360 title ({title_name})"
            else:
                seen_hashes[dup_key] = str(path)
                entry.action, entry.reason = "extract", "non-Xbox-360 disc image"
            items.append(entry)
            tell(f"{entry.action.upper():7s} {path.name}: {entry.reason}")

        for path in archives:
            if should_stop and should_stop():
                return items
            try:
                size = path.stat().st_size
                fhash = fast_file_hash(path)
                sha1, sha256 = full_file_hashes(path) if full_hash else ("", "")
            except OSError as error:
                entry = DiscoveredSource(str(path), "archive", 0, "", action="skip", reason=f"can't read ({error})")
                items.append(entry)
                tell(f"SKIP    {path.name}: {entry.reason}")
                continue
            dup_key = sha256 or fhash
            entry = DiscoveredSource(str(path), "archive", size, fhash, sha1, sha256)
            if dup_key in seen_hashes:
                entry.action, entry.reason = "skip", f"duplicate archive of {Path(seen_hashes[dup_key]).name}"
            else:
                seen_hashes[dup_key] = str(path)
                members = _archive_members(path, self._get_seven_zip)
                if members and all((name, msize) in iso_by_name_size for name, msize in members if name.endswith(self.ISO_ENDINGS)) and any(name.endswith(self.ISO_ENDINGS) for name, _ in members):
                    matched = [name for name, msize in members if (name, msize) in iso_by_name_size]
                    entry.action, entry.reason = "skip", f"already unpacked ISO ({', '.join(matched)})"
                else:
                    pkg_titles = _zip_package_titles(path)
                    if pkg_titles and all(
                        kind in PackageLabel.WITHOUT_GUNS
                        or (KnownGames.with_number(tid) is not None and KnownGames.with_number(tid).is_this_game())
                        or tid not in self._supported_x360
                        for tid, kind in pkg_titles
                    ):
                        tid0, kind0 = pkg_titles[0]
                        known0 = KnownGames.with_number(tid0)
                        if kind0 in PackageLabel.WITHOUT_GUNS:
                            why = f"Xbox 360 package without guns ({kind0})"
                        elif known0 is not None and known0.is_this_game():
                            why = "Call of Duty 3 package (nothing to add)"
                        else:
                            why = f"{known0.title if known0 else f'Xbox 360 {tid0}'} package has no supported reader"
                        entry.title_id = tid0
                        entry.title_name = known0.title if known0 else f"Xbox 360 {tid0}"
                        entry.action, entry.reason = "skip", why
                    else:
                        entry.action, entry.reason = "extract", "archive to inspect"
            items.append(entry)
            tell(f"{entry.action.upper():7s} {path.name}: {entry.reason}")

        for folder in extra_dirs:
            try:
                names = [entry.name for entry in folder.iterdir()]
            except OSError:
                names = []
            known = KnownGames.with_program_among(names)
            if (known is not None and not known.gives("gloves") and not known.gives("camos")
                    and RipperList.for_game(known.title) is None):
                items.append(DiscoveredSource(str(folder), "folder", 0, "", title_name=known.title,
                                              action="skip", reason=known.advice("gloves")))
                tell(f"SKIP    {folder.name}: {known.advice('gloves')}")
            else:
                items.append(DiscoveredSource(str(folder), "folder", 0, "",
                                              title_name=known.title if known else "",
                                              action="extract", reason="game/mod folder"))
                tell(f"EXTRACT {folder.name}: game/mod folder")

        return items

    def run(self, roots: Sequence[Path], full_hash: bool = False, dry_run: bool = False,
            say: Optional[Callable[[str], None]] = None,
            progress: Optional[Callable[[float], None]] = None,
            should_stop: Optional[Callable[[], bool]] = None,
            record_sources: bool = False) -> Tuple[List[DiscoveredSource], List]:
        """Discovers, saves portable hash report, and extracts all supported unique sources in one shared pass."""
        discovered = self.discover(roots, full_hash=full_hash, say=say, should_stop=should_stop)
        self.save_hash_report(discovered)
        chosen = [Path(item.path) for item in discovered if item.action == "extract"]
        if dry_run or not chosen:
            return discovered, []
        sources = SourceList.in_game_folder(self.game_folder)
        if record_sources:
            sources.add(chosen)
        ordered = TitleUpdates.in_line(chosen)
        gloves = GloveConverter(ArmsLibrary.in_game_folder(self.game_folder), self._get_seven_zip, self._get_ripper)
        camos = CamoConverter(CamoLibrary.in_game_folder(self.game_folder), self._get_seven_zip, self._get_ripper)
        reports = []
        with OpenedPlaces(self._get_seven_zip, should_stop, gloves.work_in, sources.pack_names()) as opened:
            for index, (converter, take) in enumerate(((gloves, "named"), (camos, "fitting"))):
                if should_stop and should_stop():
                    break
                from .converter import Take
                take_mode = Take.NAMED if take == "named" else Take.FITTING
                share = None if progress is None else (
                    lambda done, total, idx=index: progress((idx + (done / total if total else 1.0)) / 2.0))
                rep = converter.convert(ordered, take_mode, say=say, progress=share,
                                        should_stop=should_stop, opened=opened)
                reports.append(rep)
                if rep.ended_early:
                    break
        if not any(rep.ended_early for rep in reports):
            existing = set(sources.places())
            for place in chosen:
                if place in existing:
                    try:
                        sources.set_done(place, SourceStamp.of(place))
                    except OSError:
                        pass
            for root in roots:
                root_path = Path(root)
                if root_path in existing and root_path.is_dir():
                    try:
                        sources.set_done(root_path, SourceStamp.of(root_path))
                    except OSError:
                        pass
        return discovered, reports

    def save_hash_report(self, items: Sequence[DiscoveredSource]) -> None:
        target = self.game_folder.joinpath(*HASH_REPORT_FILE)
        try:
            target.parent.mkdir(parents=True, exist_ok=True)
            tmp = target.with_name(target.name + ".tmp")
            tmp.write_text(json.dumps({"items": [asdict(item) for item in items]}, indent=1), encoding="utf-8")
            os.replace(tmp, target)
        except OSError:
            pass

    @staticmethod
    def _looks_like_game_folder(folder: Path) -> bool:
        try:
            entries = list(folder.iterdir())
        except OSError:
            return False
        raw_names = [entry.name for entry in entries]
        lower = {name.lower() for name in raw_names}
        if "default.xex" in lower or KnownGames.with_program_among(raw_names) is not None:
            return True
        if any(name.endswith((".ff", ".iwd", ".cod")) for name in lower):
            return True
        for name in ("zone", "main"):
            sub = next((entry for entry in entries if entry.name.lower() == name and entry.is_dir()), None)
            if sub is not None:
                try:
                    sub_names = [child.name.lower() for child in sub.iterdir()]
                except OSError:
                    continue
                if any(child.endswith((".ff", ".iwd", ".pk3")) for child in sub_names):
                    return True
                for child in sub.iterdir():
                    if child.is_dir():
                        try:
                            if any(g.name.lower().endswith((".ff", ".iwd", ".pk3")) for g in child.iterdir()):
                                return True
                        except OSError:
                            continue
        return False


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="Hash, deduplicate, and quickly extract camos and first-person arms.")
    parser.add_argument("game_folder", type=Path, help="Output game folder (contains data/cod3).")
    parser.add_argument("sources", nargs="+", type=Path, help="Folders, ISOs, or archives to scan.")
    parser.add_argument("--hash", dest="full_hash", action="store_true", help="Compute full SHA-1 and SHA-256 hashes.")
    parser.add_argument("--dry-run", action="store_true", help="Only scan, hash, and report what would be extracted.")
    parser.add_argument("--json", dest="json_out", type=Path, default=None, help="Optional JSON report path.")
    args = parser.parse_args(argv)
    extractor = QuickExtract(args.game_folder)
    items, reports = extractor.run(args.sources, full_hash=args.full_hash, dry_run=args.dry_run, say=print)
    if args.json_out is not None:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(json.dumps({"items": [asdict(i) for i in items]}, indent=1), encoding="utf-8")
    if any(r.ended_early for r in reports):
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

"""Remembers what was in packed files, because looking into a big one can take a minute."""
from __future__ import annotations

from dataclasses import fields
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple, Union

from .catalog import Game, GameCatalog
from .findings import Finding, FoundDisc, FoundPack, FoundUpdate, NotUsable
from .languages import Languages


class KnownArchives:
    """A file is known again by its name, size and time, so one that was moved to another folder still is."""

    KINDS = {kind.__name__: kind for kind in (FoundDisc, FoundPack, FoundUpdate, NotUsable)}
    MOST = 200

    def __init__(self, catalog: GameCatalog, saved: object = None) -> None:
        self._catalog = catalog
        self._notes: Dict[str, List[dict]] = {}
        if isinstance(saved, dict):
            self._notes = {key: notes for key, notes in saved.items() if isinstance(notes, list)}

    @staticmethod
    def _key(path: Path) -> str:
        about = path.stat()
        return f"{path.name}|{about.st_size}|{about.st_mtime_ns}"

    def recall(self, path: Path) -> Optional[List[Finding]]:
        notes = self._notes.get(self._key(path))
        if notes is None:
            return None
        try:
            return [self._read(path, note) for note in notes]
        except (KeyError, TypeError, ValueError):
            return None                  # the settings file was changed by hand: look again

    def remember(self, path: Path, findings: List[Finding]) -> None:
        self._notes.pop(self._key(path), None)
        self._notes[self._key(path)] = [self._write(finding) for finding in findings]
        while len(self._notes) > self.MOST:
            del self._notes[next(iter(self._notes))]

    def to_save(self) -> Dict[str, List[dict]]:
        return dict(self._notes)

    @staticmethod
    def _write(finding: Finding) -> Dict[str, Any]:
        note: Dict[str, Any] = {"kind": type(finding).__name__}
        for field in fields(finding):
            value = getattr(finding, field.name)
            if field.name != "path":
                note[field.name] = value.id if isinstance(value, Game) else value
        return note

    def _read(self, path: Path, note: Dict[str, Any]) -> Finding:
        kind = self.KINDS[note["kind"]]
        values = {name: value for name, value in note.items() if name != "kind"}
        for field in fields(kind):
            if field.name in values and not isinstance(values[field.name], self._stored_as(field.type)):
                raise TypeError(field.name)
        if "languages" in values:
            values["languages"] = Languages.sorted(values["languages"])
        if "game" in values:
            values["game"] = self._catalog.game(values["game"])
        return kind(path=path, **values)

    @staticmethod
    def _stored_as(type_name: str) -> Union[type, Tuple[type, ...]]:
        return {"int": int, "bool": bool, "Tuple[str, ...]": (list, tuple)}.get(type_name, str)

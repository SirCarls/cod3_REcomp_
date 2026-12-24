"""Which build steps a version of Big Red One's port was written for.

The port (bro/) and the setup tool can be of different ages in one release: a release may keep an older, proven port
beside a newer tool. The passes over the lifted C put includes into it that only a port with those headers has, and the
multiplayer program needs tables that an older port lacks. So the port says itself what it needs, in
bro/config/build_steps.json, and the tool does exactly that:

    {"lift_passes": ["guest_round", "rdata_constants"], "multiplayer": true}

A port without that file, a pass this tool doesn't know, or a pass whose header the port lacks stops the build before it
starts, with a message that names the file. Nothing is left out silently.
"""
from __future__ import annotations

import json
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Tuple

from .common import SetupError

FILE = Path("config") / "build_steps.json"


@dataclass(frozen=True)
class LiftPass:
    """A pass over the lifted C: a script of tools/bro_decomp/, and what the port must have for its output to compile."""

    name: str
    header: Optional[str] = None        # in bro/src/runtime; the pass writes an #include of it
    campaign_only: bool = False         # it works on the campaign's level scripts or addresses

    @property
    def script(self) -> str:
        return self.name + ".py"


# Every pass this tool knows, in the order in which they run.
KNOWN: Tuple[LiftPass, ...] = (
    LiftPass("guest_round", "bro_guest_round.h"),
    LiftPass("iface_direct", campaign_only=True),
    LiftPass("script_globals", "bro_script_globals.h", campaign_only=True),
    LiftPass("native_data", "bro_native_data.h", campaign_only=True),
    LiftPass("rdata_constants"),
)


@dataclass(frozen=True)
class BuildSteps:
    """What one version of the port asks of the setup tool."""

    lift_passes: Tuple[LiftPass, ...]
    multiplayer: bool

    @classmethod
    def of(cls, port: Path) -> "BuildSteps":
        """Reads and checks the file of the port in the folder `port` (bro/)."""
        file = Path(port) / FILE
        try:
            text = json.loads(file.read_text(encoding="utf-8"))
        except (OSError, ValueError) as e:
            raise SetupError(f"Big Red One's port doesn't say which build steps it needs: {file} ({e}).") from e
        steps = cls._from(text, file)
        missing = [p.header for p in steps.lift_passes
                   if p.header and not (Path(port) / "src" / "runtime" / p.header).is_file()]
        if missing:
            raise SetupError(f"{file} asks for passes whose headers aren't in bro/src/runtime: {', '.join(missing)}.")
        return steps

    @classmethod
    def _from(cls, text: object, file: Path) -> "BuildSteps":
        if not isinstance(text, dict) or not isinstance(text.get("lift_passes"), list) \
                or not isinstance(text.get("multiplayer"), bool):
            raise SetupError(f"{file} needs \"lift_passes\" (a list) and \"multiplayer\" (true or false).")
        known: Dict[str, LiftPass] = {p.name: p for p in KNOWN}
        unknown: List[str] = [str(name) for name in text["lift_passes"] if name not in known]
        if unknown:
            raise SetupError(f"{file} asks for passes this setup tool doesn't know: {', '.join(unknown)}. "
                             "The port is newer than the tool.")
        return cls(tuple(p for p in KNOWN if p.name in text["lift_passes"]), text["multiplayer"])

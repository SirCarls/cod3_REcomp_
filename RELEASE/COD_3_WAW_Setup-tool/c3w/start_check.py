"""Says why a Linux game can't start, in the launcher, before the program is started.

[missing-deps] 2026-12-23 (owner "do one more pass on the dependency checks. Remember the platforms we support."): a
program that lacks a library, or was built on a newer Linux, is stopped by the system's loader before a line of its own
runs. After a double-click that message goes nowhere, so the game just didn't open. The start scripts (an AppImage's
AppRun and the launchers of a plain bin/ folder) now ask the loader first (ldd) and say what is missing and how to get
it, in the terminal and in a window.
"""
from __future__ import annotations

import shlex
from dataclasses import dataclass
from typing import Sequence


@dataclass(frozen=True)
class RuntimeLibrary:
    """One library a finished game loads as it starts, and the package that brings it on each kind of system."""
    file: str       # "libvulkan.so.1", as the loader names it
    apt: str        # Debian, Ubuntu, Mint
    dnf: str        # Fedora
    pacman: str     # Arch
    zypper: str     # openSUSE


class StartCheck:
    """The shell function `check_start PROGRAM TITLE` that the start scripts run before the program."""

    INSTALL_COMMANDS = (("apt", "apt-get", "sudo apt install"), ("dnf", "dnf", "sudo dnf install"),
                        ("pacman", "pacman", "sudo pacman -S"), ("zypper", "zypper", "sudo zypper install"))
    EXIT_CODE = 127     # the shell's own code for a program that could not be started

    def __init__(self, libraries: Sequence[RuntimeLibrary]) -> None:
        self.libraries = tuple(libraries)

    def _package_cases(self) -> str:
        lines = []
        for library in self.libraries:
            for manager, _, _ in self.INSTALL_COMMANDS:
                lines.append(f'                {manager}:{library.file}) packages="$packages {getattr(library, manager)}" ;;')
        return "\n".join(lines)

    def _manager_choice(self) -> str:
        lines = []
        for number, (manager, command, install) in enumerate(self.INSTALL_COMMANDS):
            word = "if" if number == 0 else "elif"
            lines.append(f'        {word} command -v {command} >/dev/null 2>&1; then manager={manager}; '
                         f'install="{install}"')
        return "\n".join(lines) + "\n        else manager=other; install=\"\"; fi"

    def shell_function(self) -> str:
        """The function's text, for a /bin/sh script."""
        return f"""# Says why the game can't start: after a double-click the system's own loader message shows nowhere.
check_start() {{
    command -v ldd >/dev/null 2>&1 || return 0
    report=$(LC_ALL=C ldd "$1" 2>&1)
    lacking=$(printf '%s\\n' "$report" | sed -n 's/^[[:space:]]*\\([^[:space:]]*\\) => not found.*/\\1/p' | sort -u)
    newer=$(printf '%s\\n' "$report" | sed -n "s/.*version .\\([A-Za-z0-9_.]*\\)' not found.*/\\1/p" | sort -u | tail -n 1)
    [ -n "$lacking$newer" ] || return 0
    if [ -n "$newer" ]; then
        text="$2 can't start: this Linux is older than the one the game was built on (it needs $newer)."
        text="$text Build the game again on this PC with the setup tool."
    else
{self._manager_choice()}
        names=""; packages=""
        for library in $lacking; do
            names="$names $library"
            case "$manager:$library" in
{self._package_cases()}
            esac
        done
        text="$2 can't start: this PC lacks$names."
        if [ -n "$packages" ]; then text="$text Type this in a terminal, then start the game again: $install$packages"
        else text="$text Install what brings it with your system's package manager, then start the game again."
        fi
    fi
    echo "$text" >&2
    if [ "${{XPLAT_NO_MESSAGE_BOX:-0}}" != 1 ] && [ ! -t 2 ] && [ -n "${{DISPLAY:-}}${{WAYLAND_DISPLAY:-}}" ]; then
        if command -v zenity >/dev/null 2>&1; then zenity --error --no-markup --title="$2" --text="$text"
        elif command -v kdialog >/dev/null 2>&1; then kdialog --title "$2" --error "$text"
        elif command -v xmessage >/dev/null 2>&1; then xmessage -center "$text"
        elif command -v notify-send >/dev/null 2>&1; then notify-send -u critical "$2" "$text"
        fi
    fi
    return {self.EXIT_CODE}
}}
"""

    def guarded_start(self, program: str, title: str, arguments: str = '"$@"') -> str:
        """The last lines of a start script: the check, then the program in the script's place. program is a shell
        word, quoted as the script needs it; title is plain text, or a shell word starting with a double quote."""
        name = title if title.startswith('"') else shlex.quote(title)
        return f'check_start {program} {name} || exit {self.EXIT_CODE}\nexec {program} {arguments}\n'


# What the finished programs load as they start and a PC may lack (read from their needed lists, 12-23). The Vulkan
# loader is Finest Hour's; the X11, XCB and Wayland ones are the ReXGlue SDK's (Call of Duty 3 and the console ports).
START_CHECK = StartCheck([
    RuntimeLibrary("libvulkan.so.1", "libvulkan1", "vulkan-loader", "vulkan-icd-loader", "libvulkan1"),
    RuntimeLibrary("libX11.so.6", "libx11-6", "libX11", "libx11", "libX11-6"),
    RuntimeLibrary("libX11-xcb.so.1", "libx11-xcb1", "libX11-xcb", "libx11", "libX11-xcb1"),
    RuntimeLibrary("libxcb.so.1", "libxcb1", "libxcb", "libxcb", "libxcb1"),
    RuntimeLibrary("libwayland-client.so.0", "libwayland-client0", "libwayland-client", "wayland",
                   "libwayland-client0"),
    RuntimeLibrary("libstdc++.so.6", "libstdc++6", "libstdc++", "gcc-libs", "libstdc++6"),
])

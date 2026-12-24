"""The development libraries a Linux build looks for, and what each one is for.

[missing-deps] 2026-12-23 (owner "check for missing dep"): SDL3, inside the ReXGlue SDK, checks for libraries while it
is configured. Without some of them it stops; without others it leaves a feature out and says nothing. libudev was in
no package list and in no check, so a Linux build made the usual way lacked SDL's own drivers for PlayStation and
Nintendo controllers. This is the one list of what is looked for: each entry is a pkg-config module, the package that
brings it with each package manager, and, for a library the build can do without, what the game lacks then.
"""
from __future__ import annotations

from dataclasses import dataclass
from typing import List, Optional, Sequence


@dataclass(frozen=True)
class LinuxLibrary:
    """One development library of a Linux build: its pkg-config module, its package with each package manager, and
    what a game built without it lacks."""
    module: str
    apt: str
    dnf: str
    pacman: str
    zypper: str
    xbps: str
    lacking: str = ""   # "" = the build stops without it

    @property
    def needed(self) -> bool:
        return not self.lacking

    def package(self, pm: Optional[str]) -> str:
        """The package that brings it with that package manager; "" for a system without one of the five."""
        return {"apt": self.apt, "dnf": self.dnf, "pacman": self.pacman, "zypper": self.zypper,
                "xbps": self.xbps}.get(pm or "", "")

    def describe(self, pm: Optional[str]) -> str:
        """Its name as a message gives it: "libudev (package libudev-dev)"."""
        package = self.package(pm)
        return f"{self.module} (package {package})" if package else self.module


class LinuxLibraries:
    """The libraries of a Linux build: which the build stops without, which only add a feature, and how a message
    names the ones a PC lacks."""

    def __init__(self, libraries: Sequence[LinuxLibrary]) -> None:
        self.all = tuple(libraries)

    def modules(self) -> List[str]:
        return [lib.module for lib in self.all]

    def needed_among(self, modules: Sequence[str]) -> List[str]:
        """Those of `modules` the build stops without (a name that isn't listed, such as pkg-config, is one)."""
        optional = {lib.module for lib in self.all if not lib.needed}
        return [m for m in modules if m not in optional]

    def optional_among(self, modules: Sequence[str]) -> List[LinuxLibrary]:
        """The entries of `modules` the build can do without."""
        return [lib for lib in self.all if lib.module in modules and not lib.needed]

    def present(self, missing: Sequence[str]) -> List[str]:
        """The listed modules that are not among `missing`: what an SDK configured now finds."""
        return sorted(m for m in self.modules() if m not in missing)

    def describe(self, modules: Sequence[str], pm: Optional[str]) -> str:
        """`modules` for a message, each with the package that brings it."""
        known = {lib.module: lib for lib in self.all}
        return ", ".join(known[m].describe(pm) if m in known else m for m in modules)


# Not a pkg-config module: deps.vulkan_headers looks for the header file, as CMake does.
VULKAN_HEADERS = LinuxLibrary("the Vulkan headers", "libvulkan-dev", "vulkan-headers", "vulkan-headers",
                              "vulkan-devel", "Vulkan-Headers")

# Columns: module, apt, dnf, pacman, zypper, xbps. deps.LINUX_PACKAGES installs every package named here (tested).
LINUX_LIBRARIES = LinuxLibraries([
    # The SDK's file dialogs.
    LinuxLibrary("gtk+-3.0", "libgtk-3-dev", "gtk3-devel", "gtk3", "gtk3-devel", "gtk+3-devel"),
    # X11. SDL's configure stops without the libraries of its extensions.
    LinuxLibrary("x11", "libx11-dev", "libX11-devel", "libx11", "libX11-devel", "libX11-devel"),
    LinuxLibrary("x11-xcb", "libx11-xcb-dev", "libX11-devel", "libx11", "libX11-devel", "libX11-devel"),
    LinuxLibrary("xcb", "libxcb1-dev", "libxcb-devel", "libxcb", "libxcb-devel", "libxcb-devel"),
    LinuxLibrary("xext", "libxext-dev", "libXext-devel", "libxext", "libXext-devel", "libXext-devel"),
    LinuxLibrary("xcursor", "libxcursor-dev", "libXcursor-devel", "libxcursor", "libXcursor-devel",
                 "libXcursor-devel"),
    LinuxLibrary("xi", "libxi-dev", "libXi-devel", "libxi", "libXi-devel", "libXi-devel"),
    LinuxLibrary("xrandr", "libxrandr-dev", "libXrandr-devel", "libxrandr", "libXrandr-devel", "libXrandr-devel"),
    LinuxLibrary("xfixes", "libxfixes-dev", "libXfixes-devel", "libxfixes", "libXfixes-devel", "libXfixes-devel"),
    LinuxLibrary("xscrnsaver", "libxss-dev", "libXScrnSaver-devel", "libxss", "libXss-devel", "libXScrnSaver-devel"),
    LinuxLibrary("xtst", "libxtst-dev", "libXtst-devel", "libxtst", "libXtst-devel", "libXtst-devel"),
    # Wayland. SDL leaves all of it out when one of these is missing.
    LinuxLibrary("wayland-client", "libwayland-dev", "wayland-devel", "wayland", "wayland-devel", "wayland-devel"),
    LinuxLibrary("wayland-egl", "libwayland-dev", "wayland-devel", "wayland", "wayland-devel", "wayland-devel"),
    LinuxLibrary("wayland-cursor", "libwayland-dev", "wayland-devel", "wayland", "wayland-devel", "wayland-devel"),
    # openSUSE's egl.pc is Mesa's package, not libglvnd's (12-23, Tumbleweed's file list).
    LinuxLibrary("egl", "libegl-dev", "libglvnd-devel", "libglvnd", "Mesa-libEGL-devel", "libglvnd-devel"),
    LinuxLibrary("xkbcommon", "libxkbcommon-dev", "libxkbcommon-devel", "libxkbcommon", "libxkbcommon-devel",
                 "libxkbcommon-devel"),
    # Sound.
    LinuxLibrary("alsa", "libasound2-dev", "alsa-lib-devel", "alsa-lib", "alsa-devel", "alsa-lib-devel"),
    LinuxLibrary("libpulse", "libpulse-dev", "pulseaudio-libs-devel", "libpulse", "libpulse-devel",
                 "pulseaudio-devel"),
    # Controllers: without it SDL has none of its own drivers for PlayStation and Nintendo pads.
    LinuxLibrary("libudev", "libudev-dev", "systemd-devel", "systemd-libs", "libudev-devel", "eudev-libudev-devel"),
    # The game is complete without these but for what each line says.
    LinuxLibrary("libusb-1.0", "libusb-1.0-0-dev", "libusb1-devel", "libusb", "libusb-1_0-devel", "libusb-devel",
                 lacking="the official GameCube controller adapter and Switch 2 controllers on a USB cable"),
    LinuxLibrary("libdecor-0", "libdecor-0-dev", "libdecor-devel", "libdecor", "libdecor-devel", "libdecor-devel",
                 lacking="a title bar on game windows under GNOME with Wayland"),
    LinuxLibrary("libpipewire-0.3", "libpipewire-0.3-dev", "pipewire-devel", "libpipewire", "pipewire-devel",
                 "pipewire-devel", lacking="sound straight through PipeWire (it goes through PulseAudio)"),
    LinuxLibrary("dbus-1", "libdbus-1-dev", "dbus-devel", "dbus", "dbus-1-devel", "dbus-devel",
                 lacking="keeping the screen awake while you play with a controller"),
])

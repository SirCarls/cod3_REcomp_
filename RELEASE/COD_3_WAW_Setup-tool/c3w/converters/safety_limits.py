"""Caps for files that come from outside the project. Such a file is untrusted input: every size in it is checked
against these before any memory is taken. The game's camo reader (recomp/src/game/camo/camo_limits.h) keeps the same
numbers."""


class SafetyLimits:
    """Caps for files from outside the project: every size in one is checked against these first."""
    # A picture's side. The largest camo seen so far is 4096; 8192 leaves room above it.
    LARGEST_SIDE = 8192
    # One map with all its levels, as stored in our file. An 8192 x 8192 block-compressed map with its levels
    # is 86 MB; a 4096 x 4096 uncompressed one is 86 MB too.
    LARGEST_MAP_BYTES = 96 * 1024 * 1024
    # A source file bigger than this is not opened at all.
    LARGEST_SOURCE_BYTES = 512 * 1024 * 1024
    # A disc image or package in an archive that is larger than this is unpacked to the disk and not held in memory.
    LARGEST_HELD_BYTES = 128 * 1024 * 1024
    # Nothing is unpacked to a disk that would then have less room than this. (AssetLibrary keeps the same.)
    LEAST_FREE_ON_DISK = 2_000_000_000
    # A flip book's frames; each is a texture of its own in the game.
    MOST_FRAMES = 128
    SLOWEST_FRAMES_PER_SECOND = 0.1
    FASTEST_FRAMES_PER_SECOND = 120.0
    # Pattern widths a second, either way.
    FASTEST_CRAWL = 16.0
    # The frames of a flip book made from a .gif, all together. Half of a camo file, so its other maps still fit.
    LARGEST_FLIP_BOOK_BYTES = 144 * 1024 * 1024
    # Pixels unpacked and drawn for one .gif, over all its images (two minutes of 720p at 5 frames a second).
    MOST_GIF_PIXELS = 1024 * 1024 * 1024
    # One camo file of ours (three maps at most).
    LARGEST_CAMO_FILE_BYTES = 288 * 1024 * 1024
    # 8192 down to 1 is 14 levels.
    MOST_LEVELS = 14
    # A folder with more camos than this is cut there, and the import says so. The game lists as many
    # (recomp/src/game/camo/camo_index.h). It was 4,096 until 2026-12-22, which cut a real camo pack short.
    MOST_CAMOS = 65536
    # A model's bones and corners. The largest first-person arms seen have a few hundred bones and about 60,000
    # corners; both leave room above that.
    MOST_BONES = 4096
    MOST_MODEL_CORNERS = 2_000_000
    # Files looked at in one import (a whole game folder holds tens of thousands of pictures).
    MOST_SOURCE_FILES = 200000
    # What a ripper's download unpacks to, all together. The largest one used so far is about 100 MB.
    LARGEST_RIPPER_BYTES = 1024 * 1024 * 1024
    # Entries read from one archive's list.
    MOST_ARCHIVE_ENTRIES = 100000
    # The same for a .vpk, for Counter-Strike 2 keeps the whole game in one. Its list is short and quickly read.
    MOST_VPK_ENTRIES = 2_000_000

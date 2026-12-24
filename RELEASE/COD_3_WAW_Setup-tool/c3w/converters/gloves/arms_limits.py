"""What the game's reader of arms files takes (recomp/src/game/gloves/arms_limits.h keeps the same numbers)."""


class ArmsLimits:
    MOST_SURFACES = 16
    MOST_CORNERS_A_SURFACE = 65535
    MOST_TRIANGLES_A_SURFACE = 3 * MOST_CORNERS_A_SURFACE
    MOST_JOINTS_A_CORNER = 4
    LARGEST_FILE_BYTES = 32 * 1024 * 1024
    LARGEST_PLACE = 1e4               # how far from the middle of the model anything may be
    LARGEST_UV = 1e3

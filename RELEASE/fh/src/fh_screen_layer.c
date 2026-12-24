/* [glyphs-1221] 2026-12-21 Finest Hour's 2D layer measured with the game's own 4:3 screen.
 *
 * What the game does (read from its code): RenderWare's 2D layer (Rt2d) takes its sheet from a camera once, when the
 * game starts and again when a level's menus and HUD are made (0x000B2CA0). Rt2dDeviceSetCamera (0x0016C3D0) reads the
 * camera's view window and keeps twice its width and height (0x00406474, 0x00406478) and its shape (0x00406578,
 * 0x0040657C). From then on words are placed through the first pair (the matrix built at 0x0016C950), and the button
 * pictures inside a line through the second (0x000A6EC0 divides their place by the sheet's width).
 *
 * What went wrong: on the console that window is always the 4:3 screen's. The port widens a camera's window to the
 * picture's shape (fh_aspect.c) and draws the 2D layer in the picture's 4:3 middle (fh_draw.c, screen_part). A level
 * begun at 21:9 gave the layer a 21:9 sheet: its words moved left by half the extra width and its pictures were drawn
 * together by 21:9 / 4:3, so "Select" lay on top of its button. What the level began with stayed until the next level,
 * whatever shape the window was given meanwhile.
 *
 * What this does: the layer reads the window as the game set it, so its sheet is the 4:3 screen it is drawn on at every
 * shape and field of view. The 3D view keeps the port's window. */
#include <stdint.h>

#include "recomp_types.h"   /* MEM32, MEMF, g_esp: guest memory and the guest stack */
#include "fh_aspect.h"

#define CAMERA_WINDOW_X 0x68u
#define CAMERA_WINDOW_Y 0x6Cu

void fh_lifted_0016C3D0(void);
void sub_0016C3D0(void);

/* Rt2dDeviceSetCamera(camera), cdecl */
void sub_0016C3D0(void)
{
    const uint32_t camera = MEM32(g_esp + 4);
    float game_x, game_y;

    if (!camera || !fh_aspect_game_window(camera, &game_x, &game_y)) {
        fh_lifted_0016C3D0();
        return;
    }
    const uint32_t view_x = MEM32(camera + CAMERA_WINDOW_X), view_y = MEM32(camera + CAMERA_WINDOW_Y);

    MEMF(camera + CAMERA_WINDOW_X) = game_x;
    MEMF(camera + CAMERA_WINDOW_Y) = game_y;
    fh_lifted_0016C3D0();
    MEM32(camera + CAMERA_WINDOW_X) = view_x;
    MEM32(camera + CAMERA_WINDOW_Y) = view_y;
}

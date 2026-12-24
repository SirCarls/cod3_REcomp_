/* [glyphs-1221] The 2D layer's sheet at every shape and field of view: always the game's 4:3 window, whatever the shape
 * was when the layer was made and however it changes after, and the 3D camera's own window left as it was. The game's
 * function is replaced by the four values it keeps (read from 0x0016C3D0). Built with small recomp_types.h and
 * fh_settings.h stand-ins: cc -Istub -I../src fh_screen_layer_test.c ../src/fh_screen_layer.c ../src/fh_aspect.c -lm */
#include <math.h>
#include <stdio.h>

#include "recomp_types.h"
#include "fh_aspect.h"

uint8_t guest_memory[4096];
uint32_t g_esp = 4096;
static double fov_percent = 100.0;
static unsigned settings_generation = 1;
static float sheet_width, sheet_height, sheet_shape;

unsigned fh_settings_generation(void) { return settings_generation; }
double fh_setting_number(const char *name, const char *env, double otherwise)
{ (void)name; (void)env; (void)otherwise; return fov_percent; }
void sub_001BF690(void) { g_esp += 4; }
void sub_0016C3D0(void);

void fh_lifted_0016C3D0(void)
{
    const uint32_t camera = MEM32(g_esp + 4);

    sheet_width = MEMF(camera + 0x68) * 2.0f;
    sheet_height = MEMF(camera + 0x6C) * 2.0f;
    sheet_shape = sheet_width / sheet_height;
    g_esp += 4;
}

static void make_layer(uint32_t camera)
{
    PUSH32(g_esp, camera);
    PUSH32(g_esp, 0);
    sub_0016C3D0();
    g_esp += 4;
}

int main(void)
{
    static const float shapes[] = {4.0f / 3.0f, 1.6f, 16.0f / 9.0f, 21.0f / 9.0f, 32.0f / 9.0f, 1.0f};
    static const double fovs[] = {100.0, 50.0, 80.0, 120.0, 200.0};
    const float x = 0.57735f, y = 0.43301f;
    const uint32_t window = 64, camera = 256, plain = 768;
    int cases = 0, wrong = 0, wrong_before = 0;

    MEMF(window) = x;
    MEMF(window + 4) = y;
    for (unsigned made = 0; made < 6; made++)
        for (unsigned later = 0; later < 6; later++)
            for (unsigned f = 0; f < 5; f++) {
                fov_percent = fovs[f];
                settings_generation++;
                for (int step = 0; step < 2; step++) {
                    float view_x, view_y;

                    fh_aspect_set_shape(shapes[step ? later : made]);
                    if (step)
                        fh_aspect_follow();
                    else
                        fh_aspect_set_view_window(camera, window);
                    view_x = MEMF(camera + 0x68), view_y = MEMF(camera + 0x6C);
                    wrong_before += fabsf(view_x - x) > 1e-6f || fabsf(view_y - y) > 1e-6f;
                    make_layer(camera);
                    cases++;
                    wrong += sheet_width != x * 2.0f || sheet_height != y * 2.0f || MEMF(camera + 0x68) != view_x ||
                             MEMF(camera + 0x6C) != view_y || g_esp != 4096;
                }
            }
    MEMF(plain + 0x68) = 1.0f;      /* a camera this file never widened: read as it is */
    MEMF(plain + 0x6C) = 0.5f;
    make_layer(plain);
    cases++;
    wrong += sheet_width != 2.0f || sheet_height != 1.0f;
    printf("2D layer: %d cases, %d wrong (%d would have been with the widened window)\n", cases, wrong, wrong_before);
    return wrong != 0;
}

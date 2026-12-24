/* The game's window icon on Linux: the picture from the player's own disc.
 *
 * The setup tool writes that picture as window-icon.bmp beside the game's programs (COD_3_WAW_Setup-tool/c3w/
 * packaging.py, write_window_icon). A Windows program's window already takes the icon inside its .exe, so nothing is
 * done there. Without the file (a developer's build folder) the window keeps the desktop's plain icon.
 *
 * Needs SDL3; call it once, right after the window is created. */
#ifndef XPLAT_WINDOW_ICON_H
#define XPLAT_WINDOW_ICON_H

#include <SDL3/SDL.h>

#define XPLAT_WINDOW_ICON_FILE "window-icon.bmp"

static inline void xplat_set_window_icon(SDL_Window *window)
{
#if defined(__linux__)
    const char *program_folder = SDL_GetBasePath();
    char *path = NULL;
    SDL_Surface *icon;

    if (!window || !program_folder || SDL_asprintf(&path, "%s%s", program_folder, XPLAT_WINDOW_ICON_FILE) < 0)
        return;
    icon = SDL_LoadBMP(path);
    SDL_free(path);
    if (!icon)
        return;
    SDL_SetWindowIcon(window, icon);   /* false on a desktop without window icons: nothing to do about it */
    SDL_DestroySurface(icon);
#else
    (void)window;
#endif
}

#endif

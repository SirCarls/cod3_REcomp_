/* xplat/graphics_start_failure.h: a game with a window of its own says why it can't draw, and ends.
 * [missing-deps] 2026-12-23 (owner "check for missing dep")
 *
 * Big Red One and Finest Hour went on with a black window when Vulkan didn't start (no libvulkan.so.1 or vulkan-1.dll,
 * no driver, a card without Vulkan), and only their log said so. Now the message goes to the log and into a message
 * box that says what is needed and what to do, and the program ends with exit code 4 ("graphics can't start", as
 * Call of Duty 3's). Call of Duty 3 and the other ports have this from the SDK (patch 0337).
 *
 * XPLAT_NO_MESSAGE_BOX=1 (environment): no box, for runs nobody watches. */
#ifndef XPLAT_GRAPHICS_START_FAILURE_H
#define XPLAT_GRAPHICS_START_FAILURE_H

#include <stdio.h>
#include <stdlib.h>

#include <SDL3/SDL_messagebox.h>
#include <SDL3/SDL_video.h>

#include <xplat/game_title.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XPLAT_EXIT_NO_GRAPHICS 4
#define XPLAT_GRAPHICS_MESSAGE 1024

#if defined(_WIN32)
#define XPLAT_GRAPHICS_NEEDS "Install the current driver for your graphics card (from NVIDIA, AMD or Intel; it brings " \
    "vulkan-1.dll) and start the game again. The card has to support Vulkan."
#else
#define XPLAT_GRAPHICS_NEEDS "Install the Vulkan loader (libvulkan.so.1) and your graphics card's Vulkan driver with " \
    "your package manager, then start the game again. On Debian, Ubuntu and Mint they are libvulkan1 and " \
    "mesa-vulkan-drivers, or NVIDIA's driver for an NVIDIA card. The card has to support Vulkan."
#endif

/* Ends the program at once. window (or NULL) is hidden first: a full-screen one would cover the message. close_log
 * (or NULL): a game that hands its log's lines to a thread of its own writes them out there first. */
static inline void xplat_stop_for_no_graphics(const char *program_name, SDL_Window *window, void (*close_log)(void))
{
    const char *title = xplat_game_title(program_name);
    const char *quiet = getenv("XPLAT_NO_MESSAGE_BOX");
    char message[XPLAT_GRAPHICS_MESSAGE];

    snprintf(message, sizeof message, "%s can't draw: Vulkan didn't start on this PC.\n\n%s\n\nThe game's log says "
             "what failed.", title, XPLAT_GRAPHICS_NEEDS);
    fprintf(stderr, "[%s] %s\n", program_name, message);
    fflush(stderr);
    if (close_log)
        close_log();
    if (!quiet || quiet[0] != '1') {
        if (window)
            SDL_HideWindow(window);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title, message, NULL);
    }
    _Exit(XPLAT_EXIT_NO_GRAPHICS);
}

#ifdef __cplusplus
}
#endif

#endif

/* [waw-decomp/bro1] 2026-12-07 BRO_NO_GRAB (owner: the test runs were grabbing the owner's mouse). The game's mouse
 * look is SDL's relative mouse mode, which confines and hides the real desktop pointer (an X11/Win32 grab). With
 * BRO_NO_GRAB=1, set by the test launchers only, the look state is kept here and SDL is never asked to grab, confine
 * or warp the pointer; everything that reads "is the mouse look on" reads this state, so the scripted and injected
 * mouse motion (BRO_MOUSE_TEST, BRO_MOUSE_HZ_TEST) takes the same path as in play. Players never set it. */
#ifndef BRO_MOUSE_LOOK_H
#define BRO_MOUSE_LOOK_H
#include <SDL3/SDL.h>
#ifdef __cplusplus
extern "C" {
#endif
int bro_no_grab(void);                                   /* BRO_NO_GRAB set and not "0" */
void bro_set_mouse_look(SDL_Window *window, bool on);   /* SDL_SetWindowRelativeMouseMode unless BRO_NO_GRAB */
bool bro_mouse_look(SDL_Window *window);                /* SDL_GetWindowRelativeMouseMode, or the kept state */
#ifdef __cplusplus
}
#endif
#endif

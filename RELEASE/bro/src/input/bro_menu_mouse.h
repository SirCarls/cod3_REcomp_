/* [waw-decomp/bro1] 2026-11-25 Big Red One: the mouse in the game's own menus (bro_menu_mouse.c). */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* input.menu_mouse (BRO_MENU_MOUSE, false): whether the mouse points in the game's menus. */
int bro_menu_mouse_on(void);

/* 1 while a menu that takes the pointer is up (the last 200 ms): the window then shows the cursor instead of mouse
 * look (ngl_present.c), and the mouse buttons are not the controller's triggers (bro_pad.c). */
int bro_menu_mouse_pointing(void);

/* ngl_present.c, once a frame: the frame count the drawn texts are dated by. */
void bro_menu_mouse_frame(void);

/* ngl_present.c's check_quit, for each mouse event before the queue is dropped: button (SDL's number; 0 for none)
 * pressed, wheel notches (up positive). */
void bro_menu_mouse_event(int button, float wheel);

/* bro_pad.c, after the real controls are read: the pending taps (A, B, the d-pad) the pointer asked for. */
void bro_menu_mouse_pad(uint16_t *digital, uint8_t *analog, uint8_t analog_values[8]);

/* Stand-ins (stand_in_functions.tsv, native rows): UIScreenMgr_HandleInput (0x0031FC10, the manager in ecx) and
 * UITextBase_Draw (0x00321160, the text in ecx); each does its part, then the original. */
void bro_ui_handle_input(void);
void bro_ui_text_draw(void);

/* [menus-native] 2026-11-30 bro_menus.cpp (the native Options): 1 while the game's pause menu (or a screen it
 * opened) is up. */
int bro_ui_paused(void);

/* ngl_present.c: the mouse in the game's 640 x 480 menu screen; 0 when it is outside the picture or the window. */
int ngl_present_pointer_to_menu(float *x, float *y);

#ifdef __cplusplus
}
#endif

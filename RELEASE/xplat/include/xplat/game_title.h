/* xplat/game_title.h: the window title of every game in the project, in one place. [pkg-1215] 2026-12-15
 *
 * Owner 2026-12-15 20:49: "the window's name for each game needs to just be the title of the game. This includes
 * launching MP within the titles." So a window shows only the game's title: no build stamp, renderer, version or
 * frame rate, and a game's multiplayer program shows the same title as its campaign. Every game's window code asks
 * here, by its program's name (the name of its settings file and log), instead of spelling a title of its own:
 *   Call of Duty 3, CoD2, World at War, CoD4, Black Ops, Classic: their ReXApp's OnCreateDialogs (window()->SetTitle)
 *   Big Red One (bro, bromp): ngl_present.c        Finest Hour (fh): fh_present.c
 * Header only, C and C++. */
#ifndef XPLAT_GAME_TITLE_H
#define XPLAT_GAME_TITLE_H

#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct xplat_game_title_entry {
    const char *program;    /* the program's name: "cod3", "cod3mp", "bro", ... */
    const char *title;      /* what its window is called */
} xplat_game_title_entry;

static const xplat_game_title_entry xplat_game_title_table[] = {
    {"cod3", "Call of Duty 3"},
    {"cod3mp", "Call of Duty 3"},
    {"cod2", "Call of Duty 2"},
    {"cod2mp", "Call of Duty 2"},
    {"waw", "Call of Duty: World at War"},
    {"wawmp", "Call of Duty: World at War"},
    {"cod4", "Call of Duty 4: Modern Warfare"},
    {"cod4mp", "Call of Duty 4: Modern Warfare"},
    {"bo1", "Call of Duty: Black Ops"},
    {"bo1mp", "Call of Duty: Black Ops"},
    {"codclassic", "Call of Duty Classic"},
    {"codclassicmp", "Call of Duty Classic"},
    {"bro", "Call of Duty 2: Big Red One"},
    {"bromp", "Call of Duty 2: Big Red One"},
    {"fh", "Call of Duty: Finest Hour"},
};

/* The title for `program`; a program not in the table keeps its own name, so a new game shows something until it is
 * added here. */
static inline const char *xplat_game_title(const char *program)
{
    size_t i;

    if (!program)
        return "";
    for (i = 0; i < sizeof xplat_game_title_table / sizeof xplat_game_title_table[0]; i++)
        if (strcmp(xplat_game_title_table[i].program, program) == 0)
            return xplat_game_title_table[i].title;
    return program;
}

#ifdef __cplusplus
}
#endif

#endif

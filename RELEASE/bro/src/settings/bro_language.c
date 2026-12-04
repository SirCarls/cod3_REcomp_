/* Big Red One: the game's language chosen by the player, for discs with several.
 *
 * [waw-decomp/bro1] 2026-11-25 (other-language discs). The game asks the Xbox dashboard for its language once
 * (Loc_InitLanguageFromDashboard 0x0030F210 -> XGetLanguage 0x001E6F2A, XAPI: XQueryValue of XC_LANGUAGE) and the
 * recompiler's kernel always answers English (1). That suits the World discs (English only) and the German disc
 * (German only); the European disc holds French, Spanish and Italian and fell back to French. Here XGetLanguage
 * answers game.language (BRO_LANGUAGE): english, german, french, spanish or italian (or the dashboard's number,
 * 1-9); empty or unknown: the dashboard's answer, as before. A language the disc doesn't have is the player's choice
 * (the game looks for its files and doesn't find them). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "recomp_types.h"
#include "ngl_log.h"
#include "bro_settings.h"

void sub_001E6F2A_lifted(void);         /* the game's own XGetLanguage (the recompiler's name for it) */

static const struct { const char *name; int code; } languages[] = {
    { "english", 1 }, { "japanese", 2 }, { "german", 3 }, { "french", 4 }, { "spanish", 5 }, { "italian", 6 },
};

static int chosen_language(void)
{
    static int code = -1;
    const char *text;

    if (code >= 0)
        return code;
    code = 0;
    text = bro_setting_text("game.language", "BRO_LANGUAGE");
    if (text && *text) {
        for (size_t i = 0; i < sizeof languages / sizeof languages[0] && !code; i++)
            if (!strcasecmp(text, languages[i].name))
                code = languages[i].code;
        if (!code && text[0] >= '1' && text[0] <= '9' && !text[1])
            code = text[0] - '0';
        fprintf(stderr, "[lang] game.language \"%s\": %s %d\n", text, code ? "the game is told language" :
                "not a language I know, so the dashboard's, as", code ? code : 1);
    }
    return code;
}

/* XGetLanguage (0x001E6F2A): no arguments; the language's number in eax. */
void bro_x_get_language(void)
{
    const int code = chosen_language();

    if (!code) {
        sub_001E6F2A_lifted();
        return;
    }
    g_eax = (uint32_t)code;
    g_esp += 4u;
}

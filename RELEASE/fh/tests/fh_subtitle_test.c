/* [glyphs-1221] The subtitle on every drawing at every frame rate, and gone when the game ends the line. The game's
 * update and drawing are replaced by what they do to the HUD's line (read from 0x000A9740 and 0x000A84E0). Built with
 * small recomp_types.h and xbox_memory_layout.h stand-ins: cc -Istub -I../src fh_subtitle_test.c ../src/fh_subtitle.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "xbox_memory_layout.h"
#include "fh_subtitle.h"

#define HUD_AT 0x1000u
#define LINE_TEXT 0x20000u

uint8_t guest_memory[0x3C0000];
uint32_t xbox_HeapAlloc(uint32_t bytes, uint32_t align) { (void)bytes; (void)align; return 0x30000u; }

static int draw(char *text, char *speaker)      /* shows the line, translates the name in place, takes the line down */
{
    const uint32_t at = MEM32(HUD_AT + 0xF198u);
    char *name = (char *)XBOX_PTR(HUD_AT + 0xF1A0u);

    if (!at)
        return 0;
    strcpy(text, (char *)XBOX_PTR(at));
    strcpy(speaker, name);
    name[0] = '#';
    MEM32(HUD_AT + 0xF198u) = 0;
    return 1;
}

int main(void)
{
    static const int rates[] = {5, 10, 20, 30, 60, 67, 100, 144, 240, 800};
    int drawings = 0, wrong = 0;

    MEM32(0x3B5C20u) = HUD_AT;
    for (unsigned r = 0; r < sizeof rates / sizeof rates[0]; r++) {
        int updates = 0;

        for (int frame = 0; frame < rates[r] * 6; frame++) {
            const int due = (int)((frame + 1) * 60.0 / rates[r] + 1e-6), follows = due > updates;
            char text[64] = "", speaker[64] = "", expected[64];
            static int up;

            for (; updates < due; updates++) {
                up = updates / 90 % 2 == 0;
                if (up) {
                    sprintf((char *)XBOX_PTR(LINE_TEXT), "line %d", updates / 90);
                    strcpy((char *)XBOX_PTR(HUD_AT + 0xF1A0u), "Tanya");
                    MEM32(HUD_AT + 0xF198u) = LINE_TEXT;
                }
                if (updates + 1 < due)
                    fh_subtitle_drawing_left_out();
            }
            fh_subtitle_before_drawing(follows);
            sprintf(expected, "line %d", (updates - 1) / 90);
            strcpy((char *)XBOX_PTR(LINE_TEXT), up ? expected : "stale");
            const int shown = draw(text, speaker);
            strcpy((char *)XBOX_PTR(LINE_TEXT), "stale");       /* a caller's text need not last */
            drawings++;
            if (shown != up || (up && (strcmp(text, expected) || strcmp(speaker, "Tanya"))))
                wrong++;
        }
    }
    printf("%d drawings, %d wrong\n", drawings, wrong);
    return wrong != 0;
}

/* [acct2-bro] Big Red One port: NGL's fonts and text, natively. See ngl_font.c. */
#pragma once
#include <stdint.h>

/* nglLoadFont(name, data): the font called name (a 32-byte NGL name), parsed from the font file the caller read into
 * guest memory at data the first time. Returns the font's guest address (an NGL font object), or 0. */
uint32_t ngl_font_load(uint32_t name, uint32_t data);

/* nglFindFontAddRef(name): a font already loaded under name, counted up, or 0. */
uint32_t ngl_font_find(uint32_t name);

/* nglListAddText(font, text, x, y, z, color, scale_x, scale_y); args: guest address of x. */
void ngl_text_add(uint32_t font, uint32_t text, uint32_t args);

/* nglListAddTextf(font, x, y, z, color, scale_x, scale_y, format, ...); args: guest address of font. */
void ngl_text_addf(uint32_t args);

/* nglGetTextExtent(font, text, &width, &height, scale_x, scale_y): width and height as whole pixels (ints, as the
 * original stores them); args: guest address of font. */
void ngl_text_extent(uint32_t args);

/* nglGetTextExtentf(font, &width, &height, format, ...); args: guest address of font. */
void ngl_text_extentf(uint32_t args);

/* nglGetTextSizef(font, &width, &height, scale_x, scale_y, format, ...); args: guest address of font. */
void ngl_text_sizef(uint32_t args);

/* [waw-decomp/bro1] 2026-12-01 glyphkit G6 (menu footers): with input.glyphkit on, a game quad showing one of the
 * menus' footer button pictures (xbox_abutton / _bbutton / _xbutton / _ybutton) is drawn as glyphkit's picture of that
 * button (or the key, on the keyboard), centered in the quad's box at its height and fade; returns 1 then (the caller
 * drops the quad), else 0 (always 0 off, or in a build without glyphkit). */
struct ngl_quad;
int ngl_font_footer_picture(const struct ngl_quad *quad);

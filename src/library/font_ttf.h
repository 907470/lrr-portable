// SPDX-License-Identifier: LGPL-3.0-or-later
/* The font library ([library:font], [divergence:ttf-fonts]): draws the glyph
 * sheets of the game's bitmap fonts again from a TrueType font.
 *
 * The game's text is bitmap sheets of 10 x 19 glyph cells (gods98/font.c).
 * When a TrueType font is installed, font_ttf_restyle takes a sheet as the
 * game loaded it and returns the same sheet, same size and same cell grid,
 * with the letters, digits and punctuation redrawn in that font. Font.c then
 * runs unchanged. A sheet's other glyphs (accents) stay as they were, and so
 * does the sheet when no font is installed.
 *
 * The font is looked up as MM\fonts\CourierPrime-Bold.ttf, where Pak Tool
 * unpacks it. */
#ifndef LEGORRR_LIBRARY_FONT_TTF_H
#define LEGORRR_LIBRARY_FONT_TTF_H

#ifdef __cplusplus
extern "C" {
#endif

/* A loader like file_load_binary: a malloc'd copy of the file, its size in
 * *size, or NULL. */
typedef void* (*FontTtfLoader)(const char* fileName, unsigned int* size);

/* Non-zero when `fileName` names a font sheet (a bitmap in a "fonts" folder,
 * or one with "font" in its name). */
int font_ttf_is_sheet_name(const char* fileName);

/* If a TrueType font is installed and the sheet in *buffer (a malloc'd
 * 8-bit BMP of *size bytes) can be restyled, frees it and replaces *buffer
 * and *size with the restyled sheet. Otherwise leaves both alone. The font
 * is looked up once and kept. */
void font_ttf_restyle(const char* fileName, FontTtfLoader load, void** buffer, unsigned int* size);

/* The core of font_ttf_restyle on bytes already in hand: a malloc'd
 * restyled copy of `bmp`, or NULL when `ttf` or `bmp` is not usable. */
unsigned char* font_ttf_restyle_sheet(const unsigned char* ttf, unsigned int ttfSize,
                                      const unsigned char* bmp, unsigned int bmpSize,
                                      unsigned int* outSize);

/* [divergence:sharp-text] The same sheet drawn `scale` times larger, with soft
 * letter edges, for drawing; the game keeps measuring the ordinary sheet.
 * A malloc'd 8-bit BMP (its size in *outSize), or NULL when there is no font
 * or `bmp` is not a sheet. */
unsigned char* font_ttf_hires_sheet(const unsigned char* ttf, unsigned int ttfSize,
                                    const unsigned char* bmp, unsigned int bmpSize,
                                    int scale, unsigned int* outSize);

/* font_ttf_hires_sheet with the installed font, for a sheet of that name. */
unsigned char* font_ttf_hires(const char* fileName, FontTtfLoader load, const void* bmp,
                              unsigned int bmpSize, int scale, unsigned int* outSize);

#ifdef __cplusplus
}
#endif

#endif /* LEGORRR_LIBRARY_FONT_TTF_H */

// SPDX-License-Identifier: LGPL-3.0-or-later
/* The font library (font_ttf.h): what it accepts and refuses. The drawing
 * itself is checked by eye on real fonts; no font file is committed, so these
 * tests cover the name filter, bad inputs and the fall-back. */
#include "library/font_ttf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond, msg)                              \
    do {                                              \
        if (!(cond)) {                                \
            printf("FAIL: %s\n", msg);                \
            failures++;                               \
        }                                             \
    } while (0)

static unsigned char* tiny_sheet(unsigned* size)
{
    /* 80 x 76 pixels, 8 bits, 256 palette entries: 10 x 19 cells of 8 x 4. */
    const unsigned w = 80, h = 76, off = 14 + 40 + 1024;
    *size = off + w * h;
    unsigned char* b = (unsigned char*)calloc(*size, 1);
    b[0] = 'B'; b[1] = 'M';
    b[2] = (unsigned char)(*size & 255); b[3] = (unsigned char)(*size >> 8);
    b[10] = (unsigned char)(off & 255); b[11] = (unsigned char)(off >> 8);
    b[14] = 40;
    b[18] = (unsigned char)w; b[22] = (unsigned char)h;
    b[26] = 1; b[28] = 8;
    b[47] = 1; /* 256 colours used */
    return b;
}

int main()
{
    CHECK(font_ttf_is_sheet_name("Interface\\FrontEnd\\Menu_Font_Hi.bmp"), "Menu_Font_Hi is a sheet");
    CHECK(font_ttf_is_sheet_name("interface\\fonts\\MbriefFont2.bmp"), "MbriefFont2 is a sheet");
    CHECK(font_ttf_is_sheet_name("Interface/Fonts/RSWritten.bmp"), "a bitmap in a fonts folder is a sheet");
    CHECK(!font_ttf_is_sheet_name("Interface\\FrontEnd\\Menu_Back.bmp"), "a menu picture is not");
    CHECK(!font_ttf_is_sheet_name("Interface\\Fonts\\notes.txt"), "only bitmaps count");
    CHECK(!font_ttf_is_sheet_name(NULL), "NULL is not");

    unsigned size = 0, out = 0;
    unsigned char* sheet = tiny_sheet(&size);
    unsigned char junk[64];
    memset(junk, 7, sizeof(junk));
    CHECK(font_ttf_restyle_sheet(junk, sizeof(junk), sheet, size, &out) == NULL, "garbage is not a font");
    CHECK(font_ttf_restyle_sheet(NULL, 0, sheet, size, &out) == NULL, "no font gives nothing");
    CHECK(font_ttf_restyle_sheet(junk, sizeof(junk), junk, sizeof(junk), &out) == NULL, "garbage is not a sheet");

    CHECK(font_ttf_hires_sheet(junk, sizeof(junk), sheet, size, 4, &out) == NULL, "garbage is not a font (sharp)");
    CHECK(font_ttf_hires_sheet(NULL, 0, sheet, size, 4, &out) == NULL, "no font gives nothing (sharp)");
    CHECK(font_ttf_hires_sheet(junk, sizeof(junk), junk, sizeof(junk), 4, &out) == NULL, "garbage is not a sheet (sharp)");
    CHECK(font_ttf_hires("Interface\\Fonts\\Test.bmp", [](const char*, unsigned int*) -> void* { return NULL; },
                         sheet, size, 4, &out) == NULL, "a missing font gives no sharp sheet");

    /* With no font installed the sheet is left alone. */
    void* buffer = sheet;
    unsigned bsize = size;
    font_ttf_restyle("Interface\\Fonts\\Test.bmp", [](const char*, unsigned int*) -> void* { return NULL; },
                     &buffer, &bsize);
    CHECK(buffer == sheet && bsize == size, "a missing font leaves the sheet as it was");
    free(sheet);

    if (failures == 0) printf("font_ttf: all checks passed\n");
    return failures ? 1 : 0;
}

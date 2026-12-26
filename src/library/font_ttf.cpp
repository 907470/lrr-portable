// SPDX-License-Identifier: LGPL-3.0-or-later
/* The font library, [library:font]. See font_ttf.h.
 *
 * Sheet format (gods98/font.c): the bitmap is split into 10 columns and 19
 * rows; the cell at (column, row) holds the glyph of character
 * 32 + row * 10 + column. Palette entry 0 is transparent. Palette entry 255
 * pads a cell: the game trims a glyph's width by the 255-pixels at the right
 * end of the cell's top row, so a glyph's advance is where that padding
 * starts.
 *
 * Only characters 32 to 122 are redrawn, and only in cells that already hold
 * a glyph: above 122 the sheets keep their accented letters in an order of
 * their own, which stay as drawn. */
#include "font_ttf.h"
#include "library/asset_report.h"
#include "library/game_folder.h"

#include <SDL3/SDL_log.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "stb_truetype.h" /* implemented in stb_truetype_impl.c */

#define FONT_TTF_PATH_A "MM\\fonts\\CourierPrime-Bold.ttf"
#define FONT_TTF_PATH_B "Data\\MM\\fonts\\CourierPrime-Bold.ttf"
#define GRID_W 10
#define GRID_H 19
#define LAST_CHAR 122

namespace {

unsigned le16(const unsigned char* p) { return p[0] | (p[1] << 8); }
unsigned le32(const unsigned char* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((unsigned)p[3] << 24); }

/* An uncompressed 8-bit BMP, located in a buffer. */
struct Sheet {
    int width = 0;
    int height = 0;         /* always positive; rows are stored bottom-up when flipped */
    bool bottomUp = true;
    int stride = 0;
    unsigned palette = 0;   /* offset of the palette (4 bytes per entry) */
    unsigned pixels = 0;    /* offset of the pixel data */
    unsigned colours = 256;
};

bool parse_sheet(const unsigned char* b, unsigned size, Sheet* s)
{
    if (size < 54 || b[0] != 'B' || b[1] != 'M') return false;
    unsigned dataOff = le32(b + 10);
    unsigned hdr = le32(b + 14);
    if (hdr < 40 || 14 + hdr > size) return false;
    int w = (int)le32(b + 18);
    int h = (int)le32(b + 22);
    if (le16(b + 26) != 1 || le16(b + 28) != 8 || le32(b + 30) != 0) return false;
    if (w <= 0 || h == 0) return false;
    s->bottomUp = h > 0;
    s->width = w;
    s->height = h > 0 ? h : -h;
    s->stride = (w + 3) & ~3;
    s->colours = le32(b + 46);
    if (s->colours == 0 || s->colours > 256) s->colours = 256;
    s->palette = 14 + hdr;
    s->pixels = dataOff;
    if (s->colours < 256) return false; /* the game's sheets always carry 256 */
    if ((uint64_t)s->palette + 4u * 256 > size) return false;
    if ((uint64_t)s->pixels + (uint64_t)s->stride * s->height > size) return false;
    return s->width >= GRID_W * 4 && s->height >= GRID_H * 4;
}

inline unsigned char* px(unsigned char* b, const Sheet& s, int x, int y)
{
    int row = s.bottomUp ? s.height - 1 - y : y;
    return b + s.pixels + (size_t)row * s.stride + x;
}

} // namespace

namespace {
char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
bool starts_with_nocase(const char* s, const char* word)
{
    for (; *word; s++, word++)
        if (lower(*s) != *word) return false;
    return true;
}
} // namespace

extern "C" int font_ttf_is_sheet_name(const char* fileName)
{
    if (!fileName) return 0;
    const char* base = fileName;
    for (const char* p = fileName; *p; p++)
        if (*p == '\\' || *p == '/') base = p + 1;
    size_t n = strlen(fileName);
    if (n < 5 || !starts_with_nocase(fileName + n - 4, ".bmp")) return 0;
    for (const char* p = base; *p; p++)
        if (starts_with_nocase(p, "font")) return 1;
    for (const char* p = fileName; p < base; p++)
        if (starts_with_nocase(p, "fonts") && (p == fileName || p[-1] == '\\' || p[-1] == '/') &&
            (p[5] == '\\' || p[5] == '/'))
            return 1;
    return 0;
}

extern "C" unsigned char* font_ttf_restyle_sheet(const unsigned char* ttf, unsigned int ttfSize,
                                                 const unsigned char* bmp, unsigned int bmpSize,
                                                 unsigned int* outSize)
{
    Sheet s;
    if (!ttf || ttfSize < 12 || !bmp || !parse_sheet(bmp, bmpSize, &s)) return NULL;

    stbtt_fontinfo info;
    int offset = stbtt_GetFontOffsetForIndex(ttf, 0);
    if (offset < 0 || !stbtt_InitFont(&info, ttf, offset)) return NULL;
    int ascent, descent, lineGap;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &lineGap);
    if (ascent - descent <= 0) return NULL;

    const int cw = s.width / GRID_W;
    const int ch = s.height / GRID_H;

    unsigned char* out = (unsigned char*)malloc(bmpSize);
    if (!out) return NULL;
    memcpy(out, bmp, bmpSize);

    /* Which palette entries the sheet uses, and its brightest ink colour. */
    bool used[256] = { false };
    for (int y = 0; y < s.height; y++)
        for (int x = 0; x < s.width; x++) used[*px(out, s, x, y)] = true;
    int inkIndex = -1;
    double bestLum = -1;
    unsigned char* pal = out + s.palette;
    for (int i = 1; i < 255; i++) {
        if (!used[i]) continue;
        double lum = 0.114 * pal[4 * i] + 0.587 * pal[4 * i + 1] + 0.299 * pal[4 * i + 2];
        if (lum > bestLum) { bestLum = lum; inkIndex = i; }
    }
    if (inkIndex < 0) { free(out); return NULL; }
    const unsigned char inkB = pal[4 * inkIndex], inkG = pal[4 * inkIndex + 1], inkR = pal[4 * inkIndex + 2];
    int midIndex = -1;
    for (int i = 254; i >= 1; i--)
        if (!used[i]) { midIndex = i; break; }
    if (midIndex >= 0) {
        pal[4 * midIndex] = (unsigned char)(inkB * 55 / 100);
        pal[4 * midIndex + 1] = (unsigned char)(inkG * 55 / 100);
        pal[4 * midIndex + 2] = (unsigned char)(inkR * 55 / 100);
        pal[4 * midIndex + 3] = 0;
    }

    /* Size the letters to the cell: the line (ascent to descent) fits the
     * cell height, and one glyph fits its width. */
    float scale = (float)(ch - 1) / (float)(ascent - descent);
    int adv, lsb;
    stbtt_GetCodepointHMetrics(&info, 'M', &adv, &lsb);
    if (adv * scale > cw - 1) scale = (float)(cw - 1) / (float)adv;
    if (scale <= 0) { free(out); return NULL; }
    const int baseline = 1 + (int)floorf(ascent * scale + 0.5f);
    int advance = (int)ceilf(adv * scale);
    if (advance < 1) advance = 1;
    if (advance > cw) advance = cw;
    const int glyphWidth = advance < cw ? advance + 1 : advance; /* one pixel of gap */

    for (int row = 0; row < GRID_H; row++) {
        for (int col = 0; col < GRID_W; col++) {
            const int code = 32 + row * GRID_W + col;
            if (code > LAST_CHAR) continue;
            const int cx = col * cw, cy = row * ch;
            bool hasInk = false;
            for (int y = 0; y < ch && !hasInk; y++)
                for (int x = 0; x < cw; x++) {
                    unsigned char v = *px(out, s, cx + x, cy + y);
                    if (v != 0 && v != 255) { hasInk = true; break; }
                }
            if (!hasInk && code != 32) continue;

            /* Blank the cell: transparent up to the glyph's width, padding after it. */
            for (int y = 0; y < ch; y++)
                for (int x = 0; x < cw; x++) *px(out, s, cx + x, cy + y) = x < glyphWidth ? 0 : 255;
            if (code == 32) continue;

            int x0, y0, x1, y1;
            stbtt_GetCodepointBitmapBox(&info, code, scale, scale, &x0, &y0, &x1, &y1);
            const int gw = x1 - x0, gh = y1 - y0;
            if (gw <= 0 || gh <= 0) continue;
            unsigned char* cover = (unsigned char*)calloc((size_t)gw * gh, 1);
            if (!cover) continue;
            stbtt_MakeCodepointBitmap(&info, cover, gw, gh, gw, scale, scale, code);
            const int ox = (glyphWidth - 1 - gw) / 2;
            for (int y = 0; y < gh; y++) {
                for (int x = 0; x < gw; x++) {
                    const int dx = ox + x, dy = baseline + y0 + y;
                    if (dx < 0 || dx >= glyphWidth || dy < 0 || dy >= ch) continue;
                    unsigned char c = cover[y * gw + x];
                    if (c >= 150) *px(out, s, cx + dx, cy + dy) = (unsigned char)inkIndex;
                    else if (c >= 64 && midIndex >= 0) *px(out, s, cx + dx, cy + dy) = (unsigned char)midIndex;
                }
            }
            free(cover);
        }
    }
    if (outSize) *outSize = bmpSize;
    return out;
}


/* [divergence:sharp-text] The same sheet drawn `K` times larger: each cell is
 * K x K times its size, the letters are drawn at that size with soft edges
 * (a few palette entries between black and the ink colour), and the glyphs
 * this library does not redraw are enlarged as they are. The game keeps
 * measuring and cutting the ordinary sheet; this one is only what is drawn. */
extern "C" unsigned char* font_ttf_hires_sheet(const unsigned char* ttf, unsigned int ttfSize,
                                               const unsigned char* bmp, unsigned int bmpSize,
                                               int K, unsigned int* outSize)
{
    Sheet s;
    if (K < 2 || K > 8 || !ttf || ttfSize < 12 || !bmp || !parse_sheet(bmp, bmpSize, &s)) return NULL;
    if ((long long)s.width * K > 16384 || (long long)s.height * K > 16384) return NULL;

    stbtt_fontinfo info;
    int offset = stbtt_GetFontOffsetForIndex(ttf, 0);
    if (offset < 0 || !stbtt_InitFont(&info, ttf, offset)) return NULL;
    int ascent, descent, lineGap;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &lineGap);
    if (ascent - descent <= 0) return NULL;

    const int cw = s.width / GRID_W;
    const int ch = s.height / GRID_H;
    const int W = s.width * K, H = s.height * K;
    const int stride = (W + 3) & ~3;

    /* The header and palette as they were, then the enlarged pixels. */
    const size_t total = (size_t)s.pixels + (size_t)stride * H;
    unsigned char* out = (unsigned char*)calloc(total, 1);
    if (!out) return NULL;
    memcpy(out, bmp, s.pixels);
    out[2] = (unsigned char)(total & 255); out[3] = (unsigned char)((total >> 8) & 255);
    out[4] = (unsigned char)((total >> 16) & 255); out[5] = (unsigned char)((total >> 24) & 255);
    out[18] = (unsigned char)(W & 255); out[19] = (unsigned char)((W >> 8) & 255);
    out[20] = (unsigned char)((W >> 16) & 255); out[21] = (unsigned char)((W >> 24) & 255);
    const int signedH = s.bottomUp ? H : -H;
    out[22] = (unsigned char)(signedH & 255); out[23] = (unsigned char)((signedH >> 8) & 255);
    out[24] = (unsigned char)((signedH >> 16) & 255); out[25] = (unsigned char)((signedH >> 24) & 255);
    memset(out + 34, 0, 4); /* image size: unspecified */
    Sheet o = s;
    o.width = W; o.height = H; o.stride = stride;

    bool used[256] = { false };
    for (int y = 0; y < s.height; y++)
        for (int x = 0; x < s.width; x++) {
            unsigned char v = *px((unsigned char*)bmp, s, x, y);
            used[v] = true;
            for (int dy = 0; dy < K; dy++)
                for (int dx = 0; dx < K; dx++) *px(out, o, x * K + dx, y * K + dy) = v;
        }

    unsigned char* pal = out + s.palette;
    int inkIndex = -1;
    double bestLum = -1;
    for (int i = 1; i < 255; i++) {
        if (!used[i]) continue;
        double lum = 0.114 * pal[4 * i] + 0.587 * pal[4 * i + 1] + 0.299 * pal[4 * i + 2];
        if (lum > bestLum) { bestLum = lum; inkIndex = i; }
    }
    if (inkIndex < 0) { free(out); return NULL; }
    const unsigned char inkB = pal[4 * inkIndex], inkG = pal[4 * inkIndex + 1], inkR = pal[4 * inkIndex + 2];

    /* Soft edges: up to RAMP unused entries, from dim to bright. */
    enum { RAMP = 6 };
    static const int level[RAMP] = { 20, 35, 50, 65, 80, 92 };
    int ramp[RAMP];
    int rampCount = 0;
    for (int i = 254; i >= 1 && rampCount < RAMP; i--)
        if (!used[i]) ramp[rampCount++] = i;
    for (int r = 0; r < rampCount; r++) {
        /* ramp[0] is the dimmest */
        const int idx = ramp[r], pct = level[r * RAMP / (rampCount ? rampCount : 1)];
        pal[4 * idx] = (unsigned char)(inkB * pct / 100);
        pal[4 * idx + 1] = (unsigned char)(inkG * pct / 100);
        pal[4 * idx + 2] = (unsigned char)(inkR * pct / 100);
        pal[4 * idx + 3] = 0;
    }

    /* The same sizing as the ordinary sheet, then drawn K times finer. */
    float scale = (float)(ch - 1) / (float)(ascent - descent);
    int adv, lsb;
    stbtt_GetCodepointHMetrics(&info, 'M', &adv, &lsb);
    if (adv * scale > cw - 1) scale = (float)(cw - 1) / (float)adv;
    if (scale <= 0) { free(out); return NULL; }
    const int baseline = 1 + (int)floorf(ascent * scale + 0.5f);
    int advance = (int)ceilf(adv * scale);
    if (advance < 1) advance = 1;
    if (advance > cw) advance = cw;
    const int glyphWidth = advance < cw ? advance + 1 : advance;
    const float fine = scale * (float)K;

    for (int row = 0; row < GRID_H; row++) {
        for (int col = 0; col < GRID_W; col++) {
            const int code = 32 + row * GRID_W + col;
            if (code > LAST_CHAR) continue;
            const int cx = col * cw, cy = row * ch;
            bool hasInk = false;
            for (int y = 0; y < ch && !hasInk; y++)
                for (int x = 0; x < cw; x++) {
                    unsigned char v = *px((unsigned char*)bmp, s, cx + x, cy + y);
                    if (v != 0 && v != 255) { hasInk = true; break; }
                }
            if (!hasInk && code != 32) continue;

            for (int y = 0; y < ch * K; y++)
                for (int x = 0; x < cw * K; x++)
                    *px(out, o, cx * K + x, cy * K + y) = x < glyphWidth * K ? 0 : 255;
            if (code == 32) continue;

            int x0, y0, x1, y1;
            stbtt_GetCodepointBitmapBox(&info, code, fine, fine, &x0, &y0, &x1, &y1);
            const int gw = x1 - x0, gh = y1 - y0;
            if (gw <= 0 || gh <= 0) continue;
            unsigned char* cover = (unsigned char*)calloc((size_t)gw * gh, 1);
            if (!cover) continue;
            stbtt_MakeCodepointBitmap(&info, cover, gw, gh, gw, fine, fine, code);
            const int ox = ((glyphWidth - 1) * K - gw) / 2;
            for (int y = 0; y < gh; y++) {
                for (int x = 0; x < gw; x++) {
                    const int dx = ox + x, dy = baseline * K + y0 + y;
                    if (dx < 0 || dx >= glyphWidth * K || dy < 0 || dy >= ch * K) continue;
                    const unsigned char c = cover[y * gw + x];
                    unsigned char* dst = px(out, o, cx * K + dx, cy * K + dy);
                    if (c >= 200 || rampCount == 0) {
                        if (c >= 128) *dst = (unsigned char)inkIndex;
                    } else if (c >= 24) {
                        *dst = (unsigned char)ramp[(c - 24) * rampCount / 176];
                    }
                }
            }
            free(cover);
        }
    }
    if (outSize) *outSize = (unsigned)total;
    return out;
}

namespace {
unsigned char* g_ttf = NULL;
unsigned g_ttfSize = 0;
bool g_tried = false;
} // namespace

namespace {
/* The font, looked up once. */
bool ensure_ttf(FontTtfLoader load)
{
    if (!g_tried) {
        g_tried = true;
        g_ttf = (unsigned char*)load(FONT_TTF_PATH_A, &g_ttfSize);
        if (!g_ttf) g_ttf = (unsigned char*)load(FONT_TTF_PATH_B, &g_ttfSize);
        /* The game's loader only reaches files by the paths the game itself
         * uses, and on iOS did not find one in MM beside Data (the font was
         * there, in the Documents folder). Look in the game folder directly. */
        if (!g_ttf) g_ttf = (unsigned char*)game_folder_load(FONT_TTF_PATH_A, &g_ttfSize);
        if (!g_ttf) g_ttf = (unsigned char*)game_folder_load(FONT_TTF_PATH_B, &g_ttfSize);
        if (g_ttf) SDL_Log("[assets] font: using Courier Prime Bold (%u bytes)", g_ttfSize);
    }
    return g_ttf != NULL;
}
} // namespace

extern "C" unsigned char* font_ttf_hires(const char* fileName, FontTtfLoader load, const void* bmp,
                                         unsigned int bmpSize, int scale, unsigned int* outSize)
{
    if (!load || !bmp || !font_ttf_is_sheet_name(fileName) || !ensure_ttf(load)) return NULL;
    unsigned char* hi = font_ttf_hires_sheet(g_ttf, g_ttfSize, (const unsigned char*)bmp, bmpSize, scale, outSize);
    if (hi) asset_report_note("font sheet (sharp)", fileName, "Courier Prime, drawn larger", NULL);
    return hi;
}

extern "C" void font_ttf_restyle(const char* fileName, FontTtfLoader load, void** buffer, unsigned int* size)
{
    if (!load || !buffer || !*buffer || !size || !font_ttf_is_sheet_name(fileName)) return;
    if (!ensure_ttf(load)) {
        asset_report_note("font sheet", fileName, NULL, FONT_TTF_PATH_A " or " FONT_TTF_PATH_B " (font not installed)");
        return;
    }
    unsigned int newSize = 0;
    unsigned char* restyled = font_ttf_restyle_sheet(g_ttf, g_ttfSize, (const unsigned char*)*buffer, *size, &newSize);
    if (!restyled) {
        asset_report_note("font sheet", fileName, NULL,
                          "the sheet is not an 8-bit bitmap with a 256-colour palette, so it keeps its own letters");
        return;
    }
    asset_report_note("font sheet", fileName, "Courier Prime", NULL);
    free(*buffer);
    *buffer = restyled;
    *size = newSize;
}

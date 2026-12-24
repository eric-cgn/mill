/* smooth.c: one glyph for Smooth Fonts, each pixel saying how much of it the outline
 * covers.  The outline is filled at 4 times the size in each direction by the same scan
 * converter as the 1-bit letters, and the bits in each 4 x 4 block are counted, which
 * gives 17 levels from 0 to 16.  A pixel is kept in 4 bits, so 15 and 16 are both 15,
 * drawn in the text's own color.  The scan converter takes glyphs under 250 pixels, in
 * cells that fit 64K, so a glyph too big for it at 4 times is filled at 2 times and its
 * 2 x 2 blocks counted, and failing that at the size itself.  MIT license. */
#include "tt.h"
#include <string.h>

static const uint8_t pop4[16] = { 0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4 };

TTGlyph *tt_smooth(TTFont *f, TTRaster *s, uint16_t ci, int16_t size)
{
	TTGlyph *g;
	uint8_t acc[256], *row, v, mask;
	int16_t adv, k, lk, ink = 0, w = 0, h = 0, rb = 0, bx0 = 0, by1 = 0, oy, by, i, i1, b, j, n, x;
	if (ci > TT_NOTDEF) return 0;
	adv = tt_advance(f, ci);
	for (k = size <= 48 ? 4 : 2; k; k >>= 1) {
		tt_scale(f, k * size);
		if (tt_load(f, ci)) { tt_scale(f, size); return 0; }
		s->grid = k;
		if (!f->np || (ink = tt_render(f, s)) != 0) break;
	}
	tt_scale(f, size);
	lk = k == 4 ? 2 : k == 2 ? 1 : 0;
	if (ink) {
		bx0 = s->ix0 >> lk; by1 = s->iy1 >> lk;
		w = (s->ix1 >> lk) - bx0 + 1; h = by1 - (s->iy0 >> lk) + 1; rb = (w + 1) >> 1;
	}
	g = tt_alloc(offsetof(TTGlyph, bits) + (uint16_t)(rb * h));
	if (!g) { for (i = s->iy0; h && i <= s->iy1; i++) tt_copyrow(s, i, 0, 0); return 0; }
	memset(g, 0, offsetof(TTGlyph, bits) + (uint16_t)(rb * h));
	g->adv = (uint8_t)(adv < 0 ? 0 : adv > 254 ? 254 : adv);
	if (!h) return g;
	g->left = (int8_t)((s->c0 >> lk) + bx0);
	g->top = (int8_t)((s->r0 >> lk) + by1 + 1);
	g->w = (uint8_t)w; g->h = (uint8_t)h; g->rowBytes = (uint8_t)rb;
	memset(acc, 0, sizeof acc);
	n = 8 >> lk;                        /* blocks a byte of the fill covers */
	mask = (uint8_t)((1 << k) - 1);
	for (oy = 0; oy < h; oy++) {
		/* a row of blocks, top first: its rows of the fill within the ink, counted and cleared */
		by = by1 - oy;
		i = by << lk; i1 = i + k - 1;
		if (i < s->iy0) i = s->iy0;
		if (i1 > s->iy1) i1 = s->iy1;
		for (; i <= i1; i++) {
			row = s->bits + (int16_t)(i * s->rb);
			for (b = s->ix0 >> 3; b <= s->ix1 >> 3; b++) {
				if (!(v = row[b])) continue;
				row[b] = 0;
				for (j = 0; j < n; j++) acc[b * n + j] += pop4[(v >> (8 - k * (j + 1))) & mask];
			}
		}
		row = g->bits + (int16_t)(oy * rb);
		for (x = 0; x < w; x++) {
			uint8_t c = (uint8_t)(acc[bx0 + x] << (4 - 2 * lk));
			acc[bx0 + x] = 0;
			if (c > 15) c = 15;
			row[x >> 1] |= x & 1 ? c : c << 4;
		}
	}
	return g;
}

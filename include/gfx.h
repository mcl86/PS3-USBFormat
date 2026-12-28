#include <math.h>
#include "font.h"
/* ---- drawing, in 1280x720 design units ---- */
static unsigned *cv;
static int cw, ch;
static float sc, ox, oy;

static void blend(int x, int y, unsigned color, int a)
{
	unsigned d = cv[y * cw + x], rb, g;
	rb = ((color & 0xFF00FF) * a + (d & 0xFF00FF) * (255 - a)) / 255;
	rb = ((((color >> 16) & 255) * a + ((d >> 16) & 255) * (255 - a)) / 255 << 16) |
	     (((color & 255) * a + (d & 255) * (255 - a)) / 255);
	g = (((color >> 8) & 255) * a + ((d >> 8) & 255) * (255 - a)) / 255;
	cv[y * cw + x] = rb | (g << 8);
}

static void rrect(float x, float y, float w, float h, float r, unsigned color)
{
	int x0 = ox + x * sc, y0 = oy + y * sc, pw = w * sc, ph = h * sc, i, j;
	float pr = r * sc;
	for (j = 0; j < ph; j++) {
		int Y = y0 + j, edge = j < pr || j >= ph - pr;
		if (Y < 0 || Y >= ch)
			continue;
		for (i = 0; i < pw; i++) {
			int X = x0 + i, a = 255;
			if (X < 0 || X >= cw)
				continue;
			if (edge && (i < pr || i >= pw - pr)) {	/* only corners need maths */
				float dx = i < pr ? pr - i - .5f : i + .5f - (pw - pr);
				float dy = j < pr ? pr - j - .5f : j + .5f - (ph - pr);
				float f = pr - sqrtf(dx * dx + dy * dy) + .5f;
				a = f <= 0 ? 0 : f >= 1 ? 255 : (int)(f * 255);
			}
			if (a == 255)
				cv[Y * cw + X] = color;
			else if (a)
				blend(X, Y, color, a);
		}
	}
}

static int next_code(const char **s)
{
	const unsigned char *p = (const unsigned char *)*s;
	int c = *p, n = c < 0x80 ? 1 : c < 0xE0 ? 2 : 3;
	if (n == 2)
		c = ((c & 31) << 6) | (p[1] & 63);
	else if (n == 3)
		c = ((c & 15) << 12) | ((p[1] & 63) << 6) | (p[2] & 63);
	*s += n;
	return c;
}

static int find(int code)
{
	int i;
	for (i = 0; i < NG; i++)
		if (glyphs[i].code == code)
			return i;
	return 0;
}

static float text_w(const char *s, float size)
{
	float w = 0;
	while (*s)
		w += glyphs[find(next_code(&s))].w * size / GH;
	return w;
}

/* Each glyph is scaled once per size and then reused, which keeps redraws fast. */
typedef struct { int g, h, w; unsigned char *a; } Cached;
static Cached cache[1024];
static int cached;

static Cached *glyph(int gi, int h)
{
	int i, j, u, v;
	Cached *c;
	float k = (float)h / GH;
	for (i = 0; i < cached; i++)
		if (cache[i].g == gi && cache[i].h == h)
			return &cache[i];
	if (cached == 1024)
		while (cached)
			free(cache[--cached].a);
	c = &cache[cached];
	c->g = gi;
	c->h = h;
	c->w = glyphs[gi].w * k + .5f;
	if (!(c->a = malloc(c->w * h + 1)))
		return NULL;
	cached++;
	for (j = 0; j < h; j++)
		for (i = 0; i < c->w; i++) {
			int sum = 0;
			for (v = 0; v < 4; v++)
				for (u = 0; u < 4; u++) {
					int gx = (i + (u + .5f) / 4) / k, gy = (j + (v + .5f) / 4) / k;
					if (gx < glyphs[gi].w && gy < GH)
						sum += alpha[glyphs[gi].off + gy * glyphs[gi].w + gx];
				}
			c->a[j * c->w + i] = sum / 16;
		}
	return c;
}

static void text(float x, float y, float size, unsigned color, const char *s)
{
	float px = ox + x * sc;
	int py = oy + y * sc, h = size * sc + .5f, i, j;
	while (*s) {
		int gi = find(next_code(&s));
		Cached *c = glyph(gi, h);
		if (!c)
			return;
		for (j = 0; j < h; j++)
			for (i = 0; i < c->w; i++) {
				int a = c->a[j * c->w + i], X = (int)px + i, Y = py + j;
				if (a && X >= 0 && X < cw && Y >= 0 && Y < ch)
					blend(X, Y, color, a);
			}
		px += glyphs[gi].w * size * sc / GH;
	}
}


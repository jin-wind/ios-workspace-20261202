/* Host check: isp->mirrored gives exactly the left-right mirror of the unmirrored output, rows unchanged
 * (preview cell path, magnified path, still demosaic; with and without turned). usage: test_mirror RAW W H */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "camera_isp.h"
static int rows_mode;
static int check(const uint8_t *a, const uint8_t *b, uint32_t w, uint32_t h, int bpp, const char *what)
{
	for (uint32_t y = 0; y < h; y++)
		for (uint32_t x = 0; x < w; x++)
			if (memcmp(a + ((size_t)y * w + x) * bpp, rows_mode ? b + ((size_t)(h - 1 - y) * w + x) * bpp :
			    b + ((size_t)y * w + (w - 1 - x)) * bpp, bpp) != 0) {
				printf("FAIL %s at %u,%u\n", what, x, y); return 1;
			}
	printf("PASS %s\n", what); return 0;
}
int main(int argc, char **argv)
{
	uint32_t w = atoi(argv[2]), h = atoi(argv[3]); size_t n = (size_t)w * 5 / 4 * h;
	uint8_t *raw = malloc(n); FILE *fp = fopen(argv[1], "rb"); if (fread(raw, 1, n, fp) != n) return 3; fclose(fp);
	struct hakios_camera_frame f = { 0 };
	f.width = w; f.height = h; f.stride = w * 5 / 4; f.format = 1; f.bayer = 3; f.black = 64;
	struct isp isp; isp_init(&isp); isp.wb[0] = 2; isp.wb[2] = 1.5f;
	int fails = 0;
	for (rows_mode = 0; rows_mode < 2; rows_mode++)
	for (int turned = 0; turned < 2; turned++) for (int z = 1; z <= 2; z++) {
		uint32_t ow = z == 1 ? w / 2 : w, oh = z == 1 ? h / 2 : h;   /* z 2: magnified (cw < width) */
		uint8_t *a = calloc(ow * oh, 4), *b = calloc(ow * oh, 4);
		char what[64];
		isp.turned = turned; isp.zoom = 1;
		isp.mirrored = isp.rows_flipped = false; isp_render_bgra(&isp, &f, raw, a, ow * 4, ow, oh, 0, oh);
		if (rows_mode) isp.rows_flipped = true; else isp.mirrored = true;
		isp_render_bgra(&isp, &f, raw, b, ow * 4, ow, oh, 0, oh);
		snprintf(what, sizeof what, "%s preview bgra %ux%u turned %d", rows_mode ? "rows" : "x", ow, oh, turned); fails += check(a, b, ow, oh, 4, what);
		/* still: Y plane must mirror exactly (chroma is per 2x2 pair: checked on Y) */
		uint8_t *ya = calloc(ow * oh, 1), *yb = calloc(ow * oh, 1), *uv = calloc(ow * oh, 1);
		isp.mirrored = isp.rows_flipped = false; isp_render_still_nv12(&isp, &f, raw, ya, ow, uv, ow, ow, oh, 0, oh, false);
		if (rows_mode) isp.rows_flipped = true; else isp.mirrored = true;
		isp_render_still_nv12(&isp, &f, raw, yb, ow, uv, ow, ow, oh, 0, oh, false);
		snprintf(what, sizeof what, "%s still Y %ux%u turned %d", rows_mode ? "rows" : "x", ow, oh, turned); fails += check(ya, yb, ow, oh, 1, what);
		free(a); free(b); free(ya); free(yb); free(uv);
	}
	return fails != 0;
}

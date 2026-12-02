/* Host fringe check: an achromatic synthetic scene (white, black strokes/discs, grey ramp; lens blur
 * sigma ~0.8 px) seen under an illuminant R/G 0.47 B/G 0.73, mosaiced BGGR RAW10, rendered by the
 * real camera_isp.c with the IMX766 tuning's colour matrix (lux 335, ~6800 K; lens shading off).
 * Any colour in the output is the processor's own: reports mean |chroma| and mean greenness
 * G-(R+B)/2 (8-bit) over edge pixels, for the preview (magnified) and the still path.
 * usage: test_fringe TUNING.isp OUTPREFIX */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "camera_isp.h"
enum { W = 1024, H = 768 };
static float scene[H][W], blurred[H][W];
static void write_ppm(const char *path, const uint8_t *rgb, int w, int h)
{
	FILE *o = fopen(path, "wb"); fprintf(o, "P6 %d %d 255\n", w, h); fwrite(rgb, 3, (size_t)w * h, o); fclose(o);
}
static void stats(const char *what, const uint8_t *rgb, int w, int h)
{
	double sum_c = 0, sum_g = 0, all_g = 0; long n = 0, all = 0, green_px = 0, magenta_px = 0;
	for (int y = 1; y < h - 1; y++) for (int x = 1; x < w - 1; x++) {
		const uint8_t *p = rgb + 3 * ((size_t)y * w + x);
		int lum = (p[0] + 2 * p[1] + p[2]) / 4;
		const uint8_t *l = p - 3, *r = p + 3, *u = p - 3 * w, *d = p + 3 * w;
		int grad = abs((l[1]) - (r[1])) + abs(u[1] - d[1]);
		double g = p[1] - (p[0] + p[2]) / 2.0, c = abs(p[0] - p[1]) + abs(p[2] - p[1]) + abs(p[0] - p[2]);
		all_g += g; all++;
		if (grad > 24) { sum_c += c / 3; sum_g += g; n++; green_px += g > 12; magenta_px += g < -12; }
		(void)lum;
	}
	printf("%-22s edge px %6ld: mean |chroma| %5.2f, mean greenness %+5.2f, green>12 %5.1f%%, magenta>12 %5.1f%% | all-pixel greenness %+5.2f\n",
	    what, n, sum_c / n, sum_g / n, 100.0 * green_px / n, 100.0 * magenta_px / n, all_g / all);
}
int main(int argc, char **argv)
{
	/* the scene: white; black text-like strokes at various angles; discs; a grey ramp band */
	for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
		float v = 0.9f;
		if (y > 600) v = 0.05f + 0.85f * x / W;                       /* ramp */
		for (int k = 0; k < 12; k++) {                                /* strokes of 1..6 px at angles */
			float a = k * 0.27f, cx = 80 + k * 75, cy = 300, nx = cosf(a), ny = sinf(a);
			float d = fabsf((x - cx) * nx + (y - cy) * ny), along = fabsf(-(x - cx) * ny + (y - cy) * nx);
			if (d < 0.5f + (k % 6) && along < 150) v = 0.04f;
		}
		for (int k = 0; k < 5; k++) {
			float dx = x - (100 + k * 200), dy = y - 520;
			if (dx * dx + dy * dy < 40 * 40) v = k & 1 ? 0.04f : 0.5f;
		}
		scene[y][x] = v;
	}
	const float g5[5] = { 0.054f, 0.244f, 0.403f, 0.244f, 0.054f };      /* sigma ~0.8 */
	static float tmp[H][W];
	for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
		float s = 0; for (int k = -2; k <= 2; k++) { int xx = x + k < 0 ? 0 : x + k >= W ? W - 1 : x + k; s += g5[k + 2] * scene[y][xx]; } tmp[y][x] = s; }
	for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
		float s = 0; for (int k = -2; k <= 2; k++) { int yy = y + k < 0 ? 0 : y + k >= H ? H - 1 : y + k; s += g5[k + 2] * tmp[yy][x]; } blurred[y][x] = s; }
	/* BGGR mosaic, illuminant R/G 0.47, B/G 0.73, white ~ 800 DN above black */
	static uint8_t raw[H * W * 5 / 4];
	for (int y = 0; y < H; y++) for (int x = 0; x < W; x += 4) {
		int v[4];
		for (int i = 0; i < 4; i++) {
			int xx = x + i, pos = (y & 1) * 2 + (xx & 1);
			float k = pos == 0 ? 0.73f : pos == 3 ? 0.47f : 1.0f;
			v[i] = 64 + (int)lrintf(800 * k * blurred[y][xx]);
		}
		uint8_t *g = raw + (size_t)y * (W * 5 / 4) + (x / 4) * 5;
		for (int i = 0; i < 4; i++) g[i] = (uint8_t)(v[i] >> 2);
		g[4] = (uint8_t)((v[0] & 3) | (v[1] & 3) << 2 | (v[2] & 3) << 4 | (v[3] & 3) << 6);
	}
	struct hakios_camera_frame f = { 0 };
	f.width = W; f.height = H; f.stride = W * 5 / 4; f.format = 1; f.bayer = 3; f.black = 64;
	struct isp isp; isp_init(&isp);
	if (!isp_load_tuning(&isp, argv[1])) { puts("LOAD FAIL"); return 2; }
	isp_tune(&isp, 335, 6800); isp.lsc.on = false;
	isp.wb[0] = 1 / 0.47f; isp.wb[2] = 1 / 0.73f;
	char path[512];
	/* preview: the magnified path at Dazz's 1504/1024 scale */
	int pw = (int)(W / 2 * 1.46875f), ph = (int)(H / 2 * 1.46875f);
	uint8_t *bgra = malloc((size_t)pw * ph * 4), *rgb = malloc((size_t)pw * ph * 3);
	isp_render_bgra(&isp, &f, raw, bgra, pw * 4, pw, ph, 0, ph);
	for (int i = 0; i < pw * ph; i++) { rgb[3 * i] = bgra[4 * i + 2]; rgb[3 * i + 1] = bgra[4 * i + 1]; rgb[3 * i + 2] = bgra[4 * i]; }
	stats("preview (magnified)", rgb, pw, ph);
	snprintf(path, sizeof path, "%s-preview.ppm", argv[2]); write_ppm(path, rgb, pw, ph);
	/* still: 2x the sensor (as 4032x3024 from 2048x1536), NV12 full range back to RGB with BT.601 */
	int sw = W * 2 - 32, sh = H * 2 - 24;
	uint8_t *y = malloc((size_t)sw * sh), *uv = malloc((size_t)sw * sh / 2 + sw), *srgb = malloc((size_t)sw * sh * 3);
	isp_render_still_nv12(&isp, &f, raw, y, sw, uv, sw, sw, sh, 0, sh, false);
	for (int j = 0; j < sh; j++) for (int i = 0; i < sw; i++) {
		float Y = y[(size_t)j * sw + i], cb = uv[(size_t)(j / 2) * sw + (i & ~1)] - 128.0f, cr = uv[(size_t)(j / 2) * sw + (i & ~1) + 1] - 128.0f;
		float R = Y + 1.402f * cr, G = Y - 0.344136f * cb - 0.714136f * cr, B = Y + 1.772f * cb;
		uint8_t *o = srgb + 3 * ((size_t)j * sw + i);
		o[0] = (uint8_t)(R < 0 ? 0 : R > 255 ? 255 : R + 0.5f); o[1] = (uint8_t)(G < 0 ? 0 : G > 255 ? 255 : G + 0.5f); o[2] = (uint8_t)(B < 0 ? 0 : B > 255 ? 255 : B + 0.5f);
	}
	stats("still (demosaic)", srgb, sw, sh);
	snprintf(path, sizeof path, "%s-still.ppm", argv[2]); write_ppm(path, srgb, sw, sh);
	return 0;
}

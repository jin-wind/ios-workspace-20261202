/* Host check of libhakios.media's ISP with a tuning file: AWB loop, CCT, tune, render a PPM.
 * usage: test_tuning RAW W H BAYER TUNING|- OUT.ppm [lux] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "camera_isp.h"
int main(int argc, char **argv)
{
	if (argc < 7) return 2;
	uint32_t w = atoi(argv[2]), h = atoi(argv[3]);
	FILE *fp = fopen(argv[1], "rb"); size_t n = (size_t)w * 5 / 4 * h;
	uint8_t *raw = malloc(n); if (fread(raw, 1, n, fp) != n) return 3; fclose(fp);
	struct hakios_camera_frame f = { 0 };
	f.width = w; f.height = h; f.stride = w * 5 / 4; f.format = 1; f.bayer = atoi(argv[4]); f.black = 64;
	struct isp isp; struct isp_stats st;
	isp_init(&isp);
	float lux = argc > 7 ? atof(argv[7]) : 250, cct = -1;
	bool tuned = strcmp(argv[5], "-") != 0;
	for (int i = 0; i < 60; i++) {
		isp_measure(&isp, &f, raw, &st);
		isp_awb(&isp, &st);
		if (i == 0 && tuned && !isp_load_tuning(&isp, argv[5])) { fprintf(stderr, "LOAD FAIL\n"); return 4; }
		if (tuned) {
			float c = isp_cct(&isp);
			c = c > 0 ? c : 5000;
			cct = cct < 0 ? c : cct * 0.97f + c * 0.03f;
			isp_tune(&isp, lux, cct);
		}
		if (i < 3 || i % 20 == 19)
			printf("iter %2d wb R %.3f B %.3f cct %.0f neutral %u/%u grey rg %.3f bg %.3f\n", i, isp.wb[0], isp.wb[2],
			    cct, st.neutral_cells, st.cells, st.grey[0], st.grey[1]);
	}
	if (tuned) printf("tuning: ccm lights %u lsc lights %u refs %u; ccm %.3f %.3f %.3f / %.3f %.3f %.3f / %.3f %.3f %.3f\n",
	    isp.tuning->ccm.lights, isp.tuning->lsc.lights, isp.tuning->refs, isp.ccm[0][0], isp.ccm[0][1], isp.ccm[0][2],
	    isp.ccm[1][0], isp.ccm[1][1], isp.ccm[1][2], isp.ccm[2][0], isp.ccm[2][1], isp.ccm[2][2]);
	uint32_t ow = w / 2, oh = h / 2;
	uint8_t *bgra = malloc((size_t)ow * oh * 4);
	isp.digital = 1;
	isp_render_bgra(&isp, &f, raw, bgra, ow * 4, ow, oh, 0, oh);
	FILE *o = fopen(argv[6], "wb"); fprintf(o, "P6 %u %u 255\n", ow, oh);
	double m[3] = {0};
	for (size_t i = 0; i < (size_t)ow * oh; i++) { uint8_t px[3] = { bgra[4*i+2], bgra[4*i+1], bgra[4*i] }; fwrite(px, 1, 3, o); for (int c=0;c<3;c++) m[c]+=px[c]; }
	fclose(o);
	printf("output mean R %.1f G %.1f B %.1f\n", m[0]/(ow*oh), m[1]/(ow*oh), m[2]/(ow*oh));
	return 0;
}

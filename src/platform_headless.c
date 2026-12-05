#include "nes.h"
#include <math.h>
/* Backend sem janela: usado nos testes automatizados. */
static long total_samples; static double sumsq;
int plat_init(int scale, int fullscreen) { (void)scale; (void)fullscreen; return 1; }
/* NES_PAD="quadro:mascara,quadro:mascara..." simula o controle nos testes (bits: A B Sel Start Up Down Left Right) */
int plat_frame(const u32 *f, u8 *pad) {
    static int fr, ev[64][2], n = -1;
    (void)f;
    if (n < 0) { n = 0; const char *e = getenv("NES_PAD"); while (e && *e && n < 64) { int a, b, k; if (sscanf(e, "%d:%x%n", &a, &b, &k) < 2) break; ev[n][0] = a; ev[n][1] = b; n++; e += k; if (*e == ',') e++; } }
    for (int i = 0; i < n; i++) if (fr >= ev[i][0]) *pad = (u8)ev[i][1];
    fr++; return 1;
}
void plat_audio(const int16_t *s, int n) { for (int i = 0; i < n; i++) sumsq += (double)s[i] * s[i]; total_samples += n; }
void plat_quit(void) { if (total_samples) fprintf(stderr, "audio: %ld amostras, rms=%.1f\n", total_samples, sqrt(sumsq / total_samples)); }

const char *plat_pick_rom(void) { return NULL; }

const char *plat_data_dir(void) { const char *e = getenv("NES_DATA"); return e ? e : ""; }

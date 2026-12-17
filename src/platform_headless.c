#include "nes.h"
#include <math.h>
/* Backend sem janela, usado nos testes automatizados.
 * NES_PAD / NES_HOT = "quadro:mascara,quadro:mascara..." simulam controle e atalhos (HOT: 1 = menu, 2 = avanco rapido). */
static long total_samples; static double sumsq;
static int script(const char *env, int fr, int def) {
    const char *e = getenv(env); int v = def, a, b, k;
    while (e && *e && sscanf(e, "%d:%x%n", &a, &b, &k) >= 2) { if (fr >= a) v = b; e += k; if (*e == ',') e++; }
    return v;
}
int plat_init(int scale, int fullscreen) { (void)scale; (void)fullscreen; return 1; }
void plat_poll(u8 *pad, int *hot, int *quit) {
    static int fr; *pad = (u8)script("NES_PAD", fr, 0); *hot = script("NES_HOT", fr, 0); *quit = 0; fr++;
}
void plat_present(const u32 *img, int w, int h) { (void)img; (void)w; (void)h; }
void plat_wait(double hz) { (void)hz; }
void plat_audio(const int16_t *s, int n) { for (int i = 0; i < n; i++) sumsq += (double)s[i] * s[i]; total_samples += n; }
void plat_quit(void) { if (total_samples) fprintf(stderr, "audio: %ld amostras, rms=%.1f\n", total_samples, sqrt(sumsq / total_samples)); }
const char *plat_pick_rom(void) { return NULL; }
const char *plat_data_dir(void) { const char *e = getenv("NES_DATA"); return e ? e : ""; }

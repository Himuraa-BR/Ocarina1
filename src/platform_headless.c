#include "nes.h"
#include <math.h>
/* Backend sem janela, usado nos testes automatizados.
 * NES_PAD / NES_HOT = "quadro:mascara,..." simulam controle e atalhos (HOT: 1 = menu, 2 = avanco rapido). */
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
void plat_default_keys(int *kb, int *pad) {
    static const int k[8] = {'X', 'Z', 0xA1, 0x0D, 0x26, 0x28, 0x25, 0x27};
    static const int p[8] = {0x2000, 0x1000, 0x20, 0x10, 0x1, 0x2, 0x4, 0x8};
    for (int i = 0; i < 8; i++) { kb[i] = k[i]; pad[i] = p[i]; }
}
int plat_capture(int kind, int *code) { (void)kind; (void)code; return 0; }
void plat_capture_mode(int on) { (void)on; }
const char *plat_key_name(int c) { static char b[16]; snprintf(b, sizeof b, "TECLA %d", c); return b; }
const char *plat_pad_name(int c) { static char b[16]; snprintf(b, sizeof b, "BOTAO %d", c); return b; }

#include "gfx.h"
#include <math.h>
#include "font.h"

Cfg cfg;
static const int FPS_LIST[5] = {30, 60, 90, 120, 240};
static const int FF_LIST[4] = {2, 3, 4, 8};

void cfg_default(void) { cfg.filter = 0; cfg.scan = 0; cfg.vign = 0; cfg.shadow = 0; cfg.sun = 0; cfg.sunk = 1; cfg.fps = 60; cfg.volume = 100; cfg.ff = 2; }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static void cfg_fix(void) {
    cfg.filter = clampi(cfg.filter, 0, 3); cfg.scan = clampi(cfg.scan, 0, 2); cfg.vign = clampi(cfg.vign, 0, 2);
    cfg.shadow = clampi(cfg.shadow, 0, 2); cfg.sun = clampi(cfg.sun, 0, 3); cfg.sunk = clampi(cfg.sunk, 0, 2); cfg.volume = clampi(cfg.volume, 0, 100);
    int ok = 0; for (int i = 0; i < 5; i++) if (cfg.fps == FPS_LIST[i]) ok = 1; if (!ok) cfg.fps = 60;
    ok = 0; for (int i = 0; i < 4; i++) if (cfg.ff == FF_LIST[i]) ok = 1; if (!ok) cfg.ff = 2;
}
void cfg_set(const char *kv) {
    char k[32]; int v;
    if (sscanf(kv, "%31[^=]=%d", k, &v) != 2) return;
    if (!strcmp(k, "filtro")) cfg.filter = v; else if (!strcmp(k, "linhas")) cfg.scan = v;
    else if (!strcmp(k, "vinheta")) cfg.vign = v; else if (!strcmp(k, "sombra")) cfg.shadow = v;
    else if (!strcmp(k, "sol")) cfg.sun = v; else if (!strcmp(k, "solforca")) cfg.sunk = v;
    else if (!strcmp(k, "fps")) cfg.fps = v; else if (!strcmp(k, "volume")) cfg.volume = v;
    else if (!strcmp(k, "avanco")) cfg.ff = v;
    cfg_fix();
}
void cfg_load(const char *path) { FILE *f = fopen(path, "r"); if (!f) return; char l[128]; while (fgets(l, sizeof l, f)) cfg_set(l); fclose(f); }
void cfg_save(const char *path) {
    FILE *f = fopen(path, "w"); if (!f) return;
    fprintf(f, "filtro=%d\nlinhas=%d\nvinheta=%d\nsombra=%d\nsol=%d\nsolforca=%d\nfps=%d\nvolume=%d\navanco=%d\n", cfg.filter, cfg.scan, cfg.vign, cfg.shadow, cfg.sun, cfg.sunk, cfg.fps, cfg.volume, cfg.ff);
    fclose(f);
}

/* ---------- utilidades de cor ---------- */
static inline u32 blend(u32 a, u32 b, u32 t) {   /* t 0..256 */
    u32 rb = (((a & 0xFF00FF) * (256 - t) + (b & 0xFF00FF) * t) >> 8) & 0xFF00FF;
    u32 g = (((a & 0x00FF00) * (256 - t) + (b & 0x00FF00) * t) >> 8) & 0x00FF00;
    return 0xFF000000u | rb | g;
}
static inline u32 scale_px(u32 p, u32 k) {      /* k 0..256 */
    u32 rb = (((p & 0xFF00FF) * k) >> 8) & 0xFF00FF, g = (((p & 0x00FF00) * k) >> 8) & 0x00FF00;
    return 0xFF000000u | rb | g;
}


/* ---------- sol: luz quente + sombras direcionais ----------
 * Tecnica de espaco de tela: cada pixel de CHAO (fundo transparente e sem sprite) "olha" na direcao do sol; se achar
 * um objeto (fundo opaco ou sprite) a ate "len" pixels, esta na sombra dele. Calibrado para a area de jogo do Zelda 1
 * (as 64 linhas de cima sao o painel e ficam de fora). */
void gfx_sun(u32 *img) {
    if (!cfg.sun) return;
    static const int SX[4] = {0, 2, 0, -2}, SY[4] = {0, 1, 2, 1}, LEN[4] = {0, 12, 6, 12};
    int sx = SX[cfg.sun], sy = SY[cfg.sun], len = LEN[cfg.sun];
    u32 k = cfg.sunk == 0 ? 205 : cfg.sunk == 1 ? 150 : 100;
    for (int y = 64; y < 240; y++)
        for (int x = 0; x < 256; x++) {
            int i = y * 256 + x, shadow = 0;
            u32 p = img[i];
            if (!bgmask[i] && !sprmask[i])
                for (int d = 1; d <= len; d++) {
                    int ox = x - d * sx / 2, oy = y - d * sy / 2;
                    if (ox < 0 || ox > 255 || oy < 64) break;
                    if (bgmask[oy * 256 + ox] || sprmask[oy * 256 + ox]) { shadow = 1; break; }
                }
            u32 r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
            if (shadow) { r = r * k >> 8; g = g * k >> 8; b = (b * k >> 8) + 14; }          /* sombra fria e azulada */
            else { r = r * 270 >> 8; g = g * 262 >> 8; b = b * 246 >> 8; }                    /* luz quente do sol */
            if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255;
            img[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
}

/* ---------- sombra nos sprites ---------- */
void gfx_shadow(u32 *img) {
    if (!cfg.shadow) return;
    u32 k = cfg.shadow == 1 ? 190 : 120;
    for (int y = 2; y < 240; y++)
        for (int x = 2; x < 256; x++)
            if (!sprmask[y * 256 + x] && sprmask[(y - 2) * 256 + (x - 2)]) img[y * 256 + x] = scale_px(img[y * 256 + x], k);
}

/* ---------- filtros ---------- */
static u32 tmp[256 * 240];
static u16 xi0[OUT_W], xi1[OUT_W], xf[OUT_W], yi0[OUT_H], yi1[OUT_H], yf[OUT_H];
static int tab_filter = -1;
static u16 *vig; static int vig_level = -1;

static void axis(u16 *i0, u16 *i1, u16 *fr, int n_out, int n_src, float sharp) {
    for (int o = 0; o < n_out; o++) {
        float s = (o + 0.5f) / 3.0f - 0.5f; int i = (int)floorf(s); float f = s - i;
        f = (f - 0.5f) * sharp + 0.5f; if (f < 0) f = 0; if (f > 1) f = 1;
        i0[o] = (u16)clampi(i, 0, n_src - 1); i1[o] = (u16)clampi(i + 1, 0, n_src - 1); fr[o] = (u16)(f * 256 + 0.5f);
    }
}
static void build_tables(void) {
    float sharp = (cfg.filter == 1 || cfg.filter == 3) ? 3.0f : 1.0f;
    axis(xi0, xi1, xf, OUT_W, 256, sharp); axis(yi0, yi1, yf, OUT_H, 240, sharp);
    tab_filter = cfg.filter;
}
static void build_vig(void) {
    if (!vig) vig = malloc(sizeof(u16) * OUT_W * OUT_H);
    float strength = cfg.vign == 1 ? 0.35f : 0.65f;
    for (int y = 0; y < OUT_H; y++)
        for (int x = 0; x < OUT_W; x++) {
            float dx = (x - OUT_W / 2.0f) / (OUT_W / 2.0f), dy = (y - OUT_H / 2.0f) / (OUT_H / 2.0f);
            float d = (dx * dx + dy * dy) / 2.0f, f = 1.0f - strength * powf(d, 1.2f);
            vig[y * OUT_W + x] = (u16)(clampi((int)(f * 256), 0, 256));
        }
    vig_level = cfg.vign;
}

void gfx_render(const u32 *a, const u32 *b, int t, u32 *out) {
    if (t <= 0) memcpy(tmp, a, sizeof tmp);
    else if (t >= 256) memcpy(tmp, b, sizeof tmp);
    else for (int i = 0; i < 256 * 240; i++) tmp[i] = blend(a[i], b[i], t);
    if (tab_filter != cfg.filter) build_tables();
    if (cfg.vign && vig_level != cfg.vign) build_vig();
    int crt = cfg.filter == 3, scan = cfg.scan > (crt ? 1 : 0) ? cfg.scan : (crt ? 1 : 0);
    for (int oy = 0; oy < OUT_H; oy++) {
        u32 *o = out + oy * OUT_W;
        if (cfg.filter == 0) { const u32 *r = tmp + (oy / 3) * 256; for (int ox = 0; ox < OUT_W; ox++) o[ox] = r[ox / 3]; }
        else {
            const u32 *r0 = tmp + yi0[oy] * 256, *r1 = tmp + yi1[oy] * 256; u32 fy = yf[oy];
            for (int ox = 0; ox < OUT_W; ox++) {
                u32 fx = xf[ox];
                u32 top = fx == 0 ? r0[xi0[ox]] : fx >= 256 ? r0[xi1[ox]] : blend(r0[xi0[ox]], r0[xi1[ox]], fx);
                if (fy == 0) { o[ox] = top; continue; }
                u32 bot = fx == 0 ? r1[xi0[ox]] : fx >= 256 ? r1[xi1[ox]] : blend(r1[xi0[ox]], r1[xi1[ox]], fx);
                o[ox] = fy >= 256 ? bot : blend(top, bot, fy);
            }
        }
        if (crt) for (int ox = 0; ox < OUT_W; ox++) {          /* mascara de fosforo RGB */
            u32 p = o[ox]; int ph = ox % 3;
            u32 r = ((p >> 16) & 255) * (ph == 0 ? 256 : 176) >> 8, g = ((p >> 8) & 255) * (ph == 1 ? 256 : 176) >> 8, bl = (p & 255) * (ph == 2 ? 256 : 176) >> 8;
            r = r * 320 >> 8; g = g * 320 >> 8; bl = bl * 320 >> 8;
            if (r > 255) r = 255; if (g > 255) g = 255; if (bl > 255) bl = 255;
            o[ox] = 0xFF000000u | (r << 16) | (g << 8) | bl;
        }
        u32 rowk = 256;
        if (scan && oy % 3 == 2) rowk = scan == 1 ? 200 : 130;
        if (cfg.vign || rowk != 256) for (int ox = 0; ox < OUT_W; ox++) {
            u32 k = cfg.vign ? (vig[oy * OUT_W + ox] * rowk) >> 8 : rowk;
            if (k != 256) o[ox] = scale_px(o[ox], k);
        }
    }
}

/* ---------- menu ---------- */
int menu_open;
static int sel, first_input;

static void glyph_rows(int ch, const unsigned char **rows, int *mark_kind, int *mark_x) {
    static unsigned char blank[7];
    *mark_kind = 0; *mark_x = 0;
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    for (unsigned i = 0; i < sizeof FONT / sizeof FONT[0]; i++) if (FONT[i].c == ch) { *rows = FONT[i].r; return; }
    *rows = blank;
}
static int utf8_next(const char **s, int *mark) {      /* devolve letra base; *mark: 1 agudo 2 til 3 circunflexo 4 cedilha */
    unsigned char c = (unsigned char)**s; *mark = 0; (*s)++;
    if (c != 0xC3) return c;
    unsigned char d = (unsigned char)**s; (*s)++;
    switch (d | 0x20 ? d : d) {
    case 0xA1: case 0x81: *mark = 1; return 'A'; case 0xA2: case 0x82: *mark = 3; return 'A';
    case 0xA3: case 0x83: *mark = 2; return 'A'; case 0xA7: case 0x87: *mark = 4; return 'C';
    case 0xA9: case 0x89: *mark = 1; return 'E'; case 0xAA: case 0x8A: *mark = 3; return 'E';
    case 0xAD: case 0x8D: *mark = 1; return 'I'; case 0xB3: case 0x93: *mark = 1; return 'O';
    case 0xB4: case 0x94: *mark = 3; return 'O'; case 0xB5: case 0x95: *mark = 2; return 'O';
    case 0xBA: case 0x9A: *mark = 1; return 'U';
    }
    return '?';
}
static void put(u32 *dst, int x, int y, u32 col) { if (x >= 0 && x < 256 && y >= 0 && y < 240) dst[y * 256 + x] = col; }
static int text_w(const char *s) { int n = 0, m; while (*s) { utf8_next(&s, &m); n++; } return n * 6; }
static void draw_text(u32 *dst, int x, int y, const char *s, u32 col) {
    int m;
    while (*s) {
        int ch = utf8_next(&s, &m); const unsigned char *rows; int mk, mx; glyph_rows(ch, &rows, &mk, &mx);
        for (int r = 0; r < 7; r++) for (int c = 0; c < 5; c++) if (rows[r] & (0x10 >> c)) put(dst, x + c, y + 1 + r, col);
        if (m == 1) put(dst, x + 3, y, col);
        else if (m == 2) { put(dst, x + 1, y, col); put(dst, x + 3, y, col); }
        else if (m == 3) { put(dst, x + 2, y, col); }
        else if (m == 4) put(dst, x + 2, y + 8, col);
        x += 6;
    }
}

typedef struct { const char *label; int n; const char *vals[5]; } Item;
static const Item ITEMS[] = {
    {"Filtro", 4, {"Nítido", "Suave", "Muito suave", "CRT"}},
    {"Linhas de varredura", 3, {"Desligado", "Leve", "Forte"}},
    {"Vinheta (sombra da tela)", 3, {"Desligado", "Suave", "Forte"}},
    {"Sombra nos sprites", 3, {"Desligado", "Leve", "Forte"}},
    {"Sol (sombras do cenário)", 4, {"Desligado", "Manhã", "Meio-dia", "Tarde"}},
    {"Força da sombra do sol", 3, {"Suave", "Média", "Forte"}},
    {"Taxa de quadros", 5, {"30", "60", "90", "120", "240"}},
    {"Volume", 11, {0}},
    {"Avanço rápido", 4, {"2x", "3x", "4x", "8x"}},
    {"Restaurar padrões", 0, {0}},
    {"Voltar ao jogo", 0, {0}},
};
#define NITEMS ((int)(sizeof ITEMS / sizeof ITEMS[0]))

static int item_get(int i) {
    switch (i) { case 0: return cfg.filter; case 1: return cfg.scan; case 2: return cfg.vign; case 3: return cfg.shadow;
    case 4: return cfg.sun; case 5: return cfg.sunk;
    case 6: for (int k = 0; k < 5; k++) if (FPS_LIST[k] == cfg.fps) return k; return 1;
    case 7: return cfg.volume / 10;
    case 8: for (int k = 0; k < 4; k++) if (FF_LIST[k] == cfg.ff) return k; return 0; }
    return 0;
}
static void item_set(int i, int v) {
    switch (i) { case 0: cfg.filter = v; break; case 1: cfg.scan = v; break; case 2: cfg.vign = v; break; case 3: cfg.shadow = v; break;
    case 4: cfg.sun = v; break; case 5: cfg.sunk = v; break;
    case 6: cfg.fps = FPS_LIST[v]; break; case 7: cfg.volume = v * 10; break; case 8: cfg.ff = FF_LIST[v]; break; }
    cfg_fix();
}
void menu_toggle(void) { menu_open = !menu_open; if (menu_open) { sel = 0; first_input = 1; } }
int menu_input(u8 pad) {
    static u8 prev; int r = 0;
    if (first_input) { prev = pad; first_input = 0; return 0; }
    u8 e = pad & ~prev; prev = pad;
    if (e & 0x10) sel = (sel + NITEMS - 1) % NITEMS;
    if (e & 0x20) sel = (sel + 1) % NITEMS;
    if ((e & 0xC0) && ITEMS[sel].n > 0) {
        int v = item_get(sel) + ((e & 0x80) ? 1 : -1), n = ITEMS[sel].n;
        item_set(sel, (v + n) % n); r |= 1;
    }
    if (e & 0x09) {                                        /* A ou Start */
        if (sel == NITEMS - 2) { cfg_default(); r |= 1; }
        else if (sel == NITEMS - 1) r |= 2;
    }
    if (e & 0x02) r |= 2;                                  /* B fecha */
    return r;
}
void menu_draw(const u32 *src, u32 *dst) {
    for (int i = 0; i < 256 * 240; i++) dst[i] = 0xFF000000u | ((src[i] >> 1) & 0x7F7F7F);
    for (int y = 10; y < 230; y++) for (int x = 8; x < 248; x++) dst[y * 256 + x] = 0xFF000000u | ((dst[y * 256 + x] >> 2) & 0x3F3F3F);
    const u32 WHITE = 0xFFFFFFFF, GOLD = 0xFFFFD040, GREY = 0xFFA0A0A0;
    draw_text(dst, (256 - text_w("OCARINA1 - OPÇÕES")) / 2, 18, "OCARINA1 - OPÇÕES", GOLD);
    for (int i = 0; i < NITEMS; i++) {
        int y = 36 + i * 14 + (i >= NITEMS - 2 ? 6 : 0);
        u32 col = i == sel ? GOLD : WHITE;
        if (i == sel) draw_text(dst, 12, y, ">", GOLD);
        draw_text(dst, 22, y, ITEMS[i].label, col);
        if (ITEMS[i].n > 0) {
            char buf[24]; const char *v;
            if (i == 7) { snprintf(buf, sizeof buf, "%d%%", cfg.volume); v = buf; }
            else v = ITEMS[i].vals[item_get(i)];
            char line[40]; snprintf(line, sizeof line, i == sel ? "< %s >" : "%s", v);
            draw_text(dst, 240 - text_w(line), y, line, i == sel ? GOLD : WHITE);
        }
    }
    draw_text(dst, 12, 207, "SETAS: ESCOLHER E MUDAR", GREY);
    draw_text(dst, 12, 218, "B / START / F1: VOLTAR AO JOGO", GREY);
}

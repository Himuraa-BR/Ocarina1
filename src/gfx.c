#include "gfx.h"
#include <math.h>
#include "font.h"

Cfg cfg;
int gfx_w = 768, gfx_h = 720;
#define CW 768
#define CH 720
static const int FPS_LIST[5] = {30, 60, 90, 120, 240};
static const int FF_LIST[4] = {2, 3, 4, 8};

void cfg_default(void) {
    cfg.filter = 0; cfg.scan = 0; cfg.vign = 0; cfg.shadow = 0; cfg.sun = 0; cfg.sunk = 1;
    cfg.fps = 60; cfg.volume = 100; cfg.ff = 2; cfg.ks = 4; cfg.showfps = 0; cfg.skipscroll = 1; cfg.dmove = 0;
}
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static void cfg_fix(void) {
    cfg.filter = clampi(cfg.filter, 0, 3); cfg.scan = clampi(cfg.scan, 0, 2); cfg.vign = clampi(cfg.vign, 0, 2);
    cfg.shadow = clampi(cfg.shadow, 0, 2); cfg.sun = clampi(cfg.sun, 0, 3); cfg.sunk = clampi(cfg.sunk, 0, 2);
    cfg.volume = clampi(cfg.volume, 0, 100); cfg.showfps = clampi(cfg.showfps, 0, 1); cfg.skipscroll = clampi(cfg.skipscroll, 0, 1); cfg.dmove = clampi(cfg.dmove, 0, 1);
    int ok = 0; for (int i = 0; i < 5; i++) if (cfg.fps == FPS_LIST[i]) ok = 1; if (!ok) cfg.fps = 60;
    ok = 0; for (int i = 0; i < 4; i++) if (cfg.ff == FF_LIST[i]) ok = 1; if (!ok) cfg.ff = 2;
    if (cfg.ks != 2 && cfg.ks != 4 && cfg.ks != 8) cfg.ks = 4;
}
void cfg_set(const char *kv) {
    char k[32]; int v;
    if (sscanf(kv, "%31[^=]=%d", k, &v) != 2) return;
    if (!strcmp(k, "filtro")) cfg.filter = v; else if (!strcmp(k, "linhas")) cfg.scan = v;
    else if (!strcmp(k, "vinheta")) cfg.vign = v; else if (!strcmp(k, "sombra")) cfg.shadow = v;
    else if (!strcmp(k, "sol")) cfg.sun = v; else if (!strcmp(k, "solforca")) cfg.sunk = v;
    else if (!strcmp(k, "escala")) cfg.ks = v; else if (!strcmp(k, "fpsmostra")) cfg.showfps = v;
    else if (!strcmp(k, "fps")) cfg.fps = v; else if (!strcmp(k, "volume")) cfg.volume = v;
    else if (!strcmp(k, "avanco")) cfg.ff = v;
    else if (!strcmp(k, "transicao")) cfg.skipscroll = v;
    else if (!strcmp(k, "movimento")) cfg.dmove = v;
    else if (!strncmp(k, "tecla", 5)) { int i = atoi(k + 5); if (i >= 0 && i < 8) km_key[i] = v; return; }
    else if (!strncmp(k, "botao", 5)) { int i = atoi(k + 5); if (i >= 0 && i < 8) km_pad[i] = v; return; }
    cfg_fix();
}
void cfg_load(const char *path) { FILE *f = fopen(path, "r"); if (!f) return; char l[128]; while (fgets(l, sizeof l, f)) cfg_set(l); fclose(f); }
void cfg_save(const char *path) {
    FILE *f = fopen(path, "w"); if (!f) return;
    fprintf(f, "filtro=%d\nlinhas=%d\nvinheta=%d\nsombra=%d\nsol=%d\nsolforca=%d\nescala=%d\nfpsmostra=%d\nfps=%d\nvolume=%d\navanco=%d\ntransicao=%d\nmovimento=%d\n",
            cfg.filter, cfg.scan, cfg.vign, cfg.shadow, cfg.sun, cfg.sunk, cfg.ks, cfg.showfps, cfg.fps, cfg.volume, cfg.ff, cfg.skipscroll, cfg.dmove);
    for (int i = 0; i < 8; i++) fprintf(f, "tecla%d=%d\nbotao%d=%d\n", i, km_key[i], i, km_pad[i]);
    fclose(f);
}

/* ---------- utilidades de cor ---------- */
static inline u32 blend(u32 a, u32 b, u32 t) {
    u32 rb = (((a & 0xFF00FF) * (256 - t) + (b & 0xFF00FF) * t) >> 8) & 0xFF00FF;
    u32 g = (((a & 0x00FF00) * (256 - t) + (b & 0x00FF00) * t) >> 8) & 0x00FF00;
    return 0xFF000000u | rb | g;
}
static inline u32 scale_px(u32 p, u32 k) {
    u32 rb = (((p & 0xFF00FF) * k) >> 8) & 0xFF00FF, g = (((p & 0x00FF00) * k) >> 8) & 0x00FF00;
    return 0xFF000000u | rb | g;
}

/* ---------- sol: luz quente + sombras direcionais ----------
 * Espaco de tela. A cor mais comum da area de jogo e tratada como chao; qualquer pixel de cor diferente
 * (arvore, pedra, parede, Link, inimigo) e um objeto que projeta sombra na direcao oposta ao sol.
 * Aproximacao: o jogo nao informa a altura dos objetos. As 64 linhas do painel ficam de fora. */
static u8 objm[256 * 240];
static u32 hist[4096], rep[4096];
void gfx_sun(u32 *img) {
    if (!cfg.sun) return;
    memset(hist, 0, sizeof hist);
    for (int y = 64; y < 240; y += 2)
        for (int x = 0; x < 256; x += 2) {
            u32 p = img[y * 256 + x];
            int key = (((p >> 16) & 255) >> 4) << 8 | (((p >> 8) & 255) >> 4) << 4 | ((p & 255) >> 4);
            hist[key]++; rep[key] = p;
        }
    int best = 0; for (int k = 1; k < 4096; k++) if (hist[k] > hist[best]) best = k;
    u32 fp = rep[best];
    int fr = (fp >> 16) & 255, fg = (fp >> 8) & 255, fb = fp & 255;
    for (int i = 0; i < 256 * 240; i++) {
        u32 p = img[i];
        int dif = abs((int)((p >> 16) & 255) - fr) + abs((int)((p >> 8) & 255) - fg) + abs((int)(p & 255) - fb);
        objm[i] = (dif > 40 || sprmask[i]) && i >= 64 * 256;
    }
    static const int SX[4] = {0, 2, 0, -2}, SY[4] = {0, 1, 2, 1}, LEN[4] = {0, 12, 6, 12};
    int sx = SX[cfg.sun], sy = SY[cfg.sun], len = LEN[cfg.sun];
    u32 k = cfg.sunk == 0 ? 205 : cfg.sunk == 1 ? 150 : 100;
    for (int y = 64; y < 240; y++)
        for (int x = 0; x < 256; x++) {
            int i = y * 256 + x, shadow = 0;
            u32 p = img[i];
            if (!objm[i])
                for (int d = 1; d <= len; d++) {
                    int ox = x - d * sx / 2, oy = y - d * sy / 2;
                    if (ox < 0 || ox > 255 || oy < 64) break;
                    if (objm[oy * 256 + ox]) { shadow = 1; break; }
                }
            u32 r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
            if (shadow) { r = r * k >> 8; g = g * k >> 8; b = (b * k >> 8) + 14; }
            else { r = r * 270 >> 8; g = g * 262 >> 8; b = b * 246 >> 8; }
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

/* ---------- escalonamento pixel-art (regra Scale2x/EPX, original deste projeto) ---------- */
static void epx2(const u32 *s, int w, int h, u32 *d) {
    int W2 = w * 2;
    for (int y = 0; y < h; y++) {
        int yu = y > 0 ? y - 1 : 0, yd = y < h - 1 ? y + 1 : h - 1;
        for (int x = 0; x < w; x++) {
            int xl = x > 0 ? x - 1 : 0, xr = x < w - 1 ? x + 1 : w - 1;
            u32 E = s[y * w + x], B = s[yu * w + x], H = s[yd * w + x], D = s[y * w + xl], F = s[y * w + xr];
            u32 *o = d + (2 * y) * W2 + 2 * x;
            o[0]      = (D == B && B != F && D != H) ? D : E;
            o[1]      = (B == F && B != D && F != H) ? F : E;
            o[W2]     = (D == H && D != B && H != F) ? D : E;
            o[W2 + 1] = (H == F && D != H && B != F) ? F : E;
        }
    }
}

/* ---------- filtros classicos ---------- */
static u32 tmp[256 * 240];
static u32 eA[512 * 480], eB[1024 * 960];
static u16 xi0[CW], xi1[CW], xf[CW], yi0[CH], yi1[CH], yf[CH];
static int tab_sharp = -1;
static u16 vig[MAXW * MAXH]; static int vig_w = -1, vig_h = -1, vig_lvl = -1;

static void axis(u16 *i0, u16 *i1, u16 *fr, int n_out, int n_src, float sharp) {
    for (int o = 0; o < n_out; o++) {
        float s = (o + 0.5f) * n_src / n_out - 0.5f; int i = (int)floorf(s); float f = s - i;
        f = (f - 0.5f) * sharp + 0.5f; if (f < 0) f = 0; if (f > 1) f = 1;
        i0[o] = (u16)clampi(i, 0, n_src - 1); i1[o] = (u16)clampi(i + 1, 0, n_src - 1); fr[o] = (u16)(f * 256 + 0.5f);
    }
}
static void build_vig(int W, int H) {
    float strength = cfg.vign == 1 ? 0.35f : 0.65f;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            float dx = (x - W / 2.0f) / (W / 2.0f), dy = (y - H / 2.0f) / (H / 2.0f);
            float d = (dx * dx + dy * dy) / 2.0f, f = 1.0f - strength * powf(d, 1.2f);
            vig[y * W + x] = (u16)(clampi((int)(f * 256), 0, 256));
        }
    vig_w = W; vig_h = H; vig_lvl = cfg.vign;
}

static void post(u32 *out) {
    int W = gfx_w, H = gfx_h, K = H / 240, crt = cfg.filter == 3;
    int scan = cfg.scan ? cfg.scan : (crt ? 1 : 0);
    if (cfg.vign && (vig_w != W || vig_h != H || vig_lvl != cfg.vign)) build_vig(W, H);
    for (int oy = 0; oy < H; oy++) {
        u32 *o = out + oy * W;
        if (crt) for (int ox = 0; ox < W; ox++) {              /* mascara de fosforo RGB */
            u32 p = o[ox]; int ph = ox % 3;
            u32 r = ((p >> 16) & 255) * (ph == 0 ? 256 : 176) >> 8, g = ((p >> 8) & 255) * (ph == 1 ? 256 : 176) >> 8, bl = (p & 255) * (ph == 2 ? 256 : 176) >> 8;
            r = r * 320 >> 8; g = g * 320 >> 8; bl = bl * 320 >> 8;
            if (r > 255) r = 255; if (g > 255) g = 255; if (bl > 255) bl = 255;
            o[ox] = 0xFF000000u | (r << 16) | (g << 8) | bl;
        }
        u32 rowk = 256;
        if (scan && oy % K == K - 1) rowk = scan == 1 ? 200 : 130;
        if (cfg.vign || rowk != 256) for (int ox = 0; ox < W; ox++) {
            u32 k = cfg.vign ? (vig[oy * W + ox] * rowk) >> 8 : rowk;
            if (k != 256) o[ox] = scale_px(o[ox], k);
        }
    }
}

void gfx_render(const u32 *a, const u32 *b, int t, u32 *out) {
    if (t <= 0) memcpy(tmp, a, sizeof tmp);
    else if (t >= 256) memcpy(tmp, b, sizeof tmp);
    else for (int i = 0; i < 256 * 240; i++) tmp[i] = blend(a[i], b[i], t);

    if (cfg.filter == 1) {                                      /* pixel-art suave: 2x, 4x ou 8x */
        int k = cfg.ks, levels = k == 2 ? 1 : k == 4 ? 2 : 3;
        const u32 *cur = tmp; int w = 256, h = 240, bi = 0;
        for (int l = 0; l < levels; l++) {
            u32 *dst = l == levels - 1 ? out : (bi ? eB : eA);
            epx2(cur, w, h, dst); cur = dst; w *= 2; h *= 2; bi ^= 1;
        }
        gfx_w = 256 * k; gfx_h = 240 * k;
    } else {
        gfx_w = CW; gfx_h = CH;
        int sharp = cfg.filter == 3 ? 3 : 1;
        if (tab_sharp != sharp) { axis(xi0, xi1, xf, CW, 256, sharp); axis(yi0, yi1, yf, CH, 240, sharp); tab_sharp = sharp; }
        for (int oy = 0; oy < CH; oy++) {
            u32 *o = out + oy * CW;
            if (cfg.filter == 0) { const u32 *r = tmp + (oy / 3) * 256; for (int ox = 0; ox < CW; ox++) o[ox] = r[ox / 3]; }
            else {
                const u32 *r0 = tmp + yi0[oy] * 256, *r1 = tmp + yi1[oy] * 256; u32 fy = yf[oy];
                for (int ox = 0; ox < CW; ox++) {
                    u32 fx = xf[ox];
                    u32 top = fx == 0 ? r0[xi0[ox]] : fx >= 256 ? r0[xi1[ox]] : blend(r0[xi0[ox]], r0[xi1[ox]], fx);
                    if (fy == 0) { o[ox] = top; continue; }
                    u32 bot = fx == 0 ? r1[xi0[ox]] : fx >= 256 ? r1[xi1[ox]] : blend(r1[xi0[ox]], r1[xi1[ox]], fx);
                    o[ox] = fy >= 256 ? bot : blend(top, bot, fy);
                }
            }
        }
    }
    post(out);
}

/* ---------- texto pequeno sobre a imagem (contador de FPS) ---------- */
static void glyph_rows(int ch, const unsigned char **rows, int *mark_kind, int *mark_x);
void gfx_overlay(u32 *out, const char *s) {
    int K = gfx_w / 256; if (K < 1) K = 1;
    int n = (int)strlen(s), x0 = 4 * K, y0 = 4 * K, w = n * 6 * K + 4 * K, h = 9 * K;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        int X = x0 + x, Y = y0 + y; if (X < gfx_w && Y < gfx_h) out[Y * gfx_w + X] = 0xFF000000u;
    }
    for (int i = 0; i < n; i++) {
        const unsigned char *rows; int mk, mx; glyph_rows(s[i], &rows, &mk, &mx);
        for (int r = 0; r < 7; r++) for (int c = 0; c < 5; c++) if (rows[r] & (0x10 >> c))
            for (int dy = 0; dy < K; dy++) for (int dx = 0; dx < K; dx++) {
                int X = x0 + 2 * K + (i * 6 + c) * K + dx, Y = y0 + K + r * K + dy;
                if (X < gfx_w && Y < gfx_h) out[Y * gfx_w + X] = 0xFFFFD040u;
            }
    }
}

/* ---------- menu ---------- */
int menu_open;
static int sel, first_input, page, csel, capturing, cap_wait, cap_frames;
#define NKEYROWS 18
static const char *NES_NAMES[8] = {"A", "B", "SELECT", "START", "CIMA", "BAIXO", "ESQUERDA", "DIREITA"};

static void glyph_rows(int ch, const unsigned char **rows, int *mark_kind, int *mark_x) {
    static unsigned char blank[7];
    *mark_kind = 0; *mark_x = 0;
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    for (unsigned i = 0; i < sizeof FONT / sizeof FONT[0]; i++) if (FONT[i].c == ch) { *rows = FONT[i].r; return; }
    *rows = blank;
}
static int utf8_next(const char **s, int *mark) {
    unsigned char c = (unsigned char)**s; *mark = 0; (*s)++;
    if (c != 0xC3) return c;
    unsigned char d = (unsigned char)**s; (*s)++;
    switch (d) {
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
        else if (m == 3) put(dst, x + 2, y, col);
        else if (m == 4) put(dst, x + 2, y + 8, col);
        x += 6;
    }
}

typedef struct { const char *label; int n; const char *vals[5]; } Item;
static const Item ITEMS[] = {
    {"Filtro", 4, {"Nítido", "Pixel-art suave", "Muito suave", "CRT"}},
    {"Escala pixel-art", 3, {"2x", "4x", "8x"}},
    {"Linhas de varredura", 3, {"Desligado", "Leve", "Forte"}},
    {"Vinheta (sombra da tela)", 3, {"Desligado", "Suave", "Forte"}},
    {"Sombra nos sprites", 3, {"Desligado", "Leve", "Forte"}},
    {"Sol (sombras do cenário)", 4, {"Desligado", "Manhã", "Meio-dia", "Tarde"}},
    {"Força da sombra do sol", 3, {"Suave", "Média", "Forte"}},
    {"Taxa de quadros", 5, {"30", "60", "90", "120", "240"}},
    {"Mostrar FPS", 2, {"Desligado", "Ligado"}},
    {"Volume", 11, {0}},
    {"Avanço rápido", 4, {"2x", "3x", "4x", "8x"}},
    {"Pular animação de tela", 2, {"Desligado", "Ligado"}},
    {"Movimento", 2, {"Clássico", "Moderno (diagonais)"}},
    {"Controles", 0, {0}},
    {"Restaurar padrões", 0, {0}},
    {"Voltar ao jogo", 0, {0}},
};
#define NITEMS ((int)(sizeof ITEMS / sizeof ITEMS[0]))

static int item_get(int i) {
    switch (i) {
    case 0: return cfg.filter;
    case 1: return cfg.ks == 2 ? 0 : cfg.ks == 4 ? 1 : 2;
    case 2: return cfg.scan; case 3: return cfg.vign; case 4: return cfg.shadow;
    case 5: return cfg.sun; case 6: return cfg.sunk;
    case 7: for (int k = 0; k < 5; k++) if (FPS_LIST[k] == cfg.fps) return k; return 1;
    case 8: return cfg.showfps;
    case 9: return cfg.volume / 10;
    case 10: for (int k = 0; k < 4; k++) if (FF_LIST[k] == cfg.ff) return k; return 0;
    case 11: return cfg.skipscroll;
    case 12: return cfg.dmove;
    }
    return 0;
}
static void item_set(int i, int v) {
    switch (i) {
    case 0: cfg.filter = v; break;
    case 1: cfg.ks = v == 0 ? 2 : v == 1 ? 4 : 8; break;
    case 2: cfg.scan = v; break; case 3: cfg.vign = v; break; case 4: cfg.shadow = v; break;
    case 5: cfg.sun = v; break; case 6: cfg.sunk = v; break;
    case 7: cfg.fps = FPS_LIST[v]; break;
    case 8: cfg.showfps = v; break;
    case 9: cfg.volume = v * 10; break;
    case 10: cfg.ff = FF_LIST[v]; break;
    case 11: cfg.skipscroll = v; break;
    case 12: cfg.dmove = v; break;
    }
    cfg_fix();
}

static void set_capture(int on) { capturing = on; plat_capture_mode(on); }
void menu_toggle(void) {
    menu_open = !menu_open;
    if (menu_open) { sel = 0; first_input = 1; page = 0; set_capture(0); }
    else set_capture(0);
}

/* pagina de controles: 16 linhas (2 por botao: teclado e controle), restaurar e voltar */
static int controls_input(u8 e) {
    if (cap_wait > 0) {                                   /* ignora as teclas ja apertadas ao abrir */
        int c; plat_capture(0, &c); plat_capture(1, &c);
        cap_wait--; return 0;
    }
    if (capturing) {
        int kind = csel % 2, code = 0;
        int rc = plat_capture(kind, &code);
        if (rc == 2) { set_capture(0); return 0; }
        if (rc == 1) {
            if (kind == 0) km_key[csel / 2] = code; else km_pad[csel / 2] = code;
            set_capture(0); return 1;
        }
        if (++cap_frames > 300) set_capture(0);            /* 5 s sem nada: cancela */
        return 0;
    }
    if (e & 0x10) csel = (csel + NKEYROWS - 1) % NKEYROWS;
    if (e & 0x20) csel = (csel + 1) % NKEYROWS;
    if (e & 0x09) {
        if (csel < 16) { set_capture(1); cap_wait = 12; cap_frames = 0; }
        else if (csel == 16) { plat_default_keys(km_key, km_pad); return 1; }
        else page = 0;
    }
    if (e & 0x02) page = 0;
    return 0;
}

int menu_input(u8 pad) {
    static u8 prev; int r = 0;
    if (first_input) { prev = pad; first_input = 0; return 0; }
    u8 e = pad & ~prev; prev = pad;
    if (page == 1) {
        if (controls_input(e)) r |= 1;
        return r;
    }
    if (e & 0x10) sel = (sel + NITEMS - 1) % NITEMS;
    if (e & 0x20) sel = (sel + 1) % NITEMS;
    if ((e & 0xC0) && ITEMS[sel].n > 0) {
        int v = item_get(sel) + ((e & 0x80) ? 1 : -1), n = ITEMS[sel].n;
        item_set(sel, (v + n) % n); r |= 1;
    }
    if (e & 0x09) {
        if (sel == NITEMS - 3) { page = 1; csel = 0; set_capture(0); }
        else if (sel == NITEMS - 2) { cfg_default(); plat_default_keys(km_key, km_pad); r |= 1; }
        else if (sel == NITEMS - 1) r |= 2;
    }
    if (e & 0x02) r |= 2;
    return r;
}

static void draw_controls(u32 *dst) {
    const u32 WHITE = 0xFFFFFFFF, GOLD = 0xFFFFD040, GREY = 0xFFA0A0A0;
    draw_text(dst, (256 - text_w("CONTROLES")) / 2, 10, "CONTROLES", GOLD);
    for (int r = 0; r < NKEYROWS; r++) {
        int y = 26 + r * 10 + (r >= 16 ? 6 : 0);
        u32 col = r == csel ? GOLD : WHITE;
        if (r == csel) draw_text(dst, 4, y, ">", GOLD);
        if (r < 16) {
            int i = r / 2; char lab[40];
            snprintf(lab, sizeof lab, "%s %s", NES_NAMES[i], r % 2 == 0 ? "TECLADO" : "CONTROLE");
            draw_text(dst, 12, y, lab, col);
            const char *v;
            if (capturing && r == csel) v = r % 2 == 0 ? "APERTE TECLA" : "APERTE BOTÃO";
            else v = r % 2 == 0 ? plat_key_name(km_key[i]) : plat_pad_name(km_pad[i]);
            draw_text(dst, 244 - text_w(v), y, v, col);
        } else {
            draw_text(dst, 12, y, r == 16 ? "RESTAURAR CONTROLES" : "VOLTAR", col);
        }
    }
    if (capturing) draw_text(dst, 12, 214, "ESC: CANCELAR (SO TECLADO)", GREY);
    else draw_text(dst, 12, 214, "A/START: MUDAR   B: VOLTAR", GREY);
}

void menu_draw(const u32 *src, u32 *dst) {
    for (int i = 0; i < 256 * 240; i++) dst[i] = 0xFF000000u | ((src[i] >> 1) & 0x7F7F7F);
    for (int y = 10; y < 230; y++) for (int x = 8; x < 248; x++) dst[y * 256 + x] = 0xFF000000u | ((dst[y * 256 + x] >> 2) & 0x3F3F3F);
    if (page == 1) { draw_controls(dst); return; }
    const u32 WHITE = 0xFFFFFFFF, GOLD = 0xFFFFD040, GREY = 0xFFA0A0A0;
    draw_text(dst, (256 - text_w("OCARINA1 - OPÇÕES")) / 2, 18, "OCARINA1 - OPÇÕES", GOLD);
    for (int i = 0; i < NITEMS; i++) {
        int y = 30 + i * 10 + (i >= NITEMS - 3 ? 6 : 0);
        u32 col = i == sel ? GOLD : WHITE;
        if (i == sel) draw_text(dst, 12, y, ">", GOLD);
        draw_text(dst, 22, y, ITEMS[i].label, col);
        if (ITEMS[i].n > 0) {
            char buf[24]; const char *v;
            if (i == 9) { snprintf(buf, sizeof buf, "%d%%", cfg.volume); v = buf; }
            else v = ITEMS[i].vals[item_get(i)];
            char line[40]; snprintf(line, sizeof line, i == sel ? "< %s >" : "%s", v);
            draw_text(dst, 240 - text_w(line), y, line, i == sel ? GOLD : WHITE);
        }
    }
    draw_text(dst, 12, 207, "SETAS: ESCOLHER E MUDAR", GREY);
    draw_text(dst, 12, 218, "B / START / F1: VOLTAR AO JOGO", GREY);
}

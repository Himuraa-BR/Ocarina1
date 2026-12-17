#include "nes.h"
u8 vram[0x800], palram[32], oam[256];
u16 nt_off[4];
u8 *chr_win[2];
int chr_is_ram, nmi_pending, frame_done;
u32 fb[256 * 240];
u8 sprmask[256 * 240];
u8 bgmask[256 * 240];

static u8 ctrl, mask, status, oamaddr, rdbuf, fine_x, wlatch;
static u16 v, t;
static int scanline = 261, line_dot = 0, a_done = 0;

/* paleta NTSC padrao do hardware */
static const u32 NESPAL[64] = {
0x666666,0x002A88,0x1412A7,0x3B00A4,0x5C007E,0x6E0040,0x6C0600,0x561D00,0x333500,0x0B4800,0x005200,0x004F08,0x00404D,0,0,0,
0xADADAD,0x155FD9,0x4240FF,0x7527FE,0xA01ACC,0xB71E7B,0xB53120,0x994E00,0x6B6D00,0x388700,0x0C9300,0x008F32,0x007C8D,0,0,0,
0xFFFEFF,0x64B0FF,0x9290FF,0xC676FF,0xF36AFF,0xFE6ECC,0xFE8170,0xEA9E22,0xBCBE00,0x88D800,0x5CE430,0x45E082,0x48CDDE,0x4F4F4F,0,0,
0xFFFEFF,0xC0DFFF,0xD3D2FF,0xE8C8FF,0xFBC2FF,0xFEC4EA,0xFECCC5,0xF7D8A5,0xE4E594,0xCFEF96,0xBDF4AB,0xB3F3CC,0xB5EBF2,0xB8B8B8,0,0};

static inline int palidx(u16 a) { int i = a & 0x1F; if ((i & 3) == 0) i &= 0x0F; return i; }
static u8 vram_rd(u16 a) {
    a &= 0x3FFF;
    if (a < 0x2000) return chr_win[a >> 12][a & 0xFFF];
    if (a < 0x3F00) return vram[nt_off[(a >> 10) & 3] + (a & 0x3FF)];
    return palram[palidx(a)];
}
static void vram_wr(u16 a, u8 val) {
    a &= 0x3FFF;
    if (a < 0x2000) { if (chr_is_ram) chr_win[a >> 12][a & 0xFFF] = val; }
    else if (a < 0x3F00) vram[nt_off[(a >> 10) & 3] + (a & 0x3FF)] = val;
    else palram[palidx(a)] = val;
}

u8 ppu_read(int reg) {
    u8 r = 0;
    switch (reg) {
    case 2: r = status; status &= ~0x80; wlatch = 0; break;
    case 4: r = oam[oamaddr]; break;
    case 7:
        if ((v & 0x3FFF) < 0x3F00) { r = rdbuf; rdbuf = vram_rd(v); }
        else { r = palram[palidx(v)]; rdbuf = vram_rd((u16)(v - 0x1000)); }
        v += (ctrl & 4) ? 32 : 1; break;
    }
    return r;
}
void ppu_oam_dma(u8 val) { oam[oamaddr++] = val; }
void ppu_write(int reg, u8 val) {
    switch (reg) {
    case 0: { u8 old = ctrl; ctrl = val; t = (t & ~0x0C00) | ((val & 3) << 10);
              if ((val & 0x80) && (status & 0x80) && !(old & 0x80)) nmi_pending = 1; } break;
    case 1: mask = val; break;
    case 3: oamaddr = val; break;
    case 4: oam[oamaddr++] = val; break;
    case 5:
        if (!wlatch) { t = (t & ~0x1F) | (val >> 3); fine_x = val & 7; wlatch = 1; }
        else { t = (t & ~0x73E0) | ((val & 7) << 12) | ((val & 0xF8) << 2); wlatch = 0; }
        break;
    case 6:
        if (!wlatch) { t = (t & 0x00FF) | ((val & 0x3F) << 8); wlatch = 1; }
        else { t = (t & 0xFF00) | val; v = t; wlatch = 0; }
        break;
    case 7: vram_wr(v, val); v += (ctrl & 4) ? 32 : 1; break;
    }
}

static void inc_y(void) {
    if ((v & 0x7000) != 0x7000) v += 0x1000;
    else {
        v &= ~0x7000; int y = (v & 0x3E0) >> 5;
        if (y == 29) { y = 0; v ^= 0x800; } else if (y == 31) y = 0; else y++;
        v = (v & ~0x3E0) | (y << 5);
    }
}

static void render_line(int y) {
    u32 *dst = &fb[y * 256];
    u8 pix[256 + 16]; memset(pix, 0, sizeof pix);
    int bg_on = mask & 0x08, sp_on = mask & 0x10;
    if (bg_on) {
        u16 vv = v; int cx = vv & 31, cy = (vv >> 5) & 31, nt = (vv >> 10) & 3, fy = (vv >> 12) & 7;
        u16 base = (ctrl & 0x10) ? 0x1000 : 0;
        for (int tl = 0; tl < 33; tl++) {
            u8 tile = vram_rd(0x2000 | (nt << 10) | (cy << 5) | cx);
            u8 at = vram_rd(0x23C0 | (nt << 10) | ((cy >> 2) << 3) | (cx >> 2));
            int pal = (at >> (((cy & 2) << 1) | (cx & 2))) & 3;
            u16 pa = base + tile * 16 + fy;
            u8 lo = vram_rd(pa), hi = vram_rd(pa + 8);
            for (int b = 0; b < 8; b++) {
                int px = tl * 8 + b - fine_x;
                if (px < 0 || px > 255) continue;
                int c = ((lo >> (7 - b)) & 1) | (((hi >> (7 - b)) & 1) << 1);
                pix[px] = c ? (u8)((pal << 2) | c) : 0;
            }
            if (++cx == 32) { cx = 0; nt ^= 1; }
        }
        if (!(mask & 2)) memset(pix, 0, 8);
    }
    u8 spx[256], s0[256]; memset(spx, 0, 256); memset(s0, 0, 256);
    if (sp_on) {
        int h = (ctrl & 0x20) ? 16 : 8, n = 0;
        for (int i = 0; i < 64; i++) {
            int row = y - (oam[i * 4] + 1);
            if (row < 0 || row >= h) continue;
            if (++n > 8) { status |= 0x20; break; }
            u8 tile = oam[i * 4 + 1], attr = oam[i * 4 + 2]; int sx = oam[i * 4 + 3];
            if (attr & 0x80) row = h - 1 - row;
            u16 base;
            if (h == 16) { base = (tile & 1) * 0x1000; tile &= 0xFE; if (row >= 8) { tile++; row -= 8; } }
            else base = (ctrl & 8) ? 0x1000 : 0;
            u16 pa = base + tile * 16 + row;
            u8 lo = vram_rd(pa), hi = vram_rd(pa + 8);
            for (int px = 0; px < 8; px++) {
                int bt = (attr & 0x40) ? px : 7 - px;
                int c = ((lo >> bt) & 1) | (((hi >> bt) & 1) << 1);
                int x = sx + px;
                if (!c || x > 255 || spx[x]) continue;
                if (!(mask & 4) && x < 8) continue;
                spx[x] = 0x80 | ((attr & 0x20) ? 0x40 : 0) | ((attr & 3) << 2) | c;
                if (i == 0) s0[x] = 1;
            }
        }
        if (bg_on) for (int x = 0; x < 255; x++) if (s0[x] && (pix[x] & 3)) { status |= 0x40; break; }
    }
    for (int x = 0; x < 256; x++) {
        int ci = palram[0];
        int bp = pix[x] & 3;
        sprmask[y * 256 + x] = 0; bgmask[y * 256 + x] = bp != 0;
        if (spx[x] && !(bp && (spx[x] & 0x40))) { ci = palram[0x10 + (spx[x] & 0x0F)]; sprmask[y * 256 + x] = 1; }
        else if (bp) ci = palram[pix[x] & 0x0F];
        dst[x] = 0xFF000000u | NESPAL[ci & 0x3F];
    }
}

static void event_a(void) {   /* "dot 257": fim da parte visivel da linha */
    int render = mask & 0x18;
    if (scanline < 240) render_line(scanline);
    if (render && (scanline < 240 || scanline == 261)) {
        if (scanline < 240) inc_y();
        v = (v & ~0x041F) | (t & 0x041F);
        if (scanline == 261) v = (v & ~0x7BE0) | (t & 0x7BE0);
    }
}
static void end_line(void) {
    scanline++;
    if (scanline == 241) { status |= 0x80; if (ctrl & 0x80) nmi_pending = 1; frame_done = 1; }
    else if (scanline == 262) scanline = 0;
    if (scanline == 261) status &= ~0xE0;
}
void ppu_advance(int dots) {
    line_dot += dots;
    for (;;) {
        if (!a_done && line_dot >= 257) { event_a(); a_done = 1; }
        if (line_dot >= 341) { line_dot -= 341; end_line(); a_done = 0; } else break;
    }
}

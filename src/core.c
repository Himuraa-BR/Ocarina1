#include "nes.h"
#include "gfx.h"
#include <time.h>

u8 A, X, Y, S = 0xFD;
u8 fC, fZ, fI = 1, fD, fV, fN;
int cyc;
u8 ram[0x800];

static u16 PC;
static u8 prgram[0x2000];
static int sram_dirty;
static u8 *prg, *chr, *chr_alloc;
static u32 prg_size, chr_size;
static u8 *prg_win[2];
static int mapper, hdr_vertical, battery;
static u8 pad_state, pad_shift, strobe;
static u8 *missing_seen; static FILE *missing_log;
static int use_blocks;
int km_key[8], km_pad[8];
static const char *fps_text(void) {
    static char b[16]; static clock_t t0; static int cnt, shown;
    cnt++; clock_t t = clock();
    if (t - t0 >= CLOCKS_PER_SEC) { shown = cnt; cnt = 0; t0 = t; }
    snprintf(b, sizeof b, "FPS %d", shown); return b;
}
static u32 cur_img[256 * 240], prev_img[256 * 240], menu_img[256 * 240], out_img[MAXW * MAXH];

/* ---------------- mapeadores ---------------- */
static u8 mm_shift = 0x10, mm_ctrl = 0x0C, mm_chr0, mm_chr1, mm_prg;

static void set_mirroring(int mode) { /* 0/1 single, 2 vertical, 3 horizontal */
    static const u16 M[4][4] = {{0,0,0,0},{0x400,0x400,0x400,0x400},{0,0x400,0,0x400},{0,0,0x400,0x400}};
    memcpy(nt_off, M[mode], sizeof nt_off);
}
static void mmc1_apply(void) {
    int nb = prg_size / 0x4000, mode = (mm_ctrl >> 2) & 3, b = mm_prg & 0xF;
    set_mirroring(mm_ctrl & 3);
    if (mode < 2) { b &= ~1; prg_win[0] = prg + (b % nb) * 0x4000; prg_win[1] = prg + ((b + 1) % nb) * 0x4000; }
    else if (mode == 2) { prg_win[0] = prg; prg_win[1] = prg + (b % nb) * 0x4000; }
    else { prg_win[0] = prg + (b % nb) * 0x4000; prg_win[1] = prg + (nb - 1) * 0x4000; }
    int nch = chr_size / 0x1000;
    if (mm_ctrl & 0x10) { chr_win[0] = chr + (mm_chr0 % nch) * 0x1000; chr_win[1] = chr + (mm_chr1 % nch) * 0x1000; }
    else { int c = (mm_chr0 & ~1) % nch; chr_win[0] = chr + c * 0x1000; chr_win[1] = chr + ((c + 1) % nch) * 0x1000; }
}
static void mapper_write(u16 a, u8 v) {
    if (mapper != 1) return;
    if (v & 0x80) { mm_shift = 0x10; mm_ctrl |= 0x0C; mmc1_apply(); return; }
    u8 sr = (mm_shift >> 1) | ((v & 1) << 4);
    if (mm_shift & 1) {
        switch ((a >> 13) & 3) { case 0: mm_ctrl = sr; break; case 1: mm_chr0 = sr; break;
                                 case 2: mm_chr1 = sr; break; case 3: mm_prg = sr; break; }
        mm_shift = 0x10; mmc1_apply();
    } else mm_shift = sr;
}

/* ---------------- barramento ---------------- */
u8 rd(u16 a) {
    if (a < 0x2000) return ram[a & 0x7FF];
    if (a >= 0x8000) return prg_win[(a >> 14) & 1][a & 0x3FFF];
    if (a < 0x4000) return ppu_read(a & 7);
    if (a >= 0x6000) return prgram[a & 0x1FFF];
    if (a == 0x4016) { u8 r = (pad_shift & 1) | 0x40; if (!strobe) pad_shift = (pad_shift >> 1) | 0x80; return r; }
    if (a == 0x4015) return apu_read(a);
    return 0;
}
void wr(u16 a, u8 v) {
    if (a < 0x2000) { ram[a & 0x7FF] = v; return; }
    if (a < 0x4000) { ppu_write(a & 7, v); return; }
    if (a >= 0x8000) { mapper_write(a, v); return; }
    if (a >= 0x6000) { prgram[a & 0x1FFF] = v; sram_dirty = 1; return; }
    if (a == 0x4014) { u16 base = (u16)(v << 8); for (int i = 0; i < 256; i++) ppu_oam_dma(rd((u16)(base + i))); cyc += 513; return; }
    if (a == 0x4016) { strobe = v & 1; pad_shift = pad_state; return; }
    if (a >= 0x4000 && a <= 0x4017) apu_write(a, v);
}

/* ---------------- loop principal ---------------- */
static inline void sync(void) { int c = cyc; cyc = 0; apu_run(c); ppu_advance(c * 3); }

static blockfn lookup(u16 pc) {
    if (!use_blocks || pc < 0x8000) return NULL;
    u32 off = (u32)(prg_win[(pc >> 14) & 1] - prg) + (pc & 0x3FFF);
    if (off < PRG_SIZE && blk_pc[off] == pc) return blk_fn[off];
    return NULL;
}
static void run_frame(void) {
    frame_done = 0;
    while (!frame_done) {
        if (nmi_pending) { nmi_pending = 0; push16(PC); push(getP(0)); fI = 1; PC = rd16(0xFFFA); cyc += 7; sync(); }
        blockfn f = lookup(PC);
        if (f) PC = f();
        else {
            if (missing_log && PC >= 0x8000) {
                u32 off = (u32)(prg_win[(PC >> 14) & 1] - prg) + (PC & 0x3FFF);
                if (!missing_seen[off]) { missing_seen[off] = 1; fprintf(missing_log, "%u %04X\n", off >> 14, PC); }
            }
            PC = step(PC);
        }
        sync();
    }
}

static u32 fnv(const u8 *d, u32 n) { u32 h = 2166136261u; while (n--) { h ^= *d++; h *= 16777619u; } return h; }

static char sav_path[1024];
static void load_sav(void) { FILE *f = fopen(sav_path, "rb"); if (f) { if (fread(prgram, 1, 0x2000, f)) {} fclose(f); } }
static void save_sav(void) {
    if (!battery || !sram_dirty) return;
    FILE *f = fopen(sav_path, "wb"); if (f) { fwrite(prgram, 1, 0x2000, f); fclose(f); sram_dirty = 0; }
}

static int file_exists(const char *p) { FILE *f = fopen(p, "rb"); if (f) fclose(f); return f != NULL; }
static int copy_file(const char *src, const char *dst) {
    FILE *a = fopen(src, "rb"); if (!a) return 0; FILE *b = fopen(dst, "wb"); if (!b) { fclose(a); return 0; }
    char buf[65536]; size_t n; int ok = 1;
    while ((n = fread(buf, 1, sizeof buf, a)) > 0) if (fwrite(buf, 1, n, b) != n) ok = 0;
    fclose(a); if (fclose(b)) ok = 0; return ok;
}

static int load_rom(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) { fprintf(stderr, "Nao consegui abrir %s\n", path); return 0; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    u8 *d = malloc(n); if (fread(d, 1, n, f) != (size_t)n) { fclose(f); return 0; } fclose(f);
    if (n < 16 || memcmp(d, "NES\x1A", 4)) { fprintf(stderr, "Arquivo nao e uma ROM iNES valida.\n"); return 0; }
    mapper = (d[6] >> 4) | (d[7] & 0xF0);
    hdr_vertical = d[6] & 1; battery = (d[6] >> 1) & 1;
    u8 *p = d + 16 + ((d[6] & 4) ? 512 : 0);
    prg_size = d[4] * 0x4000; chr_size = d[5] * 0x2000;
    if (mapper != 0 && mapper != 1) { fprintf(stderr, "Mapper %d nao suportado (so NROM e MMC1).\n", mapper); return 0; }
    prg = p;
    if (chr_size) { chr = p + prg_size; chr_is_ram = 0; }
    else { chr_size = 0x2000; chr = chr_alloc = calloc(1, chr_size); chr_is_ram = 1; }
    return 1;
}

static int dphase;
/* modo moderno: com duas direcoes (ex.: cima+direita) alterna um quadro vertical e um horizontal,
 * o que faz o Link andar em diagonal (em zigue-zague, um pouco mais devagar) */
static u8 dpad_fix(u8 p) {
    if ((p & 0x30) == 0 || (p & 0xC0) == 0) return p;
    dphase ^= 1;
    return dphase ? (u8)(p & ~0xC0) : (u8)(p & ~0x30);
}

static int scrolling(void) { int m = ram[0x12]; return m == 4 || m == 6 || m == 7; }   /* modos de rolagem de tela */

int main(int argc, char **argv) {
    const char *rom = NULL, *missing = NULL; int scale = 3, full = 0, dump_frames = -1, forget = 0; const char *dump = NULL, *dump_out = NULL; const char *sets[16]; int nsets = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--scale") && i + 1 < argc) scale = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--fullscreen")) full = 1;
        else if (!strcmp(argv[i], "--trace-missing") && i + 1 < argc) missing = argv[++i];
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) dump_frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--dump") && i + 1 < argc) dump = argv[++i];
        else if (!strcmp(argv[i], "--dump-out") && i + 1 < argc) dump_out = argv[++i];
        else if (!strcmp(argv[i], "--set") && i + 1 < argc && nsets < 16) sets[nsets++] = argv[++i];
        else if (!strcmp(argv[i], "--interp")) use_blocks = -1;
        else if (!strcmp(argv[i], "--trocar-rom")) forget = 1;
        else rom = argv[i];
    }
    /* A ROM escolhida na primeira vez fica guardada ao lado do exe (ocarina1.nes): nas proximas e direto pro jogo. */
    char stored[1100] = ""; const char *dd = plat_data_dir();
    if (dd && *dd) snprintf(stored, sizeof stored, "%s%s.nes", dd, APP_NAME);
    char ini[1100]; snprintf(ini, sizeof ini, "%s%s.ini", (dd ? dd : ""), APP_NAME);
    plat_default_keys(km_key, km_pad);
    cfg_default(); cfg_load(ini); for (int i = 0; i < nsets; i++) cfg_set(sets[i]);
    if (forget && *stored) remove(stored);
    int from_stored = 0;
    if (!rom && *stored && file_exists(stored)) { rom = stored; from_stored = 1; }
    if (!rom) rom = plat_pick_rom();
    if (!rom) { fprintf(stderr, "uso: %s [--scale N] [--fullscreen] [--interp] [--trace-missing arq] sua_rom.nes\n", argv[0]); return 1; }
    if (!load_rom(rom)) {
        if (from_stored) { remove(stored); rom = plat_pick_rom(); if (!rom || !load_rom(rom)) return 1; from_stored = 0; }
        else return 1;
    }
    if (*stored && !from_stored && strcmp(rom, stored) && copy_file(rom, stored)) rom = stored;
    snprintf(sav_path, sizeof sav_path, "%s.sav", rom);
    if (battery) load_sav();

    if (use_blocks == -1) use_blocks = 0;
    else if (PRG_SIZE && PRG_SIZE == prg_size && PRG_HASH == fnv(prg, prg_size)) use_blocks = 1;
    else { use_blocks = 0; fprintf(stderr, "[recomp] esta ROM nao e a que foi recompilada: usando o interpretador (funciona igual).\n"); }
    fprintf(stderr, "[recomp] modo: %s | mapper %d | PRG %uKB\n", use_blocks ? "codigo nativo recompilado" : "interpretador", mapper, prg_size / 1024);
    if (missing) { missing_log = fopen(missing, "w"); missing_seen = calloc(1, prg_size); }

    if (mapper == 1) { mmc1_apply(); }
    else {
        prg_win[0] = prg; prg_win[1] = prg + (prg_size > 0x4000 ? 0x4000 : 0);
        chr_win[0] = chr; chr_win[1] = chr + 0x1000; set_mirroring(hdr_vertical ? 2 : 3);
    }
    if (!plat_init(scale, full)) return 1;

    PC = rd16(0xFFFC); S = 0xFD; fI = 1; cyc = 7;
    int frames = 0, loops = 0, last_save = 0, first = 1, prevhot = 0; double acc = 0;
    for (;;) {
        u8 pad = 0; int hot = 0, quit = 0;
        plat_poll(&pad, &hot, &quit);
        if (quit) break;
        int edge = hot & ~prevhot; prevhot = hot;
        if (edge & HOT_MENU) { if (menu_open) cfg_save(ini); menu_toggle(); }
        if (menu_open) {                                   /* menu: o jogo fica pausado */
            int r = menu_input(pad);
            if (r & 2) { menu_toggle(); cfg_save(ini); }
            menu_draw(cur_img, menu_img);
            gfx_render(menu_img, menu_img, 256, out_img);
            plat_present(out_img, gfx_w, gfx_h); plat_wait(60.0988);
            if (dump_frames >= 0 && ++loops >= dump_frames) break;
            continue;
        }
        pad_state = cfg.dmove ? dpad_fix(pad) : pad;
        int speed = (hot & HOT_FF) ? cfg.ff : 1;           /* avanco rapido */
        for (int i = 0; i < speed; i++) {
            run_frame(); frames++;
            if (speed == 1) {
                for (int k = 0; k < apu_n; k++) apu_buf[k] = (int16_t)(apu_buf[k] * cfg.volume / 100);
                plat_audio(apu_buf, apu_n);
            }
            apu_n = 0;
        }
        int skipped = 0;
        if (cfg.skipscroll) for (int g = 0; g < 900 && scrolling(); g++) { run_frame(); frames++; apu_n = 0; skipped = 1; }
        memcpy(cur_img, fb, sizeof cur_img); gfx_sun(cur_img); gfx_shadow(cur_img);
        if (first || skipped) { memcpy(prev_img, cur_img, sizeof prev_img); first = 0; }
        double hz = 60.0988; int n;
        if (speed > 1) { n = 1; hz *= speed; acc = 0; }
        else { acc += cfg.fps / 60.0; n = (int)acc; acc -= n; }   /* quadros exibidos por quadro do jogo */
        if (n == 0) plat_wait(hz);
        for (int k = 1; k <= n; k++) {
            gfx_render(prev_img, cur_img, k * 256 / n, out_img);   /* mistura de quadros p/ 90/120/240 */
            if (cfg.showfps) { gfx_overlay(out_img, fps_text()); }
            plat_present(out_img, gfx_w, gfx_h); plat_wait(hz * n);
        }
        memcpy(prev_img, cur_img, sizeof prev_img);
        if (frames - last_save >= 300) { save_sav(); last_save = frames; }
        if (dump_frames >= 0 && ++loops >= dump_frames) break;
    }
    if (dump_out) { FILE *o = fopen(dump_out, "wb"); if (o) { fprintf(o, "P6\n%d %d\n255\n", gfx_w, gfx_h);
        for (int i = 0; i < gfx_w * gfx_h; i++) { u8 c[3] = {out_img[i] >> 16, out_img[i] >> 8, out_img[i]}; fwrite(c, 1, 3, o); } fclose(o); } }
    if (dump) { FILE *o = fopen(dump, "wb"); if (o) { fprintf(o, "P6\n256 240\n255\n");
        for (int i = 0; i < 256 * 240; i++) { u8 c[3] = {fb[i] >> 16, fb[i] >> 8, fb[i]}; fwrite(c, 1, 3, o); } fclose(o); } }
    if (getenv("NES_DEBUG")) { fprintf(stderr,"PC=%04X S=%02X mm ctrl=%02X prg=%02X pal:",PC,S,mm_ctrl,mm_prg); for(int i=0;i<8;i++)fprintf(stderr," %02X",palram[i]); fprintf(stderr," vram:"); for(int i=0;i<8;i++)fprintf(stderr," %02X",vram[i]); fprintf(stderr," chr:"); for(int i=16;i<24;i++)fprintf(stderr," %02X",chr[i]); fprintf(stderr,"\n"); }
    if (dump_frames >= 0) fprintf(stderr, "frames=%d fbhash=%08x\n", frames, fnv((u8 *)fb, sizeof fb));
    save_sav(); plat_quit();
    if (missing_log) fclose(missing_log);
    return 0;
}

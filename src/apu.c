#include "nes.h"
int16_t apu_buf[8192]; int apu_n;

static const u8 LEN[32] = {10,254,20,2,40,4,80,6,160,8,60,10,14,12,26,14,12,16,24,18,48,20,96,22,192,24,72,26,16,28,32,30};
static const u16 NOISEP[16] = {4,8,16,32,64,96,128,160,202,254,380,508,762,1016,2034,4068};
static const u8 DUTY[4][8] = {{0,1,0,0,0,0,0,0},{0,1,1,0,0,0,0,0},{0,1,1,1,1,0,0,0},{1,0,0,1,1,1,1,1}};

typedef struct { int en, duty, halt, cv, vol, per, tim, pos, len; int es, ed, edec;
                 int sen, sper, sneg, ssh, srel, sdiv; } Pulse;
static Pulse pl[2];
static struct { int en, ctrl, lrv, lc, lrel, per, tim, pos, len; } tri;
static struct { int en, halt, cv, vol, mode, per, tim, len, es, ed, edec; u16 sr; } nz_ch = {.sr = 1};
static int dmc_level, fc_mode, fc_cyc, fc_step, odd;
static double hp_x, hp_y; static int samp_acc;

static int env_out(int cv, int vol, int decay) { return cv ? vol : decay; }
static void clock_env(int *es, int *ed, int *edec, int halt, int vol) {
    if (*es) { *es = 0; *edec = 15; *ed = vol; }
    else if (*ed > 0) (*ed)--;
    else { *ed = vol; if (*edec > 0) (*edec)--; else if (halt) *edec = 15; }
}
static int sweep_target(int i) {
    int d = pl[i].per >> pl[i].ssh;
    return pl[i].sneg ? pl[i].per - d - (i == 0) : pl[i].per + d;
}
static int sweep_mute(int i) { return pl[i].per < 8 || sweep_target(i) > 0x7FF; }
static void quarter(void) {
    for (int i = 0; i < 2; i++) clock_env(&pl[i].es, &pl[i].ed, &pl[i].edec, pl[i].halt, pl[i].vol);
    clock_env(&nz_ch.es, &nz_ch.ed, &nz_ch.edec, nz_ch.halt, nz_ch.vol);
    if (tri.lrel) tri.lc = tri.lrv; else if (tri.lc > 0) tri.lc--;
    if (!tri.ctrl) tri.lrel = 0;
}
static void half(void) {
    for (int i = 0; i < 2; i++) {
        if (!pl[i].halt && pl[i].len > 0) pl[i].len--;
        if (pl[i].sdiv == 0 && pl[i].sen && pl[i].ssh && !sweep_mute(i)) pl[i].per = sweep_target(i);
        if (pl[i].sdiv == 0 || pl[i].srel) { pl[i].sdiv = pl[i].sper; pl[i].srel = 0; } else pl[i].sdiv--;
    }
    if (!tri.ctrl && tri.len > 0) tri.len--;
    if (!nz_ch.halt && nz_ch.len > 0) nz_ch.len--;
}

void apu_write(u16 a, u8 v) {
    int i = (a >= 0x4004) ? 1 : 0;
    switch (a) {
    case 0x4000: case 0x4004: pl[i].duty = v >> 6; pl[i].halt = (v >> 5) & 1; pl[i].cv = (v >> 4) & 1; pl[i].vol = v & 15; break;
    case 0x4001: case 0x4005: pl[i].sen = v >> 7; pl[i].sper = (v >> 4) & 7; pl[i].sneg = (v >> 3) & 1; pl[i].ssh = v & 7; pl[i].srel = 1; break;
    case 0x4002: case 0x4006: pl[i].per = (pl[i].per & 0x700) | v; break;
    case 0x4003: case 0x4007: pl[i].per = (pl[i].per & 0xFF) | ((v & 7) << 8);
        if (pl[i].en) pl[i].len = LEN[v >> 3];
        pl[i].pos = 0; pl[i].es = 1; break;
    case 0x4008: tri.ctrl = v >> 7; tri.lrv = v & 0x7F; break;
    case 0x400A: tri.per = (tri.per & 0x700) | v; break;
    case 0x400B: tri.per = (tri.per & 0xFF) | ((v & 7) << 8); if (tri.en) tri.len = LEN[v >> 3]; tri.lrel = 1; break;
    case 0x400C: nz_ch.halt = (v >> 5) & 1; nz_ch.cv = (v >> 4) & 1; nz_ch.vol = v & 15; break;
    case 0x400E: nz_ch.mode = v >> 7; nz_ch.per = NOISEP[v & 15]; break;
    case 0x400F: if (nz_ch.en) nz_ch.len = LEN[v >> 3]; nz_ch.es = 1; break;
    case 0x4011: dmc_level = v & 0x7F; break;
    case 0x4015:
        pl[0].en = v & 1; pl[1].en = (v >> 1) & 1; tri.en = (v >> 2) & 1; nz_ch.en = (v >> 3) & 1;
        if (!pl[0].en) pl[0].len = 0;
        if (!pl[1].en) pl[1].len = 0;
        if (!tri.en) tri.len = 0;
        if (!nz_ch.en) nz_ch.len = 0;
        break;
    case 0x4017: fc_mode = (v >> 7) & 1; fc_cyc = 0; fc_step = 0; if (fc_mode) { quarter(); half(); } break;
    }
}
u8 apu_read(u16 a) {
    (void)a;
    return (pl[0].len > 0) | ((pl[1].len > 0) << 1) | ((tri.len > 0) << 2) | ((nz_ch.len > 0) << 3);
}

static void tick_cpu_cycle(void) {
    static const int S4[4] = {7457, 14913, 22371, 29829}, S5[4] = {7457, 14913, 22371, 37281};
    const int *st = fc_mode ? S5 : S4;
    fc_cyc++;
    if (fc_step < 4 && fc_cyc == st[fc_step]) {
        int s = fc_step;
        if (!fc_mode) { quarter(); if (s == 1 || s == 3) half(); }
        else if (s != 3) { quarter(); if (s == 1) half(); }
        else { quarter(); half(); }
        fc_step++;
        if (fc_step == 4) { fc_step = 0; fc_cyc = 0; }
    }
    if (tri.tim > 0) tri.tim--;
    else { tri.tim = tri.per; if (tri.len > 0 && tri.lc > 0) tri.pos = (tri.pos + 1) & 31; }
    odd ^= 1;
    if (odd) {
        for (int i = 0; i < 2; i++) {
            if (pl[i].tim > 0) pl[i].tim--; else { pl[i].tim = pl[i].per; pl[i].pos = (pl[i].pos + 1) & 7; }
        }
        if (nz_ch.tim > 0) nz_ch.tim--;
        else {
            nz_ch.tim = nz_ch.per;
            int fbk = (nz_ch.sr & 1) ^ ((nz_ch.sr >> (nz_ch.mode ? 6 : 1)) & 1);
            nz_ch.sr = (u16)((nz_ch.sr >> 1) | (fbk << 14));
        }
    }
}
static double mix(void) {
    int p[2];
    for (int i = 0; i < 2; i++)
        p[i] = (pl[i].en && pl[i].len > 0 && DUTY[pl[i].duty][pl[i].pos] && !sweep_mute(i))
               ? env_out(pl[i].cv, pl[i].vol, pl[i].edec) : 0;
    int tr = (tri.len > 0 && tri.lc > 0 && tri.per >= 2) ? (tri.pos < 16 ? 15 - tri.pos : tri.pos - 16) : 0;
    int nz = (nz_ch.len > 0 && !(nz_ch.sr & 1)) ? env_out(nz_ch.cv, nz_ch.vol, nz_ch.edec) : 0;
    return 0.00752 * (p[0] + p[1]) + 0.00851 * tr + 0.00494 * nz + 0.00335 * dmc_level;
}
void apu_run(int cycles) {
    while (cycles--) {
        tick_cpu_cycle();
        samp_acc += 44100;
        if (samp_acc >= 1789773) {
            samp_acc -= 1789773;
            double x = mix(), y = x - hp_x + 0.995 * hp_y; hp_x = x; if (y < 1e-9 && y > -1e-9) y = 0; hp_y = y;
            if (apu_n < 8192) apu_buf[apu_n++] = (int16_t)(y * 40000.0);
        }
    }
}

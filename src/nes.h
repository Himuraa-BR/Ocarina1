#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef int8_t s8; typedef uint16_t u16; typedef uint32_t u32;

/* ---- CPU 6502 ---- */
extern u8 A, X, Y, S;
extern u8 fC, fZ, fI, fD, fV, fN;
extern int cyc;                 /* ciclos acumulados desde o ultimo sync */
extern u8 ram[0x800];
u8 rd(u16 a);
void wr(u16 a, u8 v);
static inline u16 rd16(u16 a)  { return rd(a) | (rd((u16)(a + 1)) << 8); }
static inline u16 rd16zp(u8 a) { return rd(a) | (rd((u8)(a + 1)) << 8); }
static inline void push(u8 v)  { ram[0x100 + S] = v; S--; }
static inline u8 pull(void)    { S++; return ram[0x100 + S]; }
static inline void push16(u16 v) { push(v >> 8); push((u8)v); }
static inline u16 pull16(void) { u8 l = pull(); u8 h = pull(); return l | (h << 8); }
static inline u8 getP(int brk) { return fC | (fZ << 1) | (fI << 2) | (fD << 3) | (brk ? 0x10 : 0) | 0x20 | (fV << 6) | (fN << 7); }
static inline void setP(u8 p)  { fC = p & 1; fZ = (p >> 1) & 1; fI = (p >> 2) & 1; fD = (p >> 3) & 1; fV = (p >> 6) & 1; fN = p >> 7; }
static inline void nz(u8 v)    { fZ = !v; fN = v >> 7; }
static inline void adc(u8 m)   { unsigned r = A + m + fC; fV = ((~(A ^ m) & (A ^ r)) & 0x80) != 0; fC = r > 0xFF; A = (u8)r; nz(A); }
static inline void sbc(u8 m)   { adc((u8)~m); }
static inline void cmp(u8 r, u8 m) { fC = r >= m; nz((u8)(r - m)); }
static inline u8 asl(u8 v) { fC = v >> 7; v <<= 1; nz(v); return v; }
static inline u8 lsr(u8 v) { fC = v & 1; v >>= 1; nz(v); return v; }
static inline u8 rol(u8 v) { u8 c = fC; fC = v >> 7; v = (u8)((v << 1) | c); nz(v); return v; }
static inline u8 ror(u8 v) { u8 c = fC; fC = v & 1; v = (u8)((v >> 1) | (c << 7)); nz(v); return v; }
static inline void bit(u8 m) { fZ = !(A & m); fN = m >> 7; fV = (m >> 6) & 1; }

/* codigo gerado por tools/recomp.py */
typedef u16 (*blockfn)(void);
u16 step(u16 pc);                       /* interpretador de 1 instrucao (fallback) */
extern const u32 PRG_SIZE, PRG_HASH;
extern const blockfn blk_fn[];
extern const u16 blk_pc[];

/* ---- PPU ---- */
extern u8 vram[0x800], palram[32], oam[256];
extern u16 nt_off[4];
extern u8 *chr_win[2];
extern int chr_is_ram, nmi_pending, frame_done;
extern u32 fb[256 * 240];
u8 ppu_read(int reg);
void ppu_write(int reg, u8 v);
void ppu_oam_dma(u8 v);
void ppu_advance(int dots);

/* ---- APU ---- */
extern int16_t apu_buf[8192];
extern int apu_n;
void apu_write(u16 a, u8 v);
u8 apu_read(u16 a);
void apu_run(int cycles);

#define APP_NAME "ocarina1"

extern u8 sprmask[256 * 240];
extern u8 bgmask[256 * 240];             /* pixels de fundo opacos (arvores, pedras, paredes...) */            /* pixels de sprite visiveis no quadro (para a sombra) */

/* ---- plataforma (SDL2 / Win32 / headless) ---- */
#define APP_NAME "ocarina1"
#define HOT_MENU 1
#define HOT_FF   2
int  plat_init(int scale, int fullscreen);
void plat_poll(u8 *pad, int *hot, int *quit);          /* eventos + entrada (hot: teclas de atalho seguradas) */
void plat_present(const u32 *img, int w, int h);       /* mostra uma imagem w x h (ARGB) */
void plat_wait(double hz);                             /* espera o proximo quadro exibido (ritmo) */
void plat_audio(const int16_t *s, int n);
void plat_quit(void);
const char *plat_data_dir(void);          /* pasta do .exe, com barra no fim ("" = nao guardar a ROM) */
const char *plat_pick_rom(void);          /* dialogo "abrir ROM" (Windows); NULL se nao houver */

/* ---- controles remapeaveis: bit i do NES (0 A,1 B,2 Select,3 Start,4 Cima,5 Baixo,6 Esquerda,7 Direita) ---- */
extern int km_key[8];                     /* tecla (codigo do backend) ou 0 */
extern int km_pad[8];                     /* botao do controle (codigo do backend) ou 0 */
void plat_default_keys(int *kb, int *pad);
int  plat_capture(int kind, int *code);   /* kind 0 = tecla, 1 = botao. 1 = capturou, 2 = cancelou (Esc), 0 = nada */
void plat_capture_mode(int on);           /* 1 enquanto o menu espera uma tecla (Esc nao fecha o jogo) */
const char *plat_key_name(int code);
const char *plat_pad_name(int code);

#pragma once
#include "nes.h"
#define OUT_W 768
#define OUT_H 720
typedef struct { int filter, scan, vign, shadow, sun, sunk, fps, volume, ff; } Cfg;
extern Cfg cfg;
void cfg_default(void);
void cfg_set(const char *kv);            /* "chave=valor" */
void cfg_load(const char *path);
void cfg_save(const char *path);
void gfx_sun(u32 *img);                  /* sol: luz quente + sombras direcionais do cenario */
void gfx_shadow(u32 *img);               /* sombra projetada nos sprites (usa sprmask) */
void gfx_render(const u32 *a, const u32 *b, int t, u32 *out);   /* mistura a->b (t 0..256), filtra, gera 768x720 */
extern int menu_open;
void menu_toggle(void);
int  menu_input(u8 pad);                 /* bit0: mudou opcao, bit1: pediu para fechar */
void menu_draw(const u32 *src, u32 *dst);

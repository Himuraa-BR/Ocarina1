#pragma once
#include "nes.h"
#define MAXW 2048
#define MAXH 1920
typedef struct { int filter, scan, vign, shadow, sun, sunk, fps, volume, ff, ks, showfps, skipscroll, dmove; } Cfg;
extern Cfg cfg;
extern int gfx_w, gfx_h;                 /* tamanho da ultima imagem gerada */
void cfg_default(void);
void cfg_set(const char *kv);
void cfg_load(const char *path);
void cfg_save(const char *path);
void gfx_sun(u32 *img);                  /* sol: luz quente + sombras direcionais do cenario */
void gfx_shadow(u32 *img);               /* sombra projetada nos sprites */
void gfx_render(const u32 *a, const u32 *b, int t, u32 *out);
void gfx_overlay(u32 *out, const char *s);   /* texto pequeno no canto (contador de FPS) */
extern int menu_open;
void menu_toggle(void);
int  menu_input(u8 pad);
void menu_draw(const u32 *src, u32 *dst);

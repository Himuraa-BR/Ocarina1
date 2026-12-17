#include "nes.h"
#include <SDL.h>

static SDL_Window *win; static SDL_Renderer *ren; static SDL_Texture *tex; static int tex_w, tex_h;
static SDL_AudioDeviceID adev; static SDL_GameController *pad_dev;
static Uint64 next_t; static int fullscreen_now, want_quit;

int plat_init(int scale, int fullscreen) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) < 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 0; }
    if (scale < 1) scale = 3;
    win = SDL_CreateWindow(APP_NAME, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 256 * scale, 240 * scale, SDL_WINDOW_RESIZABLE);
    ren = win ? SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED) : NULL;   /* sem vsync: o ritmo e nosso */
    if (!ren && win) ren = SDL_CreateRenderer(win, -1, 0);
    if (!ren) { fprintf(stderr, "Janela: %s\n", SDL_GetError()); return 0; }
    SDL_RenderSetLogicalSize(ren, 256, 240);
    SDL_AudioSpec want; SDL_zero(want);
    want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 1; want.samples = 1024;
    adev = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
    if (adev) SDL_PauseAudioDevice(adev, 0); else fprintf(stderr, "Sem audio: %s\n", SDL_GetError());
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i)) { pad_dev = SDL_GameControllerOpen(i); if (pad_dev) break; }
    if (fullscreen) { SDL_SetWindowFullscreen(win, SDL_WINDOW_FULLSCREEN_DESKTOP); fullscreen_now = 1; }
    SDL_ShowCursor(SDL_DISABLE);
    next_t = SDL_GetPerformanceCounter();
    return 1;
}

void plat_audio(const int16_t *s, int n) { if (adev && n > 0) SDL_QueueAudio(adev, s, n * 2); }

void plat_present(const u32 *img, int w, int h) {
    if (!tex || tex_w != w || tex_h != h) {
        if (tex) SDL_DestroyTexture(tex);
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
        tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, w, h); tex_w = w; tex_h = h;
    }
    SDL_UpdateTexture(tex, NULL, img, w * 4);
    SDL_RenderClear(ren); SDL_RenderCopy(ren, tex, NULL, NULL); SDL_RenderPresent(ren);
}

void plat_wait(double hz) {
    Uint64 f = SDL_GetPerformanceFrequency(); double ft = f / hz, step = ft;
    if (adev) { double q = SDL_GetQueuedAudioSize(adev) / (735.0 * 2); step = ft * (1.0 + 0.01 * (q - 3)); }
    next_t += (Uint64)step;
    Uint64 now = SDL_GetPerformanceCounter();
    if (now > next_t + 3 * (Uint64)ft) { next_t = now; return; }
    for (;;) {
        now = SDL_GetPerformanceCounter(); if (now >= next_t) break;
        double ms = (next_t - now) * 1000.0 / f;
        if (ms > 2.5) SDL_Delay(1);
    }
}

void plat_poll(u8 *pad, int *hot, int *quit) {
    SDL_Event e; *hot = 0;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) want_quit = 1;
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            if (e.key.keysym.sym == SDLK_ESCAPE) { if (fullscreen_now) { fullscreen_now = 0; SDL_SetWindowFullscreen(win, 0); } else want_quit = 1; }
            if (e.key.keysym.sym == SDLK_F11 || (e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT))) {
                fullscreen_now = !fullscreen_now; SDL_SetWindowFullscreen(win, fullscreen_now ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
            }
        }
        if (e.type == SDL_CONTROLLERDEVICEADDED && !pad_dev) pad_dev = SDL_GameControllerOpen(e.cdevice.which);
    }
    *quit = want_quit;
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    u8 p = 0;
    if (k[SDL_SCANCODE_X]) p |= 0x01;
    if (k[SDL_SCANCODE_Z]) p |= 0x02;
    if (k[SDL_SCANCODE_RSHIFT] || k[SDL_SCANCODE_TAB] || k[SDL_SCANCODE_BACKSPACE]) p |= 0x04;
    if (k[SDL_SCANCODE_RETURN] || k[SDL_SCANCODE_SPACE]) p |= 0x08;
    if (k[SDL_SCANCODE_UP]) p |= 0x10;
    if (k[SDL_SCANCODE_DOWN]) p |= 0x20;
    if (k[SDL_SCANCODE_LEFT]) p |= 0x40;
    if (k[SDL_SCANCODE_RIGHT]) p |= 0x80;
    if (k[SDL_SCANCODE_F1]) *hot |= HOT_MENU;
    if (k[SDL_SCANCODE_LSHIFT]) *hot |= HOT_FF;
    if (pad_dev) {
        #define B(b) SDL_GameControllerGetButton(pad_dev, b)
        if (B(SDL_CONTROLLER_BUTTON_B) || B(SDL_CONTROLLER_BUTTON_Y)) p |= 0x01;
        if (B(SDL_CONTROLLER_BUTTON_A) || B(SDL_CONTROLLER_BUTTON_X)) p |= 0x02;
        if (B(SDL_CONTROLLER_BUTTON_BACK)) p |= 0x04;
        if (B(SDL_CONTROLLER_BUTTON_START)) p |= 0x08;
        if (B(SDL_CONTROLLER_BUTTON_DPAD_UP)) p |= 0x10;
        if (B(SDL_CONTROLLER_BUTTON_DPAD_DOWN)) p |= 0x20;
        if (B(SDL_CONTROLLER_BUTTON_DPAD_LEFT)) p |= 0x40;
        if (B(SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) p |= 0x80;
        if (B(SDL_CONTROLLER_BUTTON_LEFTSHOULDER) && B(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) *hot |= HOT_MENU;
        if (SDL_GameControllerGetAxis(pad_dev, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000) *hot |= HOT_FF;
        int ax = SDL_GameControllerGetAxis(pad_dev, SDL_CONTROLLER_AXIS_LEFTX), ay = SDL_GameControllerGetAxis(pad_dev, SDL_CONTROLLER_AXIS_LEFTY);
        if (ax < -12000) p |= 0x40; if (ax > 12000) p |= 0x80;
        if (ay < -12000) p |= 0x10; if (ay > 12000) p |= 0x20;
        #undef B
    }
    if ((p & 0x30) == 0x30) p &= ~0x30;
    if ((p & 0xC0) == 0xC0) p &= ~0xC0;
    *pad = p;
}

void plat_quit(void) {
    if (adev) SDL_CloseAudioDevice(adev);
    if (pad_dev) SDL_GameControllerClose(pad_dev);
    if (tex) SDL_DestroyTexture(tex);
    if (ren) SDL_DestroyRenderer(ren);
    if (win) SDL_DestroyWindow(win);
    SDL_Quit();
}

const char *plat_pick_rom(void) { return NULL; }
const char *plat_data_dir(void) { static char d[1024]; char *b = SDL_GetBasePath(); if (!b) return ""; snprintf(d, sizeof d, "%s", b); SDL_free(b); return d; }

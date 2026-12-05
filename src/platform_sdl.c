#include "nes.h"
#include <SDL.h>

static SDL_Window *win; static SDL_Renderer *ren; static SDL_Texture *tex;
static SDL_AudioDeviceID adev; static SDL_GameController *pad_dev;
static Uint64 next_frame; static int fullscreen_now;

int plat_init(int scale, int fullscreen) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) < 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 0;
    }
    if (scale < 1) scale = 3;
    win = SDL_CreateWindow(APP_NAME, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                           256 * scale, 240 * scale, SDL_WINDOW_RESIZABLE);
    ren = win ? SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : NULL;
    if (!ren && win) ren = SDL_CreateRenderer(win, -1, 0);
    if (!ren) { fprintf(stderr, "Janela: %s\n", SDL_GetError()); return 0; }
    SDL_RenderSetLogicalSize(ren, 256, 240);
    SDL_RenderSetIntegerScale(ren, SDL_FALSE);
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 256, 240);
    SDL_AudioSpec want; SDL_zero(want);
    want.freq = 44100; want.format = AUDIO_S16SYS; want.channels = 1; want.samples = 1024;
    adev = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
    if (adev) SDL_PauseAudioDevice(adev, 0); else fprintf(stderr, "Sem audio: %s\n", SDL_GetError());
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i)) { pad_dev = SDL_GameControllerOpen(i); if (pad_dev) break; }
    if (fullscreen) { SDL_SetWindowFullscreen(win, SDL_WINDOW_FULLSCREEN_DESKTOP); fullscreen_now = 1; }
    SDL_ShowCursor(SDL_DISABLE);
    next_frame = SDL_GetPerformanceCounter();
    return 1;
}

void plat_audio(const int16_t *s, int n) { if (adev && n > 0) SDL_QueueAudio(adev, s, n * 2); }

int plat_frame(const u32 *f, u8 *pad) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) return 0;
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            if (e.key.keysym.sym == SDLK_ESCAPE) return 0;
            if (e.key.keysym.sym == SDLK_F11 || (e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT))) {
                fullscreen_now = !fullscreen_now;
                SDL_SetWindowFullscreen(win, fullscreen_now ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
            }
        }
        if (e.type == SDL_CONTROLLERDEVICEADDED && !pad_dev) pad_dev = SDL_GameControllerOpen(e.cdevice.which);
    }
    /* bits: A B Select Start Up Down Left Right */
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    u8 p = 0;
    if (k[SDL_SCANCODE_X]) p |= 0x01;             /* A */
    if (k[SDL_SCANCODE_Z]) p |= 0x02;             /* B */
    if (k[SDL_SCANCODE_RSHIFT] || k[SDL_SCANCODE_TAB] || k[SDL_SCANCODE_BACKSPACE]) p |= 0x04;
    if (k[SDL_SCANCODE_RETURN] || k[SDL_SCANCODE_SPACE]) p |= 0x08;
    if (k[SDL_SCANCODE_UP]) p |= 0x10;
    if (k[SDL_SCANCODE_DOWN]) p |= 0x20;
    if (k[SDL_SCANCODE_LEFT]) p |= 0x40;
    if (k[SDL_SCANCODE_RIGHT]) p |= 0x80;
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
        int ax = SDL_GameControllerGetAxis(pad_dev, SDL_CONTROLLER_AXIS_LEFTX);
        int ay = SDL_GameControllerGetAxis(pad_dev, SDL_CONTROLLER_AXIS_LEFTY);
        if (ax < -12000) p |= 0x40; if (ax > 12000) p |= 0x80;
        if (ay < -12000) p |= 0x10; if (ay > 12000) p |= 0x20;
        #undef B
    }
    if ((p & 0x30) == 0x30) p &= ~0x30;          /* sem cima+baixo simultaneos */
    if ((p & 0xC0) == 0xC0) p &= ~0xC0;
    *pad = p;

    SDL_UpdateTexture(tex, NULL, f, 256 * 4);
    SDL_RenderClear(ren); SDL_RenderCopy(ren, tex, NULL, NULL); SDL_RenderPresent(ren);

    /* sincronismo: o audio dita o ritmo; sem audio, relogio de 60.0988 Hz */
    if (adev) { while (SDL_GetQueuedAudioSize(adev) > 44100 / 60 * 2 * 4) SDL_Delay(1); }
    else {
        Uint64 freq = SDL_GetPerformanceFrequency(); next_frame += (Uint64)(freq / 60.0988);
        while (SDL_GetPerformanceCounter() < next_frame) SDL_Delay(1);
    }
    return 1;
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

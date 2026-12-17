#include "nes.h"
#include <SDL.h>

static SDL_Window *win; static SDL_Renderer *ren; static SDL_Texture *tex; static int tex_w, tex_h;
static SDL_AudioDeviceID adev; static SDL_GameController *pad_dev;
static Uint64 next_t; static int fullscreen_now, want_quit, capturing, cap_esc;
static int cap_key = -1, cap_btn = -1;

int plat_init(int scale, int fullscreen) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) < 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 0; }
    if (scale < 1) scale = 3;
    win = SDL_CreateWindow(APP_NAME, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 256 * scale, 240 * scale, SDL_WINDOW_RESIZABLE);
    ren = win ? SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED) : NULL;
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
            if (e.key.keysym.sym == SDLK_ESCAPE) {
                if (capturing) cap_esc = 1;
                else if (fullscreen_now) { fullscreen_now = 0; SDL_SetWindowFullscreen(win, 0); }
                else want_quit = 1;
            }
            if (e.key.keysym.sym == SDLK_F11 || (e.key.keysym.sym == SDLK_RETURN && (e.key.keysym.mod & KMOD_ALT))) {
                fullscreen_now = !fullscreen_now; SDL_SetWindowFullscreen(win, fullscreen_now ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
            }
            cap_key = e.key.keysym.scancode;
        }
        if (e.type == SDL_CONTROLLERBUTTONDOWN) cap_btn = e.cbutton.button;
        if (e.type == SDL_CONTROLLERDEVICEADDED && !pad_dev) pad_dev = SDL_GameControllerOpen(e.cdevice.which);
    }
    *quit = want_quit;
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    u8 p = 0;
    for (int i = 0; i < 8; i++) if (km_key[i] > 0 && km_key[i] < SDL_NUM_SCANCODES && k[km_key[i]]) p |= 1 << i;
    if (k[SDL_SCANCODE_F1]) *hot |= HOT_MENU;
    if (k[SDL_SCANCODE_LSHIFT]) *hot |= HOT_FF;
    if (pad_dev) {
        for (int i = 0; i < 8; i++) if (km_pad[i] > 0 && SDL_GameControllerGetButton(pad_dev, (SDL_GameControllerButton)(km_pad[i] - 1))) p |= 1 << i;
        if (SDL_GameControllerGetButton(pad_dev, SDL_CONTROLLER_BUTTON_LEFTSHOULDER) && SDL_GameControllerGetButton(pad_dev, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) *hot |= HOT_MENU;
        if (SDL_GameControllerGetAxis(pad_dev, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000) *hot |= HOT_FF;
        int ax = SDL_GameControllerGetAxis(pad_dev, SDL_CONTROLLER_AXIS_LEFTX), ay = SDL_GameControllerGetAxis(pad_dev, SDL_CONTROLLER_AXIS_LEFTY);
        if (ax < -12000) p |= 0x40; if (ax > 12000) p |= 0x80;
        if (ay < -12000) p |= 0x10; if (ay > 12000) p |= 0x20;
    }
    if ((p & 0x30) == 0x30) p &= ~0x30;
    if ((p & 0xC0) == 0xC0) p &= ~0xC0;
    *pad = p;
    *quit = want_quit;
}

void plat_capture_mode(int on) { capturing = on; cap_esc = 0; cap_key = cap_btn = -1; }

int plat_capture(int kind, int *code) {
    if (kind == 0) {
        cap_btn = -1;
        if (cap_esc) { cap_esc = 0; return 2; }
        if (cap_key >= 0) { *code = cap_key; cap_key = -1; return 1; }
    } else {
        cap_key = -1;
        if (cap_btn >= 0) { *code = cap_btn + 1; cap_btn = -1; return 1; }
    }
    return 0;
}

void plat_default_keys(int *kb, int *pad) {
    static const int k[8] = {SDL_SCANCODE_X, SDL_SCANCODE_Z, SDL_SCANCODE_RSHIFT, SDL_SCANCODE_RETURN,
                             SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT};
    static const int p[8] = {SDL_CONTROLLER_BUTTON_B + 1, SDL_CONTROLLER_BUTTON_A + 1, SDL_CONTROLLER_BUTTON_BACK + 1,
                             SDL_CONTROLLER_BUTTON_START + 1, SDL_CONTROLLER_BUTTON_DPAD_UP + 1, SDL_CONTROLLER_BUTTON_DPAD_DOWN + 1,
                             SDL_CONTROLLER_BUTTON_DPAD_LEFT + 1, SDL_CONTROLLER_BUTTON_DPAD_RIGHT + 1};
    for (int i = 0; i < 8; i++) { kb[i] = k[i]; pad[i] = p[i]; }
}

const char *plat_key_name(int c) {
    static char b[32];
    const char *n = c > 0 && c < SDL_NUM_SCANCODES ? SDL_GetScancodeName((SDL_Scancode)c) : "";
    if (!n || !*n) return "-";
    snprintf(b, sizeof b, "%s", n);
    for (char *q = b; *q; q++) if (*q >= 'a' && *q <= 'z') *q -= 32;
    return b;
}

const char *plat_pad_name(int c) {
    static char b[32];
    if (c <= 0) return "-";
    const char *n = SDL_GameControllerGetStringForButton((SDL_GameControllerButton)(c - 1));
    if (!n) return "?";
    snprintf(b, sizeof b, "%s", n);
    for (char *q = b; *q; q++) if (*q >= 'a' && *q <= 'z') *q -= 32;
    return b;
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

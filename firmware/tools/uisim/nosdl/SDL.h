/* Minimal SDL2 stand-in to build uisim without the library (esp32-watch fork).
 * Enough for `make shots` (scripts and PNG). The interactive window (`make run`) needs the real
 * SDL2: here SDL_Init fails and uisim exits with a message. No audio. */
#pragma once
#include <stdint.h>
#include <stddef.h>

typedef uint8_t Uint8;
typedef int16_t Sint16;
typedef uint32_t Uint32;
typedef uint32_t SDL_AudioDeviceID;
typedef void (*SDL_AudioCallback)(void *userdata, uint8_t *stream, int len);
typedef struct {
    int freq; uint16_t format; uint8_t channels, silence; uint16_t samples, padding; uint32_t size;
    SDL_AudioCallback callback; void *userdata;
} SDL_AudioSpec;
typedef struct SDL_Window SDL_Window;
typedef struct SDL_Renderer SDL_Renderer;
typedef struct SDL_Texture SDL_Texture;
typedef struct { int32_t x, y; uint8_t button; } SDL_MouseButtonEvent_;
typedef struct { int32_t x, y; } SDL_MouseMotionEvent_;
typedef struct { uint8_t repeat; struct { int32_t sym; } keysym; } SDL_KeyboardEvent_;
typedef struct { uint32_t type; SDL_MouseButtonEvent_ button; SDL_MouseMotionEvent_ motion; SDL_KeyboardEvent_ key; } SDL_Event;

enum { SDL_QUIT = 0x100, SDL_KEYDOWN = 0x300, SDL_MOUSEMOTION = 0x400, SDL_MOUSEBUTTONDOWN, SDL_MOUSEBUTTONUP };
enum { SDLK_BACKSPACE = 8, SDLK_ESCAPE = 27, SDLK_1 = '1', SDLK_2, SDLK_3,
       SDLK_b = 'b', SDLK_d = 'd', SDLK_h = 'h', SDLK_p = 'p', SDLK_q = 'q', SDLK_s = 's', SDLK_w = 'w' };
#define SDL_BUTTON_LEFT 1
#define SDL_INIT_VIDEO 0x20u
#define SDL_INIT_AUDIO 0x10u
#define AUDIO_S16SYS 0x8010
#define SDL_WINDOWPOS_CENTERED 0x2FFF0000
#define SDL_PIXELFORMAT_RGB565 0x15151002u
#define SDL_TEXTUREACCESS_STREAMING 1

static inline void SDL_SetMainReady(void) {}
static inline int SDL_Init(uint32_t f) { (void)f; return -1; }
static inline int SDL_InitSubSystem(uint32_t f) { (void)f; return -1; }
static inline const char *SDL_GetError(void) { return "compilato senza SDL2 (nosdl): solo `make shots`"; }
static inline void SDL_Quit(void) {}
static inline uint32_t SDL_GetTicks(void) { return 0; }
static inline void SDL_Delay(uint32_t ms) { (void)ms; }
static inline SDL_AudioDeviceID SDL_OpenAudioDevice(const char *d, int c, const SDL_AudioSpec *w, SDL_AudioSpec *o, int a)
{ (void)d; (void)c; (void)w; (void)o; (void)a; return 0; }
static inline void SDL_PauseAudioDevice(SDL_AudioDeviceID d, int p) { (void)d; (void)p; }
static inline void SDL_LockAudioDevice(SDL_AudioDeviceID d) { (void)d; }
static inline void SDL_UnlockAudioDevice(SDL_AudioDeviceID d) { (void)d; }
static inline void SDL_CloseAudioDevice(SDL_AudioDeviceID d) { (void)d; }
static inline SDL_Window *SDL_CreateWindow(const char *t, int x, int y, int w, int h, uint32_t f)
{ (void)t; (void)x; (void)y; (void)w; (void)h; (void)f; return NULL; }
static inline SDL_Renderer *SDL_CreateRenderer(SDL_Window *w, int i, uint32_t f) { (void)w; (void)i; (void)f; return NULL; }
static inline SDL_Texture *SDL_CreateTexture(SDL_Renderer *r, uint32_t f, int a, int w, int h)
{ (void)r; (void)f; (void)a; (void)w; (void)h; return NULL; }
static inline int SDL_PollEvent(SDL_Event *e) { (void)e; return 0; }
static inline int SDL_UpdateTexture(SDL_Texture *t, const void *r, const void *p, int pitch) { (void)t; (void)r; (void)p; (void)pitch; return 0; }
static inline int SDL_RenderClear(SDL_Renderer *r) { (void)r; return 0; }
static inline int SDL_RenderCopy(SDL_Renderer *r, SDL_Texture *t, const void *a, const void *b) { (void)r; (void)t; (void)a; (void)b; return 0; }
static inline void SDL_RenderPresent(SDL_Renderer *r) { (void)r; }
static inline void SDL_SetWindowTitle(SDL_Window *w, const char *t) { (void)w; (void)t; }
static inline void SDL_DestroyTexture(SDL_Texture *t) { (void)t; }
static inline void SDL_DestroyRenderer(SDL_Renderer *r) { (void)r; }
static inline void SDL_DestroyWindow(SDL_Window *w) { (void)w; }

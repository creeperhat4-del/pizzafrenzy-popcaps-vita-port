#define _GNU_SOURCE
// the PC host: an SDL window, or with POP_SHOTS=<n> a picture file of every n-th frame and no window. POP_SECS ends the run.
#include <time.h>
#include <math.h>
#include "host.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
static SDL_Window *w_; static SDL_Renderer *r_; static SDL_Texture *t_; static u32 tw, th, tb; static int frames, shots; static const char *dir_; static double secs; static u64 t0;
#include <pthread.h>
// POP_FIXED=1: a virtual clock for the game's threads: every read advances it 20 us, a sleep by its length, so runs with
// the same POP_CLICKS play out the same way (for checking rewritten functions); the sound mixer keeps the real clock.
static int fixed_ = -1; static __thread int real_clock; static volatile u64 vt_; // (the guest's threads run one at a time, handing over in a fixed order)
static int virt(void) { if (fixed_ < 0) fixed_ = getenv("POP_FIXED") && atoi(getenv("POP_FIXED")); return fixed_ && !real_clock; }
u64 host_us(void) { if (virt()) return vt_ += 20; struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); u64 u = (u64)t.tv_sec * 1000000 + (u64)t.tv_nsec / 1000; if (!t0) t0 = u; return u - t0; }
void host_begin(const char *d) { dir_ = d; host_us(); shots = getenv("POP_SHOTS") ? atoi(getenv("POP_SHOTS")) : 0; secs = getenv("POP_SECS") ? atof(getenv("POP_SECS")) : 0; SDL_Init(SDL_INIT_VIDEO); w_ = SDL_CreateWindow("pop86", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 640, 480, 0); r_ = SDL_CreateRenderer(w_, -1, 0); }
// sound: to the sound card, or with POP_WAV=<file> everything that was played also into a file
static FILE *wav_; static u32 wavn; static void scb(void *u, Uint8 *b, int n) { (void)u; real_clock = 1; snd_mix((s16 *)b, (u32)n / 4, 44100); if (wav_) { fwrite(b, 1, (size_t)n, wav_); wavn += (u32)n; } static int loud = -1; if (loud < 0) loud = getenv("POP_SOUND") != 0; if (!loud) memset(b, 0, (size_t)n); } /* PC test runs are silent unless POP_SOUND is set (the mix still runs) */
static int fixed_snd; // POP_FIXED: no sound device; the mix is advanced from the game's thread by the virtual time (host_events)
void host_sound(void) { static int on; if (on) return; on = 1; if (virt()) { fixed_snd = 1; return; } if (getenv("POP_WAV") && (wav_ = fopen(getenv("POP_WAV"), "wb"))) { u32 h[11] = {0x46464952, 0x7ffffff0, 0x45564157, 0x20746d66, 16, 0x20001, 44100, 176400, 0x100004, 0x61746164, 0x7fffff00}; fwrite(h, 4, 11, wav_); } SDL_InitSubSystem(SDL_INIT_AUDIO); SDL_AudioSpec w = {.freq = 44100, .format = AUDIO_S16, .channels = 2, .samples = 1024, .callback = scb}, g; SDL_AudioDeviceID d = SDL_OpenAudioDevice(0, 0, &w, &g, 0); if (d) SDL_PauseAudioDevice(d, 0); else fprintf(stderr, "no sound: %s\n", SDL_GetError()); }
void host_end(void) { if (wav_) { SDL_CloseAudio(); fflush(wav_); } fprintf(stderr, "%d frames in %.1f s\n", frames, (double)host_us() / 1e6); SDL_Quit(); }
void host_frame_wait(void) {} int host_flag(const char *n) { (void)n; return 0; }
u64 host_tick(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 1000000 + (u64)t.tv_nsec / 1000; }
u64 host_wall(void) { return virt() ? 1767225600ull + vt_ / 1000000 : (u64)time(0); } // (fixed: 2026-01-01 plus the virtual seconds)
void host_sleep(u32 ms) { if (virt()) { vt_ += ms * 1000ull; pop_st[0]++; pop_st[1] += ms * 1000ull; return; } u64 t0 = host_us(); SDL_Delay(ms); pop_st[0]++; pop_st[1] += host_us() - t0; } void host_vsync(void) { if (virt()) { vt_ += 4000; return; } SDL_Delay(4); }
#include "host_script.h"
#include "bars.h"
#include "touch.h"
// pad.h's host side (PC checks with POP_PAD): the pointer and buttons as the game's mouse and keys
// the Vita's keyboard for a name box; the PC types the text as if OK was pressed (tests)
void host_text_entry(const char *initial, int max, int clear, int enter) { if (clear) for (int i = 0; i < max + 2; i++) { win_post(0x100, 8, 1); win_post(0x102, 8, 1); win_post(0x101, 8, 0xc0000001u); }
  for (int i = 0; initial[i] && i < max; i++) win_post(0x102, (u8)initial[i], 1); if (enter) { win_post(0x100, 13, 1); win_post(0x102, 13, 1); win_post(0x101, 13, 0xc0000001u); } fprintf(stderr, "[pad] keyboard: '%s'\n", initial); }
int host_username(char *o, int n) { const char *u = getenv("POP_USERNAME"); if (!u || !*u) return 0; snprintf(o, (size_t)n, "%s", u); return 1; } // (tests; the Vita gives the system's user name)
static void pad_host_move(int x, int y) { tc_cx = x; tc_cy = y; win_mouse(x, y); win_post(0x200, 0, (u32)(y << 16 | (x & 0xffff))); tc_mvf = tc_frame; }
static void pad_host_button(int r, int down) { u32 l = (u32)(tc_cy << 16 | (tc_cx & 0xffff)); win_post(r ? (down ? 0x204 : 0x205) : (down ? 0x201 : 0x202), (u32)down, l); }
static void pad_host_key(u32 vk, int down) { win_post(down ? 0x100 : 0x101, vk, 1); }
static void pad_host_keyboard(void) { if (pd_log > 0) fprintf(stderr, "[pad] keyboard\n"); }
// POP_TOUCH="36:d194,124 36.5:m230,300 37:m274,524 37.5:u": scripted touches (seconds: down / move / up) through touch.h
static void touch_script(const char *src) { static const char *p; static int init; if (!init) { init = 1; p = src; } double t = (double)host_us() / 1e6, at; int x, y, n;
  while (p && *p) { while (*p == ' ') p++; if (!*p) break; n = 0;
    if (sscanf(p, "%lf:d%d,%d%n", &at, &x, &y, &n) == 3) { if (t < at) return; tch_down(x, y); }
    else if (sscanf(p, "%lf:m%d,%d%n", &at, &x, &y, &n) == 3) { if (t < at) return; tch_move(x, y); }
    else if (sscanf(p, "%lf:u%n", &at, &n) == 1 && n) { if (t < at) return; tch_up(); }
    else { p = 0; return; } p += n; } }
void host_events(void) { if (fixed_snd) { static u64 done; static s16 b[2048]; u64 due = vt_ * 441 / 10000; while (done < due) { u32 n = due - done > 1024 ? 1024 : (u32)(due - done); snd_mix(b, n, 44100); done += n; } } script(getenv("POP_CLICKS")); touch_script(getenv("POP_TOUCH")); pad_script(getenv("POP_PAD")); SDL_Event e; static int live_in = -1; if (live_in < 0) live_in = getenv("POP_INPUT") != 0; /* test runs ignore the real mouse and keyboard (the window shows on the user's screen); POP_INPUT=1 lets them through */ while (SDL_PollEvent(&e)) { if (e.type == SDL_QUIT) win_post(0x10, 0, 0); else if (!live_in) continue; else if (e.type == SDL_MOUSEMOTION) { win_mouse(e.motion.x, e.motion.y); win_post(0x200, (u32)(e.motion.state & 1), (u32)(e.motion.y << 16 | (e.motion.x & 0xffff))); } else if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) { int dn = e.type == SDL_MOUSEBUTTONDOWN; win_mouse(e.button.x, e.button.y); win_post(e.button.button == 3 ? (dn ? 0x204 : 0x205) : (dn ? 0x201 : 0x202), (u32)dn, (u32)(e.button.y << 16 | (e.button.x & 0xffff))); } else if (e.type == SDL_KEYDOWN || e.type == SDL_KEYUP) { SDL_Keycode k = e.key.keysym.sym; u32 vk = k == SDLK_LEFT ? 37 : k == SDLK_UP ? 38 : k == SDLK_RIGHT ? 39 : k == SDLK_DOWN ? 40 : k >= 'a' && k <= 'z' ? (u32)k - 32 : k < 128 ? (u32)k : 0; win_post(e.type == SDL_KEYDOWN ? 0x100 : 0x101, vk, 1); } }
  if (secs && (double)host_us() / 1e6 > secs) { pop_end("time is up"); } }
void trophy_unlock(int id) { static unsigned long long d[4]; if (id < 0 || id >= 256 || (d[id >> 6] >> (id & 63) & 1)) return; d[id >> 6] |= 1ull << (id & 63); fprintf(stderr, "[trophy] %d unlocked\n", id); } // (PC: the log only)
int trophy_dialog_busy(void) { return 0; } void trophy_dialog_frame(void) {} void trophy_start(void) {}
void game_autoplay(void) __attribute__((weak)); // (native/<game>/input.c: PC test bot, POP_AUTOPLAY=1)
void host_frame(const u8 *p, u32 w, u32 h, u32 pitch, u32 bpp) { frames++; tch_frame(); { static int ap = -1; if (ap < 0) ap = getenv("POP_AUTOPLAY") != 0; if (ap && game_autoplay) game_autoplay(); } if (tw != w || th != h || tb != bpp) { if (t_) SDL_DestroyTexture(t_); t_ = SDL_CreateTexture(r_, bpp == 16 ? SDL_PIXELFORMAT_RGB565 : SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_STREAMING, (int)w, (int)h); tw = w; th = h; tb = bpp; } SDL_UpdateTexture(t_, 0, p, (int)pitch); SDL_RenderCopy(r_, t_, 0, 0); SDL_RenderPresent(r_);
  if (shots && frames % shots == 0) { char f[600]; snprintf(f, sizeof f, "%s/shot_%05d.bmp", dir_, frames); SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom((void *)p, (int)w, (int)h, (int)bpp, (int)pitch, bpp == 16 ? SDL_PIXELFORMAT_RGB565 : SDL_PIXELFORMAT_RGB888); SDL_SaveBMP(s, f); SDL_FreeSurface(s); } }
// GPU drawing, PC: a software model of the Vita's GXM path (bilinear sampling at pixel centres, clamped to the texture's edge, float colour
// arithmetic, premultiplied blend, rounding to 8 bits) into a picture kept from one frame to the next, then shown as usual.
typedef struct { const u32 *p; u32 w, h, pitch; } stex; // a texture as the model samples it
static void smp(const stex *t, float u, float v, int exact, float *r) { // bilinear (u/v in texels, centres at +0.5), the 4 bytes of the ARGB pixel in r[0..3] (b, g, r, a), 0..1
  if (exact) { int x = (int)u, y = (int)v; u32 p = t->p[(u32)y * t->pitch + (u32)x]; for (int c = 0; c < 4; c++) r[c] = (float)(p >> (8 * c) & 255) / 255.0f; return; }
  u -= 0.5f; v -= 0.5f; int x0 = (int)floorf(u), y0 = (int)floorf(v); float fu = u - (float)x0, fv = v - (float)y0; r[0] = r[1] = r[2] = r[3] = 0;
  for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) { int x = x0 + i, y = y0 + j; x = x < 0 ? 0 : x >= (int)t->w ? (int)t->w - 1 : x; y = y < 0 ? 0 : y >= (int)t->h ? (int)t->h - 1 : y;
    u32 p = t->p[(u32)y * t->pitch + (u32)x]; float wgt = (i ? fu : 1 - fu) * (j ? fv : 1 - fv) / 255.0f; for (int c = 0; c < 4; c++) r[c] += (float)(p >> (8 * c) & 255) * wgt; }
}
// POP_SCALED=<folder of bake.py's .bin>: as on the Vita: a 726 x 544 picture, images from the pre-scaled cache where it has them
typedef struct { u32 ver; u64 key; u32 *p; u32 w, h; } scache; static scache SC[4096];
static stex tex_for(const hg_tex *t, int i, const char *dir) {
  stex r = {(const u32 *)(const void *)(G + t->bits), t->w, t->h, t->pitch}; if (!dir || i >= 4096) return r; scache *c = &SC[i];
  if (c->ver != t->ver) { c->ver = t->ver; free(c->p); c->p = 0; char f[600]; snprintf(f, sizeof f, "%s/%016llx.bin", dir, (unsigned long long)hg_key(G + t->bits, t->w, t->h, t->pitch)); FILE *o = fopen(f, "rb");
    if (o) { u32 hd[5]; if (fread(hd, 4, 5, o) == 5 && hd[0] == 0x31435350u && hd[1] == t->w && hd[2] == t->h) { c->w = hd[3]; c->h = hd[4]; c->p = malloc((size_t)c->w * c->h * 4); if (fread(c->p, 4, (size_t)c->w * c->h, o) != (size_t)c->w * c->h) { free(c->p); c->p = 0; } } fclose(o); } }
  if (c->p) { r.p = c->p; r.w = c->w; r.h = c->h; r.pitch = c->w; } return r; }
int host_gpu_init(void) { return 1; }
void host_gframe(const hg_quad *q, int n, const hg_tex *t, int nt, u32 gw, u32 gh) {
  { static int on = -1; if (on < 0) on = getenv("POP_GSTAT") != 0; // (GPU load estimate: screen area drawn per picture, by kind)
    static double ar[4], fr; static int nq, nf; if (on) { nf++; for (int i = 0; i < n; i++) { double a = (double)q[i].w * q[i].h; int k = q[i].mode ? (q[i].mul[3] == 255 && !q[i].add[0] && !q[i].add[1] && !q[i].add[2] ? 1 : 2) : 0; ar[k] += a; nq++; }
      if (nf % 300 == 0) { double sc = 1.0 / (gw * gh); fprintf(stderr, "[gstat] per picture: %.1f quads, screens drawn: copy %.2f, blend plain %.2f, tinted %.2f\n", (double)nq / 300, ar[0] * sc / 300, ar[1] * sc / 300, ar[2] * sc / 300); ar[0] = ar[1] = ar[2] = 0; nq = 0; } } (void)fr; }
  static const char *sd; static int sd0; if (!sd0) { sd0 = 1; sd = getenv("POP_SCALED"); }
  u32 w = sd ? 728 : gw, h = sd ? 544 : gh; float kx = (float)w / (float)gw, ky = (float)h / (float)gh;
  static u32 *fb; static u32 fw, fh; if (!fb || fw != w || fh != h) { free(fb); fb = calloc((size_t)w * h, 4); fw = w; fh = h; }
  { static const char *bk; static int bk0; static u32 seen[4096]; if (!bk0) { bk0 = 1; bk = getenv("POP_BAKE"); } // POP_BAKE=<folder>: every image drawn, once per version, as <key>.raw (w, h, pixels) for bake.py
    if (bk) for (int i = 0; i < nt && i < 4096; i++) if (seen[i] != t[i].ver) { seen[i] = t[i].ver; int used = 0; for (int k = 0; k < n && !used; k++) used = q[k].tex == i; if (!used) { seen[i] = 0; continue; }
      char f[600]; snprintf(f, sizeof f, "%s/%016llx.raw", bk, (unsigned long long)hg_key(G + t[i].bits, t[i].w, t[i].h, t[i].pitch)); FILE *o = fopen(f, "rb"); if (o) { fclose(o); continue; }
      o = fopen(f, "wb"); if (o) { u32 hd[2] = {t[i].w, t[i].h}; fwrite(hd, 4, 2, o); for (u32 y = 0; y < t[i].h; y++) fwrite(G + t[i].bits + y * t[i].pitch * 4, 4, t[i].w, o); fclose(o); } } }
  for (int k = 0; k < n; k++, q++) { const hg_tex *ht = &t[q->tex]; stex x = tex_for(ht, q->tex, sd); float tx = (float)x.w / (float)ht->w, ty = (float)x.h / (float)ht->h;
    float qx = q->x * kx, qy = q->y * ky, qw = q->w * kx, qh = q->h * ky; int y0 = (int)ceilf(qy - 0.5f), y1 = (int)ceilf(qy + qh - 0.5f), x0 = (int)ceilf(qx - 0.5f), x1 = (int)ceilf(qx + qw - 0.5f);
    int exact = !sd && q->x == floorf(q->x) && q->y == floorf(q->y) && q->w == (float)q->sw && q->h == (float)q->sh;
    if (y0 < 0) y0 = 0; if (x0 < 0) x0 = 0; if (y1 > (int)h) y1 = (int)h; if (x1 > (int)w) x1 = (int)w;
    for (int py = y0; py < y1; py++) for (int px = x0; px < x1; px++) {
      float fu = ((float)px + 0.5f - qx) / qw, fv = ((float)py + 0.5f - qy) / qh; if (q->fl & 1) fu = 1 - fu; if (q->fl & 2) fv = 1 - fv;
      float u = ((float)q->sx + fu * (float)q->sw) * tx, v = ((float)q->sy + fv * (float)q->sh) * ty, sm[4]; u32 *d = &fb[(u32)py * w + (u32)px], o = 0xff000000u;
      smp(&x, u, v, exact, sm);
      if (!q->mode) { for (int ch = 0; ch < 3; ch++) o |= (u32)(sm[ch] * 255.0f + 0.5f) << (8 * ch); }
      else { float a = sm[3] * (float)q->mul[3] / 255.0f; if (a <= 0) continue;
        for (int ch = 0; ch < 3; ch++) { int c = 2 - ch; float s = (sm[ch] * (float)q->mul[c] / 255.0f + (float)q->add[c] / 255.0f) * a; s = s < 0 ? 0 : s > 1 ? 1 : s;
          float r = s + (float)(*d >> (8 * ch) & 255) / 255.0f * (1 - a); r = r > 1 ? 1 : r; o |= (u32)(r * 255.0f + 0.5f) << (8 * ch); } }
      *d = o; } }
  { static int bo = -1; static bar_img B[2]; if (bo < 0) bo = getenv("POP_BARS") != 0; // POP_BARS=1: the Vita's side bars (bars.h), a 960x544 preview with each screenshot
    if (bo) { float bw = 116.0f * (float)gw / 728.0f; for (int s = 0; s < 2; s++) bar_build(&B[s], q - n, n, t, nt, gw, gh, s, bw);
      if (shots && (frames + 1) % shots == 0) { static u32 o[960 * 544];
        for (int y = 0; y < 544; y++) for (int x = 0; x < 960; x++) { u32 c = 0xff000000u;
          if (x >= 116 && x < 116 + 728) { u32 sx = (u32)((x - 116) * w / 728), sy = (u32)(y * h / 544); c = fb[sy * w + sx]; }
          else { int s = x >= 116 + 728; const bar_img *b = &B[s]; if (b->ok) { float fu = ((float)(s ? x - 844 : x) + 0.5f) / 116.0f * BAR_W - 0.5f, fv = ((float)y + 0.5f) / 544.0f * BAR_H - 0.5f; // (bilinear, as the GPU)
              int u0 = (int)floorf(fu), v0 = (int)floorf(fv); float au = fu - u0, av = fv - v0; c = 0xff000000u;
              for (int ch = 0; ch < 3; ch++) { float r = 0; for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) { int uu = u0 + i, vv = v0 + j; uu = uu < 0 ? 0 : uu >= BAR_W ? BAR_W - 1 : uu; vv = vv < 0 ? 0 : vv >= BAR_H ? BAR_H - 1 : vv;
                  r += (float)(b->px[vv * BAR_W + uu] >> (8 * ch) & 255) * (i ? au : 1 - au) * (j ? av : 1 - av); } c |= (u32)(r + 0.5f) << (8 * ch); } } }
          o[y * 960 + x] = c; }
        char f[600]; snprintf(f, sizeof f, "%s/bars_%05d.bmp", dir_, frames + 1); SDL_Surface *sf = SDL_CreateRGBSurfaceWithFormatFrom(o, 960, 544, 32, 960 * 4, SDL_PIXELFORMAT_RGB888); SDL_SaveBMP(sf, f); SDL_FreeSurface(sf); } } }
  host_frame((const u8 *)fb, w, h, w * 4, 32);
}

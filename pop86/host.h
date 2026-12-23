#pragma once
#include "pop.h"
#include <unistd.h>
void host_begin(const char *dir); void host_end(void); u64 host_us(void); u64 host_tick(void); /* host_tick: real microseconds, never the virtual clock (for counters) */ u64 host_wall(void); void host_sleep(u32 ms); void host_events(void); void host_vsync(void);
void host_frame(const u8 *p, u32 w, u32 h, u32 pitch, u32 bpp); void host_frame_wait(void); int host_flag(const char *name); /* a switch file in the game's data folder (Vita; the PC uses environment variables: 0) */ /* before writing into the shown surface: the last picture's copy is done */
void win_post(u32 m, u32 w, u32 l); void win_mouse(int x, int y);
int host_username(char *o, int n); void host_text_entry(const char *initial, int max, int clear, int enter); /* the system keyboard for a game's name box */ /* the console user's name (UTF-8; Vita: the system's user name, PC: POP_USERNAME), 0 if none */
extern u64 pop_st[12]; /* where the main thread's time goes: 0 sleeps, 1 their us, 2 thread hand-overs, 3 their us, 4 PeekMessage calls, 5 host_events us */
void host_sound(void); void snd_mix(s16 *out, u32 frames, u32 rate); // (the host calls snd_mix from its sound thread)
int pop_main(const char *dir, const char *exe, const char *save, int trace); void pop_end(const char *why); u8 *guest_block(u32 n);
// GPU drawing (Pizza Frenzy: native/pizza/gdraw.c): a picture as textured quads over images in guest memory (32-bit ARGB, pitch in pixels).
// mode 0: opaque copy (alpha ignored); 1: premultiplied blend: a = tex.a * mul[3]/255, rgb = (tex.rgb * mul/255 + add/255) * a, then + dst * (1 - a).
// fl bit 0 / 1: mirrored in x / y. x, y, w, h: the place in the game's picture (w x h of it, e.g. 800 x 600). ver: changes when the image's pixels change.
typedef struct { u32 bits, w, h, pitch, ver; } hg_tex;
typedef struct { u16 tex; u8 mode, fl; float x, y, w, h; u16 sx, sy, sw, sh; u8 mul[4]; s16 add[3]; u16 pad; } hg_quad;
void host_gframe(const hg_quad *q, int n, const hg_tex *t, int nt, u32 w, u32 h); int host_gpu_init(void); /* 1: the host can draw quads */
// the key of a game image in the pre-scaled cache (ux0:data/popcap/<game>/scaled/<key>.bin, built on the PC: bake.py): FNV-1a 64 over size and pixels
static inline u64 hg_key(const u8 *p, u32 w, u32 h, u32 pitch) { u64 x = 1469598103934665603ull ^ ((u64)w << 32 | h); x *= 1099511628211ull;
  for (u32 y = 0; y < h; y++) { const u32 *r = (const u32 *)(const void *)(p + (size_t)y * pitch * 4); for (u32 i = 0; i < w; i++) x = (x ^ r[i]) * 1099511628211ull; } return x; }
// trophies (trophy_vita.c on the Vita; the PC logs them): the game's side (native/<game>/trophy.c) calls trophy_unlock with a trophy id
void trophy_unlock(int id); int trophy_dialog_busy(void); void trophy_dialog_frame(void); void trophy_start(void);

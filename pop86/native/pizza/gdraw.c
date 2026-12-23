// native/pizza/gdraw.c: GPU drawing for Pizza Frenzy. The engine draws everything in software (DirectDraw surfaces, no Direct3D path):
// four dispatchers (cdecl: target image, clip rect float[4], source image, source rect float[4], x, y, scale x, scale y, rotation, ...;
// 4ca3b0 copy, 4cb310 blend, 4cbac0 tint, 4cc270 multiply) clip and lock, then call one of ~20 leaf functions
// (cdecl: target view, source view, ...; view = {w, h, pitch in pixels, bits}) that write the pixels.
// GPU mode (Vita: on unless nogpu.txt; PC: POP_GPU=1): a leaf whose target is the shown back buffer is not run; it becomes a quad
// (hg_quad, host.h) over the source image's texture, and the host draws the quads of a picture (Vita: GXM on the render thread; PC:
// a software model of the same arithmetic, for comparing pictures with the normal drawing). Leaves into other images run as before and
// mark that image changed, as do the image class's pixel accessors used outside the dispatchers, its destructor and its (re)allocation.
// PC check (POP_GCHECK=1): counts per leaf, back-buffer use from elsewhere, source-image changes (hashed once per picture).
// Measured (PC, 38 s menu + play): nothing reads the back buffer, nothing else writes it, 62 source images (12.8 MB), none changed after
// first use; ~150 draws a picture.
#include "../common.h"
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
static void lg(const char *f, ...) { va_list a; va_start(a, f); vfprintf(stderr, f, a); va_end(a); }
extern u32 pop_bb_lo, pop_bb_hi, pop_bb_pitch, pop_bb_w, pop_bb_h, pop_gd_depth, pop_gd_flock, pop_gd_fblt;
static int gck = -1, gpu = -1;
static int on(void) { if (gck < 0) { const char *e = getenv("POP_GCHECK"); gck = e && *e == '1'; } return gck; }
static int gpu_on(void) {
  if (gpu < 0) {
#ifdef __vita__
    gpu = !host_flag("nogpu.txt") && host_gpu_init();
#else
    const char *e = getenv("POP_GPU"); gpu = e && *e == '1' && host_gpu_init();
#endif
    if (gpu) lg("GPU drawing on\n");
  }
  return gpu;
}

static u32 cur_src, cur_dst, cur_disp, n_lock_out, n_lock_used;
static u32 n_disp[4], n_leaf[32], n_scr[32], n_srcscr, n_unsup; static u64 a_scr[32];
// leaves: address, kind (0 copy, 1 blend, 2 multiply, 3 tint, 9 not drawn on the GPU), geometry (0 plain, 1 stretched (flags at argument
// fa), 2 moved by a part of a pixel (fx, fy at arguments 3, 4), 3 both (flags at fa)), the colour argument (0: none). Arguments count from 1
// (1 = target view, 2 = source view). "?" = argument places by analogy, not yet seen.
typedef struct { u32 at; u8 kind, geo, fa, ca; } leaf_t;
static const leaf_t LF[] = {
  {0x4c1e90, 0, 0, 0, 0}, {0x4c30a0, 1, 0, 0, 3}, {0x4c3870, 2, 0, 0, 3}, {0x4c5e70, 3, 0, 0, 3},
  {0x4c5400, 1, 1, 3, 4}, {0x4c31b0, 1, 3, 5, 6}, {0x4c4db0, 1, 2, 0, 5}, {0x4c6490, 3, 1, 3, 4},
  {0x4c55d0, 3, 2, 0, 5}, {0x4c66f0, 2, 2, 0, 5}, {0x4c3a00, 2, 3, 5, 6},
  {0x4c4680, 0, 1, 3, 0} /* ? */, {0x4c2930, 0, 3, 5, 0} /* ? */, {0x4c44b0, 9, 0, 0, 0}, {0x4c4230, 0, 2, 0, 0} /* ? */,
  {0x4c51b0, 9, 0, 0, 0}, {0x4c5b80, 9, 0, 0, 0}, {0x4c6010, 3, 3, 5, 6} /* ? */, {0x4c6c80, 2, 1, 3, 4} /* ? */, {0x4c3590, 9, 0, 0, 0},
  {0x4c9f50, 9, 0, 0, 0}, {0x4ca110, 9, 0, 0, 0}, {0x4ca1f0, 9, 0, 0, 0}, {0x4ca2d0, 9, 0, 0, 0} };
#define NLEAF (int)(sizeof LF / sizeof LF[0])

// ---- textures: image object -> slot (hg_tex); the object holds +0x34 w, +0x38 h, +0x3c bits (its pitch is its width) ----
#define NT 4096
static hg_tex GT[NT]; static u32 GO[NT]; static int ngt; static u16 HM[2 * NT];
static int slot_find(u32 o, int add) {
  u32 h = (o * 2654435761u) >> 19 & (2 * NT - 1);
  while (HM[h]) { if (GO[HM[h] - 1] == o) return HM[h] - 1; h = (h + 1) & (2 * NT - 1); }
  if (!add || ngt == NT) return -1;
  int i = ngt++; HM[h] = (u16)(i + 1); GO[i] = o; memset(&GT[i], 0, sizeof GT[i]); return i;
}
static int slot_of(u32 o) {
  int i = slot_find(o, 1); if (i < 0) return -1;
  hg_tex *t = &GT[i]; u32 bits = M32(o + 0x3c), w = M32(o + 0x34), h = M32(o + 0x38);
  if (t->bits != bits || t->w != w || t->h != h) { t->bits = bits; t->w = w; t->h = h; t->pitch = w; t->ver++; }
  return i;
}
static void slot_dirty(u32 o) { int i = slot_find(o, 0); if (i >= 0) GT[i].ver++; }

// ---- the quads of the picture being drawn ----
#define NQ 8192
static hg_quad Q[NQ]; static int nq; static u32 n_qover;
static int clampi(s32 v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
// returns 1 when the leaf became a quad (and must not run)
static int to_quad(cpu_t *c, int k) {
  const leaf_t *L = &LF[k]; if (L->kind == 9) return 0;
  u32 sp = c->esp, D = M32(sp + 4), S = M32(sp + 8), db = M32(D + 0xc), sb = M32(S + 0xc);
  s32 dw = (s32)M32(D), dh = (s32)M32(D + 4), sw = (s32)M32(S), sh = (s32)M32(S + 4);
  if (dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return 1; // nothing to draw (the leaf would draw nothing either)
  int ti = slot_of(cur_src); if (ti < 0) return 0;
  hg_tex *t = &GT[ti]; if (sb < t->bits || sb >= t->bits + t->pitch * t->h * 4) return 0; // a view not inside its object's image: draw it as before
  if (nq == NQ) { n_qover++; return 0; }
  hg_quad *q = &Q[nq]; memset(q, 0, sizeof *q);
  u32 so = (sb - t->bits) / 4, doff = (db - pop_bb_lo) / 4, bp = pop_bb_pitch / 4;
  q->tex = (u16)ti; q->sx = (u16)(so % t->pitch); q->sy = (u16)(so / t->pitch); q->sw = (u16)sw; q->sh = (u16)sh;
  q->x = (float)(doff % bp); q->y = (float)(doff / bp); q->w = (float)dw; q->h = (float)dh;
  if (L->geo == 1 || L->geo == 3) q->fl = (u8)(M32(sp + 4 * L->fa) & 3);
  if (L->geo == 2) { q->x += (float)M32(sp + 12) / 255.0f; q->y += (float)M32(sp + 16) / 255.0f; q->w = (float)sw; q->h = (float)sh; }
  q->mul[0] = q->mul[1] = q->mul[2] = q->mul[3] = 255; q->mode = 1;
  u32 col = L->ca ? M32(sp + 4 * L->ca) : 0;
  switch (L->kind) {
  case 0: q->mode = 0; break;
  case 1: { s32 al = (s32)M32(col); if (al <= 0) return 1; q->mul[3] = (u8)(al > 255 ? 255 : al); break; }
  case 2: for (int j = 0; j < 3; j++) q->mul[j] = (u8)clampi((s32)M32(col + 4 * j), 0, 255); q->mul[3] = M8(col + 12); break;
  case 3: for (int j = 0; j < 3; j++) q->add[j] = (s16)clampi((s32)M32(col + 4 * j), -1023, 1023); q->mul[3] = M8(col + 12); break;
  }
  if (q->mode == 1 && !q->mul[3]) return 1;
  nq++; return 1;
}

// ---- PC check: source images hashed once per picture ----
typedef struct { u32 obj, bits, w, h, pitch; u64 hash; u32 frame, changes, dirty, missed; } tex_t;
static tex_t TX[4096]; static int ntx; static u32 frame_no, n_tx_changed, n_tx_missed, n_tx_dirtymark; static u64 b_tx_changed, b_tx_used;
static tex_t *tex_of(u32 o) { for (int i = 0; i < ntx; i++) if (TX[i].obj == o) return &TX[i]; if (ntx == 4096) return 0; tex_t *t = &TX[ntx++]; memset(t, 0, sizeof *t); t->obj = o; t->frame = ~0u; return t; }
static u64 hash_img(u32 bits, u32 w, u32 h, u32 pitch) { u64 x = 1469598103934665603ull; for (u32 y = 0; y < h; y++) { const u32 *r = (const u32 *)(G + bits + y * pitch * 4); for (u32 i = 0; i < w; i++) x = (x ^ r[i]) * 1099511628211ull; } return x; }
static void tex_use(u32 o, u32 sb) {
  tex_t *t = tex_of(o); if (!t || t->frame == frame_no) return; t->frame = frame_no;
  u32 bits = M32(o + 0x3c), w = M32(o + 0x34), h = M32(o + 0x38), pitch = M32(o + 0x2c);
  if (sb < bits || sb >= bits + pitch * h * 4) { static int n; if (n++ < 8) lg("[gd] source view %08x outside its image %08x (%u x %u, pitch %u)\n", sb, bits, w, h, pitch); return; }
  u64 hs = hash_img(bits, w, h, pitch); b_tx_used += (u64)w * h * 4;
  if (t->bits != bits || t->w != w || t->h != h || t->hash != hs) { if (t->bits) { n_tx_changed++; b_tx_changed += (u64)w * h * 4; t->changes++; if (!t->dirty) { n_tx_missed++; t->missed++; } } }
  t->bits = bits; t->w = w; t->h = h; t->pitch = pitch; t->hash = hs; t->dirty = 0;
}
static void tex_dirty(u32 o) { for (int i = 0; i < ntx; i++) if (TX[i].obj == o) { TX[i].dirty = 1; n_tx_dirtymark++; } }
static void obj_changed(u32 o) { slot_dirty(o); if (on()) tex_dirty(o); }

static void disp(cpu_t *c, int k, void (*orig)(cpu_t *)) {
  u32 sp = c->esp, so = cur_src, dob = cur_dst, dd = cur_disp;
  cur_dst = M32(sp + 4); cur_src = M32(sp + 12); cur_disp = (u32)k + 1; if (on()) n_disp[k]++;
  pop_gd_depth++; orig(c); pop_gd_depth--; cur_src = so; cur_dst = dob; cur_disp = dd;
}
// returns 1 when the leaf must not run
static int leaf(cpu_t *c, int k) {
  u32 sp = c->esp, D = M32(sp + 4), S = M32(sp + 8), db = M32(D + 0xc), sb = M32(S + 0xc);
  int scr = pop_bb_lo && db >= pop_bb_lo && db < pop_bb_hi;
  if (!scr) obj_changed(cur_dst);
  if (on()) { n_leaf[k]++; if (sb >= pop_bb_lo && sb < pop_bb_hi) n_srcscr++;
    if (scr) { tex_use(cur_src, sb); n_scr[k]++; a_scr[k] += (u64)M32(D) * M32(D + 4); } }
  if (!scr || !gpu_on() || !cur_disp) return 0;
  if (to_quad(c, k)) { c->esp += 4; return 1; }
  n_unsup++; { static u8 told[32]; if (!told[k]) { told[k] = 1; lg("[gd] leaf %06x onto the screen is not drawn on the GPU (args %08x %08x %08x %08x)\n", LF[k].at, M32(sp + 12), M32(sp + 16), M32(sp + 20), M32(sp + 24)); } }
  return 0;
}
void gd_frame(void) { frame_no++; }
int gd_present(int deferred) {
  if (!gpu_on()) return 0;
  if (!deferred) { nq = 0; return 0; }
  host_gframe(Q, nq, GT, ngt, pop_bb_w, pop_bb_h); nq = 0; return 1;
}
void gd_report(void) {
  { extern void snd_report(void) __attribute__((weak)); if (snd_report) snd_report(); }
  { extern void hsv_report(void) __attribute__((weak)); if (hsv_report) hsv_report(); }
  { extern void zoom_report(void) __attribute__((weak)); if (zoom_report) zoom_report(); }
  { extern void zoom4_report(void) __attribute__((weak)); if (zoom4_report) zoom4_report(); }
  { extern void jpeg_report(void) __attribute__((weak)); if (jpeg_report) jpeg_report(); }
  if (gpu_on()) lg("[gd] GPU: %d textures, draws not on the GPU %u, quad list full %u times\n", ngt, n_unsup, n_qover);
  if (!on()) return;
  lg("[gd] dispatcher calls: copy %u blend %u tint %u multiply %u; leaves with the screen as source %u\n", n_disp[0], n_disp[1], n_disp[2], n_disp[3], n_srcscr);
  for (int k = 0; k < NLEAF; k++) if (n_leaf[k]) lg("[gd] leaf %06x: %u calls, %u onto the screen, %.1f Mpx\n", LF[k].at, n_leaf[k], n_scr[k], a_scr[k] / 1e6);
  u64 tb = 0; for (int i = 0; i < ntx; i++) tb += (u64)TX[i].w * TX[i].h * 4;
  lg("[gd] %u pictures; %d source images (%.1f MB), used per picture %.2f MB; changed %u times (%.1f MB in all), %u of them without a mark first (missed); marks %u\n", frame_no, ntx, tb / 1048576.0, frame_no ? b_tx_used / 1048576.0 / frame_no : 0, n_tx_changed, b_tx_changed / 1048576.0, n_tx_missed, n_tx_dirtymark);
  for (int i = 0; i < ntx; i++) if (TX[i].changes) lg("[gd]   image %08x %u x %u changed %u times, missed %u\n", TX[i].obj, TX[i].w, TX[i].h, TX[i].changes, TX[i].missed);
  lg("[gd] image accessors outside the draw functions %u, of images already used on the screen %u\n", n_lock_out, n_lock_used);
  lg("[gd] back buffer: locks from outside the draw functions %u, blits into/from it %u\n", pop_gd_flock, pop_gd_fblt);
}

#define T(a) extern void T_00##a(cpu_t *c) __attribute__((weak));
T(4ca3b0) T(4cb310) T(4cbac0) T(4cc270)
T(4c1e90) T(4c30a0) T(4c3870) T(4c5e70) T(4c31b0) T(4c4db0) T(4c6490) T(4c66f0) T(4c3a00)
T(4c4680) T(4c2930) T(4c44b0) T(4c4230) T(4c51b0) T(4c5b80) T(4c6010) T(4c6c80) T(4c3590) T(4c9f50) T(4ca110) T(4ca1f0) T(4ca2d0)
T(4be7e0) T(4be7c0) T(4be940) T(4be9a0)
void H_stretch_blend(cpu_t *c); void H_tint_dither(cpu_t *c);
void H_gd_4ca3b0(cpu_t *c) { disp(c, 0, T_004ca3b0); }
void H_gd_4cb310(cpu_t *c) { disp(c, 1, T_004cb310); }
void H_gd_4cbac0(cpu_t *c) { disp(c, 2, T_004cbac0); }
void H_gd_4cc270(cpu_t *c) { disp(c, 3, T_004cc270); }
#define L(i, a) void H_gl_##a(cpu_t *c) { if (!leaf(c, i)) T_00##a(c); }
L(0, 4c1e90) L(1, 4c30a0) L(2, 4c3870) L(3, 4c5e70) L(5, 4c31b0) L(6, 4c4db0) L(7, 4c6490) L(9, 4c66f0) L(10, 4c3a00)
L(11, 4c4680) L(12, 4c2930) L(13, 4c44b0) L(14, 4c4230) L(15, 4c51b0) L(16, 4c5b80) L(17, 4c6010) L(18, 4c6c80) L(19, 4c3590)
L(20, 4c9f50) L(21, 4ca110) L(22, 4ca1f0) L(23, 4ca2d0)
void H_gl_4c5400(cpu_t *c) { if (!leaf(c, 4)) H_stretch_blend(c); }
void H_gl_4c55d0(cpu_t *c) { if (!leaf(c, 8)) H_tint_dither(c); }
// the image class (thiscall, ecx = image): 4be7e0 lock(rect) -> view, 4be7c0 pixels for writing (the loaders), 4be940 destructor body,
// 4be9a0 (re)allocation (w, h). Outside the dispatchers each of them means the pixels may change.
static void acc(cpu_t *c) { if (!pop_gd_depth) { obj_changed(c->ecx); if (on()) { n_lock_out++; if (slot_find(c->ecx, 0) >= 0) n_lock_used++; } } }
void H_gd_lock(cpu_t *c) { acc(c); T_004be7e0(c); }
void H_gd_wbits(cpu_t *c) { acc(c); T_004be7c0(c); }
void H_gd_dtor(cpu_t *c) { obj_changed(c->ecx); T_004be940(c); }
void H_gd_alloc(cpu_t *c) { u32 o = c->ecx; T_004be9a0(c); obj_changed(o); }

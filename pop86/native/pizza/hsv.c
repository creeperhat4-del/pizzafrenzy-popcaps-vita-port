// native/pizza/hsv.c: the hue/saturation/brightness shift Pizza Frenzy runs over a whole image when a delivery car appears
// (2026-12-23; port/SPEEDUP_GUIDE.md). On the Vita it cost ~170 ms on the game thread per car (the "spike when I deliver a pizza").
// 4be830 (thiscall image, filter): for every pixel (image +0x28 w, +0x2c h, +0x30 bits BGRA) calls filter->vtable[0](x, y, r, g, b,
// a, &r', &g', &b', &a') and writes the result back. Filter class with vtable 0x50312c (made by 47b460): vtable[0] = 47b550 =
// rgb2hsv (47b130), h += [+8] wrapped to 0..360, s += [+0xc] and v += [+0x10] clamped to 0..1, hsv2rgb (47b2d0); alpha kept.
// Rewritten from the machine code with the translator's x87 rules (stack in double, float on every store, floor 4ad8e0, ftol =
// truncation), so the bytes match; rows run on cores 0/1/2 (par.c). Any other filter: the game's loop as before.
// PC check: POP_HSVCHECK=1 runs the game's loop too and compares every pixel. POP_HSV=0: off.
#include "../common.h"
#include "host.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
extern void T_004be830(cpu_t *c) __attribute__((weak));
typedef void (*par_fn)(void *a, int y0, int y1); void par_rows(int n, par_fn fn, void *a);

typedef struct { double k255i, k60i, k255, z, c2, c4, k60, c360, one; double dh, ds, dv; u8 *bits; int w; } hsvk;
static inline u8 ftol8(double v) { s64 r = v > -9.2e18 && v < 9.2e18 ? (s64)v : (s64)0x8000000000000000ll; return (u8)r; }

static void rgb2hsv(const hsvk *k, int r, int g, int b, float *h, float *s, float *v) {
  float fr = (float)((double)r * k->k255i), fg = (float)((double)g * k->k255i), fb = (float)((double)b * k->k255i);
  float mn = fg < fr ? fg : fr; if (fb < mn) mn = fb;
  float mx = fr < fg ? fg : fr; if (mx < fb) mx = fb;
  *v = mx; float d = (float)((double)mx - (double)mn);
  if ((double)mx == k->z) { *s = 0.0f; *h = -1.0f; return; }
  *s = (float)((double)d / (double)mx);
  if ((double)d == k->z) { *h = 0.0f; return; }
  double t;
  if (fr == mx) t = ((double)fg - (double)fb) / (double)d;
  else if (fg == mx) t = ((double)fb - (double)fr) / (double)d + k->c2;
  else t = ((double)fr - (double)fg) / (double)d + k->c4;
  float hf = (float)t; double u = (double)hf * k->k60; *h = (float)u; if (u < k->z) *h = (float)(u + k->c360);
}
static void hsv2rgb(const hsvk *k, float h, float s, float v, u8 *r, u8 *g, u8 *b) {
  if ((double)s == k->z) { *r = *g = *b = ftol8((double)v * k->k255); return; }
  double hk = (double)h * k->k60i; float hs = (float)hk; s64 fl = (s64)floor(hk); u32 i = (u32)fl;
  double f = (double)hs - (double)(s32)i;
  float p = (float)((k->one - (double)s) * (double)v);
  float q = (float)((k->one - (double)s * f) * (double)v);
  float t = (float)((k->one - (k->one - f) * (double)s) * (double)v);
  float a, bb, cc;
  switch (i) { case 0: a = v; bb = t; cc = p; break; case 1: a = q; bb = v; cc = p; break; case 2: a = p; bb = v; cc = t; break;
    case 3: a = p; bb = q; cc = v; break; case 4: a = t; bb = p; cc = v; break; default: a = v; bb = p; cc = q; break; }
  *r = ftol8((double)a * k->k255); *g = ftol8((double)bb * k->k255); *b = ftol8((double)cc * k->k255);
}
static void px(const hsvk *k, u8 *p) {
  float h, s, v; rgb2hsv(k, p[2], p[1], p[0], &h, &s, &v);
  double H = (double)h + k->dh; h = (float)H;
  s = (float)((double)s + k->ds); v = (float)((double)v + k->dv);
  if (H > k->c360) { do H -= k->c360; while (H > k->c360); h = (float)H; }
  if (H < k->z) { do H += k->c360; while (H < k->z); h = (float)H; }
  if ((double)s < k->z) s = 0.0f; else if ((double)s > k->one) s = 1.0f;
  if ((double)v < k->z) v = 0.0f; else if ((double)v > k->one) v = 1.0f;
  u8 r, g, b; hsv2rgb(k, h, s, v, &r, &g, &b); p[2] = r; p[1] = g; p[0] = b;
}
// the result depends only on the colour, so each slice keeps a small cache colour -> colour (art repeats colours a lot)
static void rows(void *a, int y0, int y1) { const hsvk *k = a; u32 ck[1024], cv[1024]; memset(ck, 0xff, sizeof ck);
  for (int y = y0; y < y1; y++) { u8 *p = k->bits + (size_t)y * k->w * 4;
    for (int x = 0; x < k->w; x++, p += 4) { u32 rgb = (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16, i = (rgb * 2654435761u) >> 22;
      if (ck[i] == rgb) { p[0] = (u8)cv[i]; p[1] = (u8)(cv[i] >> 8); p[2] = (u8)(cv[i] >> 16); continue; }
      px(k, p); ck[i] = rgb; cv[i] = (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16; } } }

static int on = -1, chk; static u32 n_img, n_bad; static u64 n_px, us_nat;
void H_img_filter(cpu_t *c) {
  if (on < 0) { const char *e = getenv("POP_HSV"); on = !(e && *e == '0'); e = getenv("POP_HSVCHECK"); chk = e && *e == '1'; }
  u32 img = c->ecx, flt = M32(c->esp + 4); int w = (int)M32(img + 0x28), h = (int)M32(img + 0x2c);
  if (!on || !flt || M32(M32(flt)) != 0x47b550u || w <= 0 || h <= 0) { T_004be830(c); return; }
  hsvk k = { MF(0x503110), MF(0x503114), MF(0x503118), MF(0x506714), MF(0x500670), MF(0x5002cc), MF(0x4fa544), MF(0x50310c), MF(0x4fadf0),
             MF(flt + 8), MF(flt + 0xc), MF(flt + 0x10), G + M32(img + 0x30), w };
  size_t n = (size_t)w * h * 4; u8 *ref = 0;
  if (chk) { ref = malloc(n); memcpy(ref, k.bits, n); cpu_t c2 = *c; T_004be830(&c2); u8 *game = malloc(n); memcpy(game, k.bits, n); memcpy(k.bits, ref, n); free(ref); ref = game; }
  u64 t0 = host_tick(); par_rows(h, rows, &k); us_nat += host_tick() - t0; n_img++; n_px += (u64)w * h;
  if (ref) { u32 bad = 0; for (size_t i = 0; i < n; i++) bad += ref[i] != k.bits[i];
    if (bad) { n_bad++; size_t i = 0; while (ref[i] == k.bits[i]) i++; fprintf(stderr, "[hsv] %dx%d (%g,%g,%g): %u bytes differ, first at %zu: game %u, native %u\n", w, h, k.dh, k.ds, k.dv, bad, i, ref[i], k.bits[i]); }
    free(ref); }
  c->esp += 8;
}
void hsv_report(void) { if (!n_img) return; fprintf(stderr, "[hsv] colour shift in native code: %u images, %.2f Mpixels, %.1f ms", n_img, n_px / 1e6, us_nat / 1000.0);
  if (chk) fprintf(stderr, ", checked against the game: %u differ", n_bad); fprintf(stderr, "\n"); }

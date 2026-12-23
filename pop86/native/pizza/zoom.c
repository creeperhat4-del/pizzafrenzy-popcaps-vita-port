// native/pizza/zoom.c: the game's image rescaling (4cf990, "general filtered image rescaling", Mitchell filter) in native C, its rows
// and columns split over cores 0/1/2 (par.c). 2026-12-23; port/SPEEDUP_GUIDE.md. On the Vita it cost 0.3-0.7 s per picture at level loads.
// 4cf990 (thiscall zoom object, dst, src; ret 8) scales one byte channel of src into dst (images {w, h, step, pitch, bits}); the resize
// method 4becb0 calls it 4 times (channels 2, 1, 0, 3). Steps, as in the machine code (pop86's x87 rules: doubles, ftol = truncation):
// contributor lists for x (dst.w from src.w) and y (dst.h from src.h): scale = dst/src; scale < 1 widens the filter (width = support /
// scale, weights * scale' with scale' = 1 / (1 / scale)); index mirrored at the edges; horizontal pass into a temporary dst.w x src.h
// byte image, vertical pass into dst; each sum starts at 0.0, adds byte * weight in list order, is clamped to 0..255 and truncated.
// Left as the game leaves it: the row cache 0x540514 (image) / 0x5313e0 (row) / 0x540510 (row address) = dst, last row. The game's
// temporary allocations (all freed before it returns) are not made. Only for the Mitchell filter object (vtable support 4cf850 = 2.0,
// filter 4cf860), other filters and odd sizes: the game's code. PC check: POP_ZOOMCHECK=1 runs the game's code too and compares.
// Off: POP_ZOOM=0 (PC), nozoom.txt (Vita).
#include "../common.h"
#include "host.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
extern void T_004cf990(cpu_t *c) __attribute__((weak));
typedef void (*par_fn)(void *a, int y0, int y1); void par_rows(int n, par_fn fn, void *a);

typedef struct { s32 idx; double w; } zc;
typedef struct { int n; zc *c; } zl;
static double B_, C_, K[16];
// 4cf860, operation by operation (x87 stack kept in doubles, the same order of operations)
static double mitchell(double x) {
  double t2 = x * x, ax = x; if (x < 0.0) ax = -x;
  if (ax < 1.0) { double ck70 = C_ * 6.0, p = (12.0 - B_ * 9.0) - ck70; double t3 = t2 * ax; double r1 = p * t3 + (6.0 - (B_ + B_));
    double s = ((B_ * 12.0 + ck70) - 18.0) * t2; return (r1 + s) * K[0]; }
  if (ax < 2.0) { double u = B_ * -1.0 - C_ * 6.0; double t3 = t2 * ax; double w1 = u * t3; double v = (C_ * 30.0 + B_ * 6.0) * t2; double w2 = w1 + v;
    double xx = (B_ * -12.0 - C_ * 48.0) * ax; double w3 = w2 + xx; return (w3 + (C_ * 24.0 + B_ * 8.0)) * K[0]; }
  return 0.0;
}
// contributor lists for nout outputs from nin inputs (scale = nout / nin, computed by the caller as the game does)
static zl *contribs(int nout, int nin, double scale, double fw, int *ok) {
  zl *L = calloc((size_t)nout, sizeof *L); if (!L) { *ok = 0; return 0; }
  for (int i = 0; i < nout && *ok; i++) {
    double fscale = 1.0 / scale, center = (double)i * fscale, lo, hi, mult = 0;
    if (scale < 1.0) { double width = fw * fscale; lo = ceil(center - width); hi = floor(center + width); mult = 1.0 / fscale; }
    else { lo = ceil(center - fw); hi = floor(center + fw); }
    int left = (int)lo, right = (int)hi; if (right < left) continue;
    L[i].c = malloc(sizeof(zc) * (size_t)(right - left + 1)); if (!L[i].c) { *ok = 0; break; }
    for (int j = left; j <= right; j++) {
      double w = scale < 1.0 ? mitchell((center - (double)j) * mult) * mult : mitchell(center - (double)j);
      int k = j < 0 ? -j : j >= nin ? 2 * nin - j - 1 : j; if (k < 0 || k >= nin) { *ok = 0; break; } // (the game would read outside its row)
      L[i].c[L[i].n].idx = k; L[i].c[L[i].n].w = w; L[i].n++; } }
  return L;
}
static void zl_free(zl *L, int n) { if (!L) return; for (int i = 0; i < n; i++) free(L[i].c); free(L); }
static inline u8 sum8(const zl *l, const u8 *b, int stride) {
  double s = 0.0; if (l->n <= 0) return 0;
  for (int k = 0; k < l->n; k++) s = s + (double)(s32)b[(size_t)l->c[k].idx * stride] * l->c[k].w;
  if (s < 0.0) s = 0.0; else if (s > 255.0) s = 255.0; return (u8)(s64)s;
}
typedef struct { zl *X, *Y; u8 *tmp; u32 sbits, sstep, spitch, dbits, dstep, dpitch; int sw, sh, dw, dh; } zjob;
static void hpass(void *a, int y0, int y1) { const zjob *j = a; u8 row[4096];
  for (int y = y0; y < y1; y++) { const u8 *s = G + j->sbits + (size_t)j->spitch * y; for (int i = 0; i < j->sw; i++) row[i] = s[(size_t)j->sstep * i];
    u8 *t = j->tmp + (size_t)y * j->dw; for (int x = 0; x < j->dw; x++) t[x] = sum8(&j->X[x], row, 1); } }
static void vpass(void *a, int x0, int x1) { const zjob *j = a;
  for (int x = x0; x < x1; x++) { u8 *d = G + j->dbits + (size_t)j->dstep * x; for (int y = 0; y < j->dh; y++) d[(size_t)j->dpitch * y] = sum8(&j->Y[y], j->tmp + x, j->dw); } }

static int on = -1, chk; static u32 n_call, n_bad, n_game; static u64 us_nat;
void H_zoom(cpu_t *c) {
  if (on < 0) {
#ifdef __vita__
    on = !host_flag("nozoom.txt"); chk = 0;
#else
    const char *e = getenv("POP_ZOOM"); on = !(e && *e == '0'); e = getenv("POP_ZOOMCHECK"); chk = e && *e == '1';
#endif
  }
  u32 self = c->ecx, dst = M32(c->esp + 4), src = M32(c->esp + 8), flt = M32(self + 4), vt = flt ? M32(flt) : 0;
  zjob j = { 0, 0, 0, M32(src + 0x10), M32(src + 8), M32(src + 0xc), M32(dst + 0x10), M32(dst + 8), M32(dst + 0xc), (int)M32(src), (int)M32(src + 4), (int)M32(dst), (int)M32(dst + 4) };
  if (!on || !vt || M32(vt + 4) != 0x4cf850u || M32(vt + 8) != 0x4cf860u || j.sw <= 0 || j.sh <= 0 || j.dw <= 0 || j.dh <= 0 || j.sw > 4096 || j.sh > 4096) { n_game++; T_004cf990(c); return; }
  { static int lgz = -1; if (lgz < 0) lgz = getenv("POP_ZOOMLOG") != 0; if (lgz) fprintf(stderr, "[zoom] %dx%d -> %dx%d step %u src %08x\n", j.sw, j.sh, j.dw, j.dh, j.sstep, j.sbits); }
  u64 t0 = host_tick(); B_ = MD(0x5313e8u); C_ = MD(0x5313f0u); K[0] = MD(0x50bc08u);
  double fw = MD(0x505558u), xs = (double)j.dw / (double)j.sw, ys = (double)j.dh / (double)j.sh; int ok = 1;
  j.X = contribs(j.dw, j.sw, xs, fw, &ok); j.Y = ok ? contribs(j.dh, j.sh, ys, fw, &ok) : 0; j.tmp = ok ? malloc((size_t)j.dw * j.sh) : 0;
  if (!ok || !j.tmp) { zl_free(j.X, j.dw); zl_free(j.Y, j.dh); free(j.tmp); n_game++; T_004cf990(c); return; }
  size_t span = (size_t)j.dpitch * (j.dh - 1) + (size_t)j.dstep * (j.dw - 1) + 1; u8 *ref = 0; u32 g3[3] = {0};
  if (chk) { u8 *save = malloc(span); memcpy(save, G + j.dbits, span); cpu_t c2 = *c; T_004cf990(&c2); ref = malloc(span); memcpy(ref, G + j.dbits, span);
    g3[0] = M32(0x540514u); g3[1] = M32(0x5313e0u); g3[2] = M32(0x540510u); memcpy(G + j.dbits, save, span); free(save); }
  par_rows(j.sh, hpass, &j); par_rows(j.dw, vpass, &j);
  M32(0x540514u) = dst; M32(0x5313e0u) = (u32)(j.dh - 1); M32(0x540510u) = j.dpitch * (u32)(j.dh - 1) + j.dbits;
  zl_free(j.X, j.dw); zl_free(j.Y, j.dh); free(j.tmp); us_nat += host_tick() - t0; n_call++;
  if (ref) { u32 bad = 0; size_t first = 0; for (int y = 0; y < j.dh; y++) for (int x = 0; x < j.dw; x++) { size_t o = (size_t)j.dpitch * y + (size_t)j.dstep * x; if (ref[o] != G[j.dbits + o]) { if (!bad) first = o; bad++; } }
    if (g3[0] != M32(0x540514u) || g3[1] != M32(0x5313e0u) || g3[2] != M32(0x540510u)) { fprintf(stderr, "[zoom] row cache differs: game %08x %u %08x, native %08x %u %08x\n", g3[0], g3[1], g3[2], M32(0x540514u), M32(0x5313e0u), M32(0x540510u)); bad++; }
    if (bad) { n_bad++; fprintf(stderr, "[zoom] %dx%d -> %dx%d: %u bytes differ, first at %zu: game %u, native %u\n", j.sw, j.sh, j.dw, j.dh, bad, first, ref[first], G[j.dbits + first]); }
    free(ref); }
  c->esp += 12;
}
void zoom_report(void) { if (n_call || n_game) { fprintf(stderr, "[zoom] rescaling in native code: %u channels, %.1f ms; by the game's code: %u", n_call, us_nat / 1000.0, n_game);
  if (chk) fprintf(stderr, "; checked against the game: %u differ", n_bad); fprintf(stderr, "\n"); } }

// ---- 4becb0 (image resize by sx, sy): its four 4cf990 calls (channels 2, 1, 0, 3 of the same BGRA pixels, the same sizes and filter)
// done as one native pass over whole pixels: the contributor lists are made once and each pixel's four sums run side by side (each
// channel's sum still in the game's order: the same bytes). Range hook 4bedb8..4bee45: zoom object [esp+0x14], src {w, h, 4, pitch,
// bits} at [esp+0x24], dst at [esp+0x38]; src pixels [esi+0x30], new pixels edi. Left as after the fourth call: [esp+0x34] = src + 3,
// [esp+0x48] = edi + 3, the row cache on dst's last row (channel 3). Anything unusual: the four calls one by one (H_zoom).
static double LUT[256];
static void hpass4(void *a, int y0, int y1) { const zjob *j = a;
  for (int y = y0; y < y1; y++) { const u8 *s = G + j->sbits + (size_t)j->spitch * y; u8 *t = j->tmp + (size_t)y * j->dw * 4;
    for (int x = 0; x < j->dw; x++, t += 4) { const zl *l = &j->X[x]; if (l->n <= 0) { t[0] = t[1] = t[2] = t[3] = 0; continue; }
      double s0 = 0.0, s1 = 0.0, s2 = 0.0, s3 = 0.0;
      for (int k = 0; k < l->n; k++) { const u8 *p = s + (size_t)l->c[k].idx * 4; double w = l->c[k].w; s0 = s0 + LUT[p[0]] * w; s1 = s1 + LUT[p[1]] * w; s2 = s2 + LUT[p[2]] * w; s3 = s3 + LUT[p[3]] * w; }
      double v[4] = { s0, s1, s2, s3 }; for (int q = 0; q < 4; q++) { double z = v[q]; if (z < 0.0) z = 0.0; else if (z > 255.0) z = 255.0; t[q] = (u8)(s64)z; } } } }
static void vpass4(void *a, int y0, int y1) { const zjob *j = a; size_t rs = (size_t)j->dw * 4;
  for (int y = y0; y < y1; y++) { const zl *l = &j->Y[y]; u8 *d = G + j->dbits + (size_t)j->dpitch * y;
    for (int x = 0; x < j->dw; x++, d += 4) { if (l->n <= 0) { d[0] = d[1] = d[2] = d[3] = 0; continue; }
      double s0 = 0.0, s1 = 0.0, s2 = 0.0, s3 = 0.0; const u8 *col = j->tmp + (size_t)x * 4;
      for (int k = 0; k < l->n; k++) { const u8 *p = col + (size_t)l->c[k].idx * rs; double w = l->c[k].w; s0 = s0 + LUT[p[0]] * w; s1 = s1 + LUT[p[1]] * w; s2 = s2 + LUT[p[2]] * w; s3 = s3 + LUT[p[3]] * w; }
      double v[4] = { s0, s1, s2, s3 }; for (int q = 0; q < 4; q++) { double z = v[q]; if (z < 0.0) z = 0.0; else if (z > 255.0) z = 255.0; d[q] = (u8)(s64)z; } } } }
// Fast path (default since 2026-12-23 ~13:00): the same sums in float, four channels per NEON instruction. A sum can land on the other
// side of an integer than the game's double sum, so a byte may be 1 off now and then (pictures only; never seen). Exact path:
// zoomexact.txt (Vita) / POP_ZOOMEXACT=1 (PC). The contributor lists are flattened to float weights first.
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif
// each float sum starts at ZB instead of 0. The game's double sums of whole-number results (flat areas, alpha 255) mostly land a hair
// under the whole number and truncate one lower; a tiny negative start does the same in float. PC check (60 resizes): bytes that differ
// in a 373x149 popup 136951 with 0, 28 with -1e-4, 1115 with -1e-3, 148691 with +1/512; largest difference 2 in every case
static float ZB = -1e-4f;
typedef struct { int *st, *n, *idx; float *w; } zf;
static int zf_make(zf *f, const zl *L, int nout, int mulidx) { int tot = 0; for (int i = 0; i < nout; i++) tot += L[i].n > 0 ? L[i].n : 0;
  f->st = malloc(sizeof(int) * (size_t)nout); f->n = malloc(sizeof(int) * (size_t)nout); f->idx = malloc(sizeof(int) * (size_t)(tot + 1)); f->w = malloc(sizeof(float) * (size_t)(tot + 1));
  if (!f->st || !f->n || !f->idx || !f->w) return 0; int o = 0;
  for (int i = 0; i < nout; i++) { f->st[i] = o; f->n[i] = L[i].n > 0 ? L[i].n : 0; for (int k = 0; k < f->n[i]; k++, o++) { f->idx[o] = L[i].c[k].idx * mulidx; f->w[o] = (float)L[i].c[k].w; } }
  return 1; }
static void zf_free(zf *f) { free(f->st); free(f->n); free(f->idx); free(f->w); }
typedef struct { zf X, Y; u8 *tmp; const u8 *src; u8 *dst; u32 spitch, dpitch; int sw, sh, dw, dh; } zjobf;
#ifdef __ARM_NEON
static inline float32x4_t px4(const u8 *p) { uint32_t v; memcpy(&v, p, 4); uint8x8_t b = vreinterpret_u8_u32(vdup_n_u32(v)); return vcvtq_f32_u32(vmovl_u16(vget_low_u16(vmovl_u8(b)))); }
static inline void st4(u8 *d, float32x4_t a) { uint32x4_t u = vminq_u32(vcvtq_u32_f32(a), vdupq_n_u32(255)); uint16x4_t h = vmovn_u32(u); uint8x8_t b = vmovn_u16(vcombine_u16(h, h)); uint32_t v = vget_lane_u32(vreinterpret_u32_u8(b), 0); memcpy(d, &v, 4); }
static void hpassf(void *a, int y0, int y1) { const zjobf *j = a;
  for (int y = y0; y < y1; y++) { const u8 *s = j->src + (size_t)j->spitch * y; u8 *t = j->tmp + (size_t)y * j->dw * 4;
    for (int x = 0; x < j->dw; x++, t += 4) { int n = j->X.n[x]; const int *ix = j->X.idx + j->X.st[x]; const float *w = j->X.w + j->X.st[x]; float32x4_t acc = vdupq_n_f32(ZB);
      for (int k = 0; k < n; k++) acc = vmlaq_n_f32(acc, px4(s + ix[k]), w[k]); st4(t, acc); } } }
// four output pixels (16 bytes) per step down the columns; the row of taps is the same for the whole output row
static void vpassf(void *a, int y0, int y1) { const zjobf *j = a; size_t rs = (size_t)j->dw * 4;
  for (int y = y0; y < y1; y++) { int n = j->Y.n[y]; const int *ix = j->Y.idx + j->Y.st[y]; const float *w = j->Y.w + j->Y.st[y]; u8 *d = j->dst + (size_t)j->dpitch * y; int x = 0;
    for (; x + 4 <= j->dw; x += 4) { float32x4_t a0 = vdupq_n_f32(ZB), a1 = a0, a2 = a0, a3 = a0;
      for (int k = 0; k < n; k++) { uint8x16_t b = vld1q_u8(j->tmp + (size_t)ix[k] * rs + (size_t)x * 4); uint16x8_t lo = vmovl_u8(vget_low_u8(b)), hi = vmovl_u8(vget_high_u8(b)); float wk = w[k];
        a0 = vmlaq_n_f32(a0, vcvtq_f32_u32(vmovl_u16(vget_low_u16(lo))), wk); a1 = vmlaq_n_f32(a1, vcvtq_f32_u32(vmovl_u16(vget_high_u16(lo))), wk);
        a2 = vmlaq_n_f32(a2, vcvtq_f32_u32(vmovl_u16(vget_low_u16(hi))), wk); a3 = vmlaq_n_f32(a3, vcvtq_f32_u32(vmovl_u16(vget_high_u16(hi))), wk); }
      st4(d + x * 4, a0); st4(d + x * 4 + 4, a1); st4(d + x * 4 + 8, a2); st4(d + x * 4 + 12, a3); }
    for (; x < j->dw; x++) { float32x4_t acc = vdupq_n_f32(ZB); for (int k = 0; k < n; k++) acc = vmlaq_n_f32(acc, px4(j->tmp + (size_t)ix[k] * rs + (size_t)x * 4), w[k]); st4(d + x * 4, acc); } } }
#else
// the PC: the same float operations one channel at a time (multiply rounded, then add: what VMLA.F32 does), so the PC check measures the Vita's result
static inline void st1(u8 *d, float z) { if (!(z > 0.0f)) z = 0.0f; if (z > 255.0f) z = 255.0f; *d = (u8)(u32)z; }
static void hpassf(void *a, int y0, int y1) { const zjobf *j = a;
  for (int y = y0; y < y1; y++) { const u8 *s = j->src + (size_t)j->spitch * y; u8 *t = j->tmp + (size_t)y * j->dw * 4;
    for (int x = 0; x < j->dw; x++, t += 4) { int n = j->X.n[x]; const int *ix = j->X.idx + j->X.st[x]; const float *w = j->X.w + j->X.st[x];
      for (int q = 0; q < 4; q++) { float acc = ZB; for (int k = 0; k < n; k++) { float m = (float)s[ix[k] + q] * w[k]; acc = acc + m; } st1(t + q, acc); } } } }
static void vpassf(void *a, int y0, int y1) { const zjobf *j = a; size_t rs = (size_t)j->dw * 4;
  for (int y = y0; y < y1; y++) { int n = j->Y.n[y]; const int *ix = j->Y.idx + j->Y.st[y]; const float *w = j->Y.w + j->Y.st[y]; u8 *d = j->dst + (size_t)j->dpitch * y;
    for (int x = 0; x < j->dw * 4; x++) { float acc = ZB; for (int k = 0; k < n; k++) { float m = (float)j->tmp[(size_t)ix[k] * rs + x] * w[k]; acc = acc + m; } st1(d + x, acc); } } }
#endif
static int exact = -1;
static void four_calls(cpu_t *c, u32 sp, u32 sbase, u32 dbase) { static const int ch[4] = { 2, 1, 0, 3 };
  for (int i = 0; i < 4; i++) { M32(sp + 0x34) = sbase + (u32)ch[i]; M32(sp + 0x48) = dbase + (u32)ch[i];
    cpu_t c2 = *c; c2.esp = sp - 12; M32(c2.esp) = 0; M32(c2.esp + 4) = sp + 0x38; M32(c2.esp + 8) = sp + 0x24; c2.ecx = sp + 0x14; H_zoom(&c2); } }
static u32 n4, n4_game, n4_bad, n4f, n4_maxd; static u64 us4;
void H_zoom4(cpu_t *c) {

  if (on < 0) {
#ifdef __vita__
    on = !host_flag("nozoom.txt"); chk = 0;
#else
    const char *e = getenv("POP_ZOOM"); on = !(e && *e == '0'); e = getenv("POP_ZOOMCHECK"); chk = e && *e == '1';
#endif
  }
  u32 sp = c->esp, sbase = M32(c->esi + 0x30), dbase = c->edi, self = sp + 0x14, flt = M32(self + 4), vt = flt ? M32(flt) : 0;
  zjob j = { 0, 0, 0, sbase, M32(sp + 0x2c), M32(sp + 0x30), dbase, M32(sp + 0x40), M32(sp + 0x44), (int)M32(sp + 0x24), (int)M32(sp + 0x28), (int)M32(sp + 0x38), (int)M32(sp + 0x3c) };
  if (!on || !dbase || !vt || M32(vt + 4) != 0x4cf850u || M32(vt + 8) != 0x4cf860u || j.sstep != 4 || j.dstep != 4 || j.sw <= 0 || j.sh <= 0 || j.dw <= 0 || j.dh <= 0 || j.sw > 4096 || j.sh > 4096) { n4_game++; four_calls(c, sp, sbase, dbase); return; }
  u64 t0 = host_tick(); if (LUT[255] == 0.0) for (int i = 0; i < 256; i++) LUT[i] = (double)i;
  B_ = MD(0x5313e8u); C_ = MD(0x5313f0u); K[0] = MD(0x50bc08u);
  double fw = MD(0x505558u), xs = (double)j.dw / (double)j.sw, ys = (double)j.dh / (double)j.sh; int ok = 1;
  j.X = contribs(j.dw, j.sw, xs, fw, &ok); j.Y = ok ? contribs(j.dh, j.sh, ys, fw, &ok) : 0; j.tmp = ok ? malloc((size_t)j.dw * j.sh * 4) : 0;
  if (!ok || !j.tmp) { zl_free(j.X, j.dw); zl_free(j.Y, j.dh); free(j.tmp); n4_game++; four_calls(c, sp, sbase, dbase); return; }
  size_t span = (size_t)j.dpitch * (j.dh - 1) + (size_t)j.dw * 4; u8 *ref = 0; u32 g3[3] = {0};
  if (chk) { int keep = on; u8 *save = malloc(span); memcpy(save, G + dbase, span); on = 0; four_calls(c, sp, sbase, dbase); on = keep; ref = malloc(span); memcpy(ref, G + dbase, span);
    g3[0] = M32(0x540514u); g3[1] = M32(0x5313e0u); g3[2] = M32(0x540510u); memcpy(G + dbase, save, span); free(save); }
  if (exact < 0) {
#ifdef __vita__
    exact = host_flag("zoomexact.txt");
#else
    const char *e = getenv("POP_ZOOMEXACT"); exact = e && *e == '1'; e = getenv("POP_ZOOMBIAS"); if (e) ZB = (float)atof(e);
#endif
  }
  zjobf f; memset(&f, 0, sizeof f); int fast = !exact && zf_make(&f.X, j.X, j.dw, 4) && zf_make(&f.Y, j.Y, j.dh, 1);
  if (fast) { f.tmp = j.tmp; f.src = G + sbase; f.dst = G + dbase; f.spitch = j.spitch; f.dpitch = j.dpitch; f.sw = j.sw; f.sh = j.sh; f.dw = j.dw; f.dh = j.dh; par_rows(j.sh, hpassf, &f); par_rows(j.dh, vpassf, &f); n4f++; }
  else { par_rows(j.sh, hpass4, &j); par_rows(j.dh, vpass4, &j); }
  zf_free(&f.X); zf_free(&f.Y);
  M32(sp + 0x34) = sbase + 3; M32(sp + 0x48) = dbase + 3;
  M32(0x540514u) = sp + 0x38; M32(0x5313e0u) = (u32)(j.dh - 1); M32(0x540510u) = j.dpitch * (u32)(j.dh - 1) + dbase + 3;
  zl_free(j.X, j.dw); zl_free(j.Y, j.dh); free(j.tmp); { u64 dt = host_tick() - t0; us4 += dt; if (dt > 15000) fprintf(stderr, "[zoom] resize %dx%d -> %dx%d: %.1f ms\n", j.sw, j.sh, j.dw, j.dh, dt / 1000.0); } n4++;
  if (ref) { u32 bad = 0; for (int y = 0; y < j.dh; y++) for (int x = 0; x < j.dw * 4; x++) { size_t o = (size_t)j.dpitch * y + x; bad += ref[o] != G[dbase + o]; { int dd = abs((int)ref[o] - (int)G[dbase + o]); if ((u32)dd > n4_maxd) n4_maxd = (u32)dd; } }
    if (g3[0] != M32(0x540514u) || g3[1] != M32(0x5313e0u) || g3[2] != M32(0x540510u)) { fprintf(stderr, "[zoom] 4 channels: row cache differs: game %08x %u %08x, native %08x %u %08x\n", g3[0], g3[1], g3[2], M32(0x540514u), M32(0x5313e0u), M32(0x540510u)); bad++; }
    if (bad) { n4_bad++; fprintf(stderr, "[zoom] 4 channels %dx%d -> %dx%d: %u bytes differ\n", j.sw, j.sh, j.dw, j.dh, bad); } free(ref); }
}
void zoom4_report(void) { if (n4 || n4_game) { fprintf(stderr, "[zoom] resizes as one pass over whole pixels: %u (%.1f ms), one channel at a time: %u", n4, us4 / 1000.0, n4_game);
  fprintf(stderr, " (%u in float)", n4f); if (chk) fprintf(stderr, "; checked against the game: %u differ, largest byte difference %u", n4_bad, n4_maxd); fprintf(stderr, "\n"); } }

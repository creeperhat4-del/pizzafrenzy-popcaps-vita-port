// hooks.c: native versions of the hottest loops of the translated games. Each takes the guest's registers at the start of the loop and leaves
// them as the loop does. It reports the memory it wrote (wr) and the registers the code after the loop does not read (dead), for the check mode.
#include "pop.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif
int pop_native = 1; static struct { u32 a, n; int dead; u32 a2, n2, mm; } wr; // dead: bits eax 1, ecx 2, edx 4, ebx 8, esi 16, edi 32; mm: MMX registers live after (bit k = mm k), compared too
#define PX(a) ((u32_ *)(G + (a)))
// d + (s - d) * (alpha of s * al / 16) / 4096 in each of the 4 bytes, as the games' MMX code
static inline u32 blend1(u32 s, u32 d, u32 al) {
  s32 a = (s32)((s >> 24) * al) >> 4; if (a == 0xfe0) return s; if (!a) return d; u32 r = 0;
  for (int k = 0; k < 32; k += 8) { s32 q = (s32)(d >> k & 255), v = q + ((s16)(((s32)(s >> k & 255) - q) * 16) * (s16)a >> 16); r |= (u32)(v < 0 ? 0 : v > 255 ? 255 : v) << k; } return r;
}
static void blend_c(u32_ *d, const u32_ *s, u32 n, u32 al) { for (; n--; s++, d++) { if (*s >> 24) *d = blend1(*s, *d, al); } }
static void blend(u32_ *d, const u32_ *s, u32 n, u32 al) {
#ifdef __ARM_NEON
  if (al <= 256) for (; n >= 8; n -= 8, s += 8, d += 8) {
    __builtin_prefetch((const u8 *)s + 128); uint8x8x4_t S = vld4_u8((const u8 *)s); u64 any = vget_lane_u64(vreinterpret_u64_u8(S.val[3]), 0); if (!any) continue; if (any == ~0ull && al == 255) { vst4_u8((u8 *)d, S); continue; }
    __builtin_prefetch((const u8 *)d + 128); uint8x8x4_t D = vld4_u8((const u8 *)d); uint16x8_t a = vshrq_n_u16(vmulq_n_u16(vmovl_u8(S.val[3]), (u16)al), 4); int16x8_t as = vreinterpretq_s16_u16(a); uint8x8_t full = vmovn_u16(vceqq_u16(a, vdupq_n_u16(0xfe0)));
    #define CH(k) { int16x8_t df = vshlq_n_s16(vreinterpretq_s16_u16(vsubl_u8(S.val[k], D.val[k])), 3); D.val[k] = vbsl_u8(full, S.val[k], vqmovun_s16(vaddq_s16(vreinterpretq_s16_u16(vmovl_u8(D.val[k])), vqdmulhq_s16(df, as)))); }
    CH(0) CH(1) CH(2) CH(3) vst4_u8((u8 *)d, D); }
#endif
  blend_c(d, s, n, al);
}
void H_blend_row_a(cpu_t *c) { u32 n = c->esi, al = M32(c->ebx); blend(PX(c->edx), PX(c->ecx), n, al); wr.a = c->edx; wr.n = n * 4; wr.dead = 1 | 16 | 32; c->ecx += 4 * n; c->edx += 4 * n; c->esi = 0; }
void H_blend_row_b(cpu_t *c) { u32 n = M32(c->esi), al = M32(M32(c->ebp + 0x10)); (void)n;
  // (the translated loop does not move edi: one source pixel for the whole row)
  u32 p = *PX(c->edi); u32_ *d = PX(c->ecx); for (u32 k = 0; k < n; k++) d[k] = p >> 24 ? blend1(p, d[k], al) : d[k]; wr.a = c->ecx; wr.n = n * 4; wr.dead = 4 | 8; c->ecx += 4 * n; c->eax = n; }
// the same with the source read in steps (scaled, perhaps mirrored)
void H_blend_scaled(cpu_t *c) {
  static u32 row[4096]; u32 n = M32(M32(c->ebp + 8)), al = M32(M32(c->ebp + 0x14)), dst = M32(c->esp + 0xc), s = c->esi, st = M32(c->esp + 0x3c), w = c->edx; s32 a = (s32)c->ecx, x = (s32)(M32(c->esp + 0x18) << 2); u32 d = dst;
  for (u32 left = n; left;) { u32 m = left > 4096 ? 4096 : left; for (u32 i = 0; i < m; i++) { row[i] = *PX(s); a += (s32)st; while (a >= (s32)w) { a -= (s32)w; s += (u32)x; } } blend(PX(d), (u32_ *)row, m, al); d += 4 * m; left -= m; }
  M32(c->esp + 0xc) = d; c->eax = n; wr.a = dst; wr.n = n * 4; wr.dead = 2 | 4 | 8 | 16 | 32;
}
// one row moved sideways by a part of a pixel: p - p * f / 256 + (pixel before) * f / 256. Left of the picture (esi < 0) and at its right end the pixel stays
void H_wobble_row(cpu_t *c) {
  u32 n = c->eax, f = (u16)c->mm[0], d = c->ebx, s = c->edi; s32 x = (s32)c->esi, last = (s32)c->ecx; u64 cy = M64(c->esp + 0x30); u32_ *D = PX(d); const u32_ *S = PX(s); wr.a = d; wr.n = n * 4; wr.dead = 0; u32 i = 0;
  #define ONE { u32 p = *S, r = 0; u64 q = 0; for (int k = 0; k < 4; k++) { u32 v = p >> (8 * k) & 255, m = (v * f & 0xffff) >> 8, o = v - m + (u32)(cy >> (16 * k) & 0xffff); r |= (o > 255 ? 255 : o) << (8 * k); q |= (u64)m << (16 * k); } cy = q; D[i++] = r; if (x >= 0 && x < last) S++; x++; }
  while (i < n && x < 0) ONE
#ifdef __ARM_NEON
  if (x < last && i < n) { u32 run = (u32)(last - x); if (run > n - i) run = n - i; uint16x4_t prev = vcreate_u16(cy); u32 g = run / 4; if (f <= 256) { for (u32 k = 0; k < g; k++, S += 4, i += 4) { __builtin_prefetch((const u8 *)S + 128); uint8x16_t p = vld1q_u8((const u8 *)S); uint16x8_t l = vmovl_u8(vget_low_u8(p)), h = vmovl_u8(vget_high_u8(p)), ml = vshrq_n_u16(vmulq_n_u16(l, (u16)f), 8), mh = vshrq_n_u16(vmulq_n_u16(h, (u16)f), 8);
      uint16x8_t bl = vcombine_u16(prev, vget_low_u16(ml)), bh = vcombine_u16(vget_high_u16(ml), vget_low_u16(mh)); prev = vget_high_u16(mh); vst1q_u8((u8 *)(D + i), vcombine_u8(vqmovn_u16(vaddq_u16(vsubq_u16(l, ml), bl)), vqmovn_u16(vaddq_u16(vsubq_u16(h, mh), bh)))); } x += (s32)(4 * g); cy = vget_lane_u64(vreinterpret_u64_u16(prev), 0); } }
#endif
  while (i < n) ONE
  /* the registers and stack slots as the original loop leaves them: the code after it adds the row padding to ebx */
  if (n) { M32(c->esp + 0xc) = S[x - 1 >= 0 && x - 1 < last ? -1 : 0]; M32(c->esp + 0x14) = D[n - 1]; c->edx = D[n - 1]; }
  c->ebx = d + 4 * n; c->edi = s + (u32)((const u8 *)S - (const u8 *)PX(s)); c->esi = (u32)x; c->eax = 0; M64(c->esp + 0x30) = cy; c->mm[2] = cy;
}
// Pizza Frenzy's blend: as above with the loop's own copies of the two addresses on the stack
void H_blend_row_c(cpu_t *c) { u32 n = c->edi; s32 al = (s32)M32(c->esi); if (al > 0) blend(PX(c->ebx), PX(c->edx), n, (u32)al); wr.a = c->ebx; wr.n = n * 4; wr.dead = 1 | 2 | 32; c->edx += 4 * n; c->ebx += 4 * n; c->edi = 0; M32(c->esp + 0x24) = c->edx; M32(c->esp + 0x28) = c->ebx; }
// colours added or multiplied, then blended with rounding: (x + (x >> 8)) >> 8 after x + 128, as the games' plain code. t: red, green, blue, alpha
static inline s32 d255(s32 x) { x += 128; return (x + (x >> 8)) >> 8; }
static void tint_c(u32_ *d, const u32_ *s, u32 n, const s32 *t) { for (; n--; s++, d++) { u32 S = *s, D = *d; s32 a = d255((s32)(S >> 24) * t[3]); u32 r = 0; for (int k = 0; k < 3; k++) { s32 q = (s32)(D >> (16 - 8 * k) & 255), v = q + d255(((s32)(S >> (16 - 8 * k) & 255) - q + t[k]) * a); r |= (u32)(v < 0 ? 0 : v > 255 ? 255 : v) << (16 - 8 * k); } s32 q = (s32)(D >> 24); *d = r | (u32)(q - d255(q * a) + a) << 24; } }
static void mul_c(u32_ *d, const u32_ *s, u32 n, const s32 *t) { for (; n--; s++, d++) { u32 S = *s, D = *d; s32 a = d255((s32)(S >> 24) * t[3]); u32 r = 0; for (int k = 0; k < 3; k++) { s32 q = (s32)(D >> (16 - 8 * k) & 255); r |= (u32)(u8)(q + d255((d255((s32)(S >> (16 - 8 * k) & 255) * t[k]) - q) * a)) << (16 - 8 * k); } s32 q = (s32)(D >> 24); *d = r | (u32)(u8)(q - d255(q * a) + a) << 24; } }
#ifdef __ARM_NEON
static inline int16x8_t q255(int16x8_t x, int16x8_t a) { // d255 of the 32-bit products
  int32x4_t l = vaddq_s32(vmull_s16(vget_low_s16(x), vget_low_s16(a)), vdupq_n_s32(128)), h = vaddq_s32(vmull_s16(vget_high_s16(x), vget_high_s16(a)), vdupq_n_s32(128)); return vcombine_s16(vshrn_n_s32(vsraq_n_s32(l, l, 8), 8), vshrn_n_s32(vsraq_n_s32(h, h, 8), 8)); }
static inline uint8x8_t u255(uint8x8_t x, uint8x8_t a) { uint16x8_t p = vmull_u8(x, a); return vraddhn_u16(p, vrshrq_n_u16(p, 8)); } // (the same value for products of two bytes)
#endif
static void tint(u32_ *d, const u32_ *s, u32 n, const s32 *t) {
#ifdef __ARM_NEON
  if (abs(t[0]) < 1000 && abs(t[1]) < 1000 && abs(t[2]) < 1000) for (; n >= 8; n -= 8, s += 8, d += 8) { uint8x8x4_t S = vld4_u8((const u8 *)s); if (!vget_lane_u64(vreinterpret_u64_u8(S.val[3]), 0)) continue; uint8x8_t a = u255(S.val[3], vdup_n_u8((u8)t[3])); uint8x8x4_t D = vld4_u8((const u8 *)d); int16x8_t as = vreinterpretq_s16_u16(vmovl_u8(a));
    for (int k = 0; k < 3; k++) { int16x8_t df = vaddq_s16(vreinterpretq_s16_u16(vsubl_u8(S.val[2 - k], D.val[2 - k])), vdupq_n_s16((s16)t[k])); D.val[2 - k] = vqmovun_s16(vaddq_s16(vreinterpretq_s16_u16(vmovl_u8(D.val[2 - k])), q255(df, as))); } D.val[3] = vadd_u8(vsub_u8(D.val[3], u255(D.val[3], a)), a); vst4_u8((u8 *)d, D); }
#endif
  tint_c(d, s, n, t);
}
static void mul(u32_ *d, const u32_ *s, u32 n, const s32 *t) {
#ifdef __ARM_NEON
  if (!((t[0] | t[1] | t[2]) & ~255)) for (; n >= 8; n -= 8, s += 8, d += 8) { uint8x8x4_t S = vld4_u8((const u8 *)s); if (!vget_lane_u64(vreinterpret_u64_u8(S.val[3]), 0)) continue; uint8x8_t a = u255(S.val[3], vdup_n_u8((u8)t[3])); uint8x8x4_t D = vld4_u8((const u8 *)d); int16x8_t as = vreinterpretq_s16_u16(vmovl_u8(a));
    for (int k = 0; k < 3; k++) { int16x8_t df = vreinterpretq_s16_u16(vsubl_u8(u255(S.val[2 - k], vdup_n_u8((u8)t[k])), D.val[2 - k])); D.val[2 - k] = vadd_u8(D.val[2 - k], vreinterpret_u8_s8(vmovn_s16(q255(df, as)))); } D.val[3] = vadd_u8(vsub_u8(D.val[3], u255(D.val[3], a)), a); vst4_u8((u8 *)d, D); }
#endif
  mul_c(d, s, n, t);
}
static void colour(u32 p, s32 *t) { t[0] = (s32)M32(p); t[1] = (s32)M32(p + 4); t[2] = (s32)M32(p + 8); t[3] = M8(p + 12); }
void H_tint_row(cpu_t *c) { u32 n = M32(c->esp + 0x24); s32 t[4]; colour(c->ebp, t); tint(PX(c->esi), PX(c->edi), n, t); wr.a = c->esi; wr.n = n * 4; wr.dead = 1 | 2 | 4 | 8; c->esi += 4 * n; c->edi += 4 * n; M32(c->esp + 0x24) = 0; c->ebx = M32(c->esp + 0x20); }
void H_mul_row(cpu_t *c) { u32 n = M32(c->esp + 0x24); s32 t[4]; colour(c->ebp, t); mul(PX(c->esi), PX(c->edi), n, t); wr.a = c->esi; wr.n = n * 4; wr.dead = 1 | 2 | 4 | 8; c->esi += 4 * n; c->edi += 4 * n; M32(c->esp + 0x24) = 0; }
void H_tint_scaled(cpu_t *c) {
  static u32 row[4096]; s32 t[4]; colour(M32(c->esp + 0x60), t); u32 n = M32(M32(c->esp + 0x54)), s = c->edi, d = c->esi; s32 a = 0, st = (s32)M32(c->esp + 0x40), w = (s32)M32(c->esp + 0x44); u32 x = M32(c->esp + 0x18) << 2; wr.a = d; wr.n = n * 4; wr.dead = 1 | 4 | 8 | 32; c->esi += 4 * n; c->ecx = n; c->ebp = 0;
  for (u32 left = n; left;) { u32 m = left > 4096 ? 4096 : left; for (u32 i = 0; i < m; i++) { row[i] = *PX(s); a += st; while (a >= w) { a -= w; s += x; } } tint(PX(d), (u32_ *)row, m, t); d += 4 * m; left -= m; } c->ebp = (u32)a; M32(c->esp + 0x10) = n;
}
// one row of a picture placed between the pixels: each source pixel is shared out to 4 places with the weights w (below left, below, right, the rest);
// line = what the row above left for this one, and then what this row leaves for the next
static u32 sub_c(u32 *o, u32_ *line, const u32_ *s, u32 n, const u32 *w, u32 *m1p, u64 *m3p) { // returns nothing left over: *m1p and *m3p carry on
  u32 m1 = *m1p; u64 m3 = *m3p; for (u32 i = 0; i < n; i++) { u32 p = s[i], L = line[i], a = 0, b = 0, r = 0; u64 t = 0; for (int k = 0; k < 4; k++) { u32 v = p >> (8 * k) & 255, x = (v * w[0] & 0xffff) >> 8, y = (v * w[1] & 0xffff) >> 8, z = (v * w[2] & 0xffff) >> 8, q = v > x ? v - x : 0; q = q > y ? q - y : 0; q = q > z ? q - z : 0; q += (L >> (8 * k) & 255) + (u32)(m3 >> (16 * k) & 0xffff); r |= (q > 255 ? 255 : q) << (8 * k); a |= x << (8 * k); b |= y << (8 * k); t |= (u64)z << (16 * k); } o[i] = r; line[i] = m1 + b; m1 = a; m3 = t; } *m1p = m1; *m3p = m3; return 0; }
static void sub(u32 *o, u32_ *line, const u32_ *s, u32 n, const u32 *w, u32 *m1p, u64 *m3p) {
#ifdef __ARM_NEON
  if (w[0] < 256 && w[1] < 256 && w[2] < 256 && n >= 4) { uint8x8_t w0 = vdup_n_u8((u8)w[0]), w1 = vdup_n_u8((u8)w[1]), w2 = vdup_n_u8((u8)w[2]); uint32x4_t pm = vdupq_n_u32(*m1p); uint8x16_t pz = vreinterpretq_u8_u32(vdupq_n_u32(0)); { uint8x8_t z8 = vmovn_u16(vcombine_u16(vcreate_u16(*m3p), vcreate_u16(*m3p))); pz = vcombine_u8(z8, z8); }
    for (; n >= 4; n -= 4, s += 4, o += 4, line += 4) { uint8x16_t p = vld1q_u8((const u8 *)s); uint8x8_t l = vget_low_u8(p), h = vget_high_u8(p);
      uint8x16_t x = vcombine_u8(vshrn_n_u16(vmull_u8(l, w0), 8), vshrn_n_u16(vmull_u8(h, w0), 8)), y = vcombine_u8(vshrn_n_u16(vmull_u8(l, w1), 8), vshrn_n_u16(vmull_u8(h, w1), 8)), z = vcombine_u8(vshrn_n_u16(vmull_u8(l, w2), 8), vshrn_n_u16(vmull_u8(h, w2), 8));
      uint8x16_t q = vqsubq_u8(vqsubq_u8(vqsubq_u8(p, x), y), z); q = vqaddq_u8(vqaddq_u8(q, vld1q_u8((const u8 *)line)), vextq_u8(pz, z, 12)); vst1q_u8((u8 *)o, q); vst1q_u32((u32 *)line, vaddq_u32(vextq_u32(pm, vreinterpretq_u32_u8(x), 3), vreinterpretq_u32_u8(y))); pm = vreinterpretq_u32_u8(x); pz = z; }
    *m1p = vgetq_lane_u32(pm, 3); *m3p = vget_lane_u64(vreinterpret_u64_u16(vget_high_u16(vmovl_u8(vget_high_u8(pz)))), 0); }
#endif
  sub_c(o, line, s, n, w, m1p, m3p);
}
void H_subpixel_row(cpu_t *c) {
  static u32 row[1024]; u32 n = M32(c->esp + 0x18), ln = c->ecx, s = M32(c->esp + 0x1c), d = M32(c->esp + 0xc), w[3] = {M16(c->esp + 0xfd8), M16(c->esp + 0xfe8), M16(c->esp + 0xfe0)}, m1 = M32(ln); if (n > 1000) n = 1000; M32(ln) = c->edx;
  sub(row, PX(ln), PX(s), n, w, &m1, &c->mm[6]); u32 e = ln + 4 * n; c->edx = M32(e); c->esi = M32(e + 4); M32(e) = m1; c->ecx = e; M32(c->esp + 0x18) = 0; M32(c->esp + 0x1c) = s + 4 * n; M32(c->esp + 0xc) = c->edi = d + 4 * n;
  s32 al = (s32)M32(c->ebx); if (al > 0) blend(PX(d), (u32_ *)row, n, (u32)al); wr.a = d; wr.n = n * 4; wr.dead = 1; wr.a2 = ln; wr.n2 = 4 * n + 4;
}
// Feeding Frenzy 2's water wobble, one row: p - p * f / 256 + (pixel before) * f / 256 with saturation, as its MMX loop (f below 256).
// cy: the previous pixel's p * f / 256 in four 16-bit parts. Also counts the pixels in the program's statistic at ecx + 0x15c.
static u64 wob2_c(u32_ *D, const u32_ *S, u32 n, u32 f, u64 cy) { for (u32 i = 0; i < n; i++) { u32 p = S[i], r = 0; u64 q = 0; for (int k = 0; k < 4; k++) { u32 v = p >> (8 * k) & 255, m = (v * f & 0xffff) >> 8, o = v - m + (u32)(cy >> (16 * k) & 0xffff); r |= (o > 255 ? 255 : o) << (8 * k); q |= (u64)m << (16 * k); } cy = q; D[i] = r; } return cy; }
static u64 wob2(u32_ *D, const u32_ *S, u32 n, u32 f, u64 cy) {
#ifdef __ARM_NEON
  if (f <= 256 && n >= 4) { uint16x4_t prev = vcreate_u16(cy); u32 g = n / 4; for (u32 k = 0; k < g; k++, S += 4, D += 4) { __builtin_prefetch((const u8 *)S + 128); uint8x16_t p = vld1q_u8((const u8 *)S); uint16x8_t l = vmovl_u8(vget_low_u8(p)), h = vmovl_u8(vget_high_u8(p)), ml = vshrq_n_u16(vmulq_n_u16(l, (u16)f), 8), mh = vshrq_n_u16(vmulq_n_u16(h, (u16)f), 8);
      uint16x8_t bl = vcombine_u16(prev, vget_low_u16(ml)), bh = vcombine_u16(vget_high_u16(ml), vget_low_u16(mh)); prev = vget_high_u16(mh); vst1q_u8((u8 *)D, vcombine_u8(vqmovn_u16(vaddq_u16(vsubq_u16(l, ml), bl)), vqmovn_u16(vaddq_u16(vsubq_u16(h, mh), bh)))); }
    n -= 4 * g; cy = vget_lane_u64(vreinterpret_u64_u16(prev), 0); }
#endif
  return wob2_c(D, S, n, f, cy);
}
void H_wobble2_row(cpu_t *c) { u32 n = c->edx, s = c->eax, d = c->esi, f = (u16)c->mm[7], last = PX(s)[n - 1]; u64 cy = wob2(PX(d), PX(s), n, f, c->mm[6]); u32 res = PX(d)[n - 1];
  c->mm[6] = c->mm[1] = cy; c->mm[4] = res; c->ebx = res; M32(c->esp + 0x20) = last; M32(c->esp + 0x14) = res; M32(c->ecx + 0x15c) += n; c->eax += 4 * n; c->esi += 4 * n; c->edx = 0; wr.a = d; wr.n = 4 * n; wr.dead = 1 | 4 | 8; }
// Feeding Frenzy 2's drawing of a picture with premultiplied alpha, two pixels at a time: a pair with both alphas 0 is left alone, a pair with both 255
// is copied, other pairs get d = s + d * (255 - alpha) / 255 (rounded as d255, saturated). n pairs; op / bl count the pixels copied / blended.
static u32 over1(u32 s, u32 d) { u32 ia = 255 - (s >> 24), r = 0; for (int k = 0; k < 32; k += 8) { u32 v = (u32)d255((s32)((d >> k & 255) * ia)) + (s >> k & 255); r |= (v > 255 ? 255 : v) << k; } return r; }
static void over2_c(u32_ *d, const u32_ *s, u32 n, u32 *op, u32 *bl) { for (; n--; s += 2, d += 2) { u32 a0 = s[0] >> 24, a1 = s[1] >> 24; if (!a0 && !a1) continue; if (a0 == 255 && a1 == 255) { d[0] = s[0]; d[1] = s[1]; *op += 2; continue; } d[0] = over1(s[0], d[0]); d[1] = over1(s[1], d[1]); *bl += 2; } }
static void over2(u32_ *d, const u32_ *s, u32 n, u32 *op, u32 *bl) {
#ifdef __ARM_NEON
  for (; n >= 4; n -= 4, s += 8, d += 8) { __builtin_prefetch((const u8 *)s + 128); uint8x8x4_t S = vld4_u8((const u8 *)s); u64 al = vget_lane_u64(vreinterpret_u64_u8(S.val[3]), 0); if (!al) continue; if (al == ~0ull) { vst4_u8((u8 *)d, S); *op += 8; continue; }
    uint8x8_t z = vceq_u8(S.val[3], vdup_n_u8(0)), o = vceq_u8(S.val[3], vdup_n_u8(255)), pz = vand_u8(z, vrev16_u8(z)), po = vand_u8(o, vrev16_u8(o)); u32 nz = (u32)__builtin_popcountll(vget_lane_u64(vreinterpret_u64_u8(pz), 0)) / 8, no = (u32)__builtin_popcountll(vget_lane_u64(vreinterpret_u64_u8(po), 0)) / 8;
    *op += no; *bl += 8 - no - nz; uint8x8x4_t D = vld4_u8((const u8 *)d), R; uint8x8_t ia = vmvn_u8(S.val[3]); for (int k = 0; k < 4; k++) R.val[k] = vbsl_u8(pz, D.val[k], vqadd_u8(u255(D.val[k], ia), S.val[k])); vst4_u8((u8 *)d, R); }
#endif
  over2_c(d, s, n, op, bl);
}
// the same drawn mirrored (F_00444ec0's other branch): pairs read backwards from A, each pair's two pixels swapped
void H_over_pairs_m(cpu_t *c) { static u32 row[4096]; u32 A = c->ecx, B = c->esi; s32 n = (s32)M32(c->ebp - 0x24); u32 m = n > 0 ? (u32)n : n ? 1 : 0, op = 0, bl = 0; M32(c->esp - 4) = c->ebx; M32(c->esp - 8) = c->ecx;
  for (u32 done = 0; done < m;) { u32 k = m - done > 2048 ? 2048 : m - done; for (u32 j = 0; j < k; j++) { u32 q = A - 8 * (done + j); row[2 * j] = M32(q + 4); row[2 * j + 1] = M32(q); } over2(PX(B + 8 * done), (u32_ *)row, k, &op, &bl); done += k; }
  if (m) { M32(c->ebp - 4) += op; M32(c->ebp - 8) += bl; c->mm[0] = 0; c->mm[7] = 0x000000ff000000ffull; u32 q = A - 8 * (m - 1); c->eax = (M32(q) >> 24) | (M32(q + 4) >> 24) << 16; }
  c->esi = A - 8 * m; c->edi = B + 8 * m; wr.a = B; wr.n = 8 * m; wr.dead = 1 | 16 | 32; }
void H_over_pairs(cpu_t *c) { u32 A = c->ecx, B = c->esi; s32 n = (s32)M32(c->ebp - 0x1c); u32 m = n > 0 ? (u32)n : n ? 1 : 0, op = 0, bl = 0; M32(c->esp - 4) = c->ebx; M32(c->esp - 8) = c->ecx;
  if (m) { over2(PX(B), PX(A), m, &op, &bl); M32(c->ebp - 4) += op; M32(c->ebp - 8) += bl; c->mm[0] = 0; c->mm[7] = 0x000000ff000000ffull; const u32_ *q = PX(A + 8 * (m - 1)); c->eax = (q[0] >> 24) | (q[1] >> 24) << 16; }
  c->esi = A + 8 * m; c->edi = B + 8 * m; wr.a = B; wr.n = 8 * m; wr.dead = 1 | 16 | 32; }
// Feeding Frenzy 2's picture drawn moved by a part of a pixel (fx, fy), one row: each source pixel gives parts to the pixel itself, to its right
// (carried in mm6), below (added into the line buffer for the next row) and below right; the sum is drawn with premultiplied alpha.
// A source pixel with alpha 0, when the line buffer's pixel has alpha 0 too, is skipped (its pixel is not drawn, as in the program).
static inline u32 pk(u64 w) { u32 r = 0; for (int k = 0; k < 4; k++) { u32 v = (u32)(w >> (16 * k) & 0xffff); r |= (v > 255 ? 255 : v) << (8 * k); } return r; }
void H_subpix2_row(cpu_t *c) {
  u32 m = M32(c->ebp - 0x24), w1 = M16(c->ebp - 0x18), w3 = M16(c->ebp - 0x10), w4 = M16(c->ebp - 0x8), src = c->edx, ln = c->ecx - 8, dst = M32(c->ebp - 0x1c), app = M32(0x5ab9e4); s32 st = (s32)M32(c->ebp - 0x2c) * 4;
  u32 E = c->edi, nx = c->esi; u64 r6 = c->mm[6]; u32 n15c = 0, n160 = 0, out = M32(c->ebp - 0x20), any = 0; u32_ *L = PX(ln), *D = PX(dst);
  for (u32 i = 0; i < m; i++, src += (u32)st) { u32 S = M32(src), nn = L[i + 2];
    if (!(S >> 24) && !(E >> 24)) { L[i + 1] = 0; r6 = 0; E = nx; nx = nn; continue; }
    u64 q1 = 0, q3 = 0, q4 = 0, o = 0; for (int k = 0; k < 4; k++) { u32 v = S >> (8 * k) & 255, a = v * w1 >> 8, b = v * w3 >> 8, d = v * w4 >> 8; s32 x = (s32)v - (s32)a; if (x < 0) x = 0; x -= (s32)b; if (x < 0) x = 0; x -= (s32)d; if (x < 0) x = 0;
      u32 y = (E >> (8 * k) & 255) + (u32)x; if (y > 0xffff) y = 0xffff; y += (u32)(r6 >> (16 * k) & 0xffff); if (y > 0xffff) y = 0xffff; q1 |= (u64)a << (16 * k); q3 |= (u64)b << (16 * k); q4 |= (u64)d << (16 * k); o |= (u64)y << (16 * k); }
    L[i] += pk(q3); L[i + 1] = pk(q1); r6 = q4; out = pk(o); any = 1; u32 al = out >> 24;
    if (al == 255) { D[i] = out; n15c++; } else if (al) { D[i] = over1(out, D[i]); n160++; }
    E = nx; nx = nn; }
  M32(app + 0x15c) += n15c; M32(app + 0x160) += n160; if (any) { M32(c->ebp - 0x20) = out; M32(c->ebp - 0x38) = c->ebp - 0x20; } M32(c->ebp - 0x28) = E; M32(c->ebp - 0x24) = 0; M32(c->ebp - 0x1c) = dst + 4 * m;
  c->mm[6] = r6; c->edi = E; c->esi = nx; c->edx = src; c->ecx = ln + 8 + 4 * m; c->ebx = (u32)(st / 4); c->eax = (u32)st; wr.a = dst; wr.n = 4 * m; wr.a2 = ln; wr.n2 = 4 * m + 8; wr.dead = 0; }
// Feeding Frenzy 2's additive drawing, one row: where the source pixel's alpha is not 0, d = d + s * k / 256 in each byte (k = 0x101: d + s), saturated.
// The source may go backwards (st = -4, mirrored). Returns how many pixels were drawn (the program counts them).
static u32 addk_c(u32_ *d, u32 s, s32 st, u32 n, u32 k) { u32 c = 0; for (u32 i = 0; i < n; i++, s += (u32)st) { u32 S = M32(s); if (!(S >> 24)) continue; c++; u32 D = d[i], r = 0; for (int b = 0; b < 32; b += 8) { u32 v = S >> b & 255, t = k == 0x101 ? v : (v * k & 0xffff) >> 8, x = (D >> b & 255) + t; r |= (x > 255 ? 255 : x) << b; } d[i] = r; } return c; }
static u32 addk(u32_ *d, u32 s, s32 st, u32 n, u32 k) { u32 c = 0;
#ifdef __ARM_NEON
  if (st == 4) { uint32x4_t cn = vdupq_n_u32(0); for (; n >= 4; n -= 4, s += 16, d += 4) { __builtin_prefetch(G + s + 128); uint8x16_t S = vld1q_u8(G + s); uint32x4_t m = vtstq_u32(vreinterpretq_u32_u8(S), vdupq_n_u32(0xff000000u)); if (!vgetq_lane_u64(vreinterpretq_u64_u32(m), 0) && !vgetq_lane_u64(vreinterpretq_u64_u32(m), 1)) continue;
      uint8x16_t t = S; if (k != 0x101) t = vcombine_u8(vmovn_u16(vshrq_n_u16(vmulq_n_u16(vmovl_u8(vget_low_u8(S)), (u16)k), 8)), vmovn_u16(vshrq_n_u16(vmulq_n_u16(vmovl_u8(vget_high_u8(S)), (u16)k), 8)));
      uint8x16_t D = vld1q_u8((const u8 *)d); vst1q_u8((u8 *)d, vbslq_u8(vreinterpretq_u8_u32(m), vqaddq_u8(D, t), D)); cn = vsubq_u32(cn, m); }
    c = vgetq_lane_u32(cn, 0) + vgetq_lane_u32(cn, 1) + vgetq_lane_u32(cn, 2) + vgetq_lane_u32(cn, 3); }
#endif
  return c + addk_c(d, s, st, n, k);
}
void H_add_row(cpu_t *c) { u32 n = c->esi, s = c->ecx, d = M32(c->ebp + 8), k = M32(c->ebx); s32 st = (s32)c->edi; u32 cnt = addk(PX(d), s, st, n, k);
  if (cnt) { u32 i = n; while (i && !(M32(s + (u32)st * (i - 1)) >> 24)) i--; c->eax = s + (u32)st * (i - 1); c->edx = d + 4 * (i - 1); M32(c->ebp - 0x14) = k; M32(M32(0x5ab9e4) + 0x16c) += cnt; c->mm[5] = 0; }
  c->ecx = s + (u32)st * n; M32(c->ebp + 0xc) = c->ecx; M32(c->ebp + 8) = d + 4 * n; c->esi = 0; wr.a = d; wr.n = 4 * n; wr.dead = 1 | 4; }
// Feeding Frenzy 2: picture pixel W coloured by C and a level (t = d255(C * W) * level / 256 in each byte), drawn with premultiplied alpha
static inline u32 tov1(u32 W, u32 C, u32 lev, u32 D) { u32 T[4], r = 0; for (int k = 0; k < 4; k++) T[k] = ((u32)d255((s32)((C >> 8 * k & 255) * (W >> 8 * k & 255))) * lev & 0xffff) >> 8;
  u32 ia = 255 ^ T[3]; for (int k = 0; k < 4; k++) { u32 v = (u32)d255((s32)((D >> 8 * k & 255) * ia)) + T[k]; r |= (v > 255 ? 255 : v) << 8 * k; } return r; }
// F_00444610's row: source with step st (mirrored: -4), pixels with alpha 0 skipped; counts the drawn pixels at app + 0x164
void H_tintover_row(cpu_t *c) { u32 n = c->edx, s = c->ecx, d = M32(c->esp + 0x34), C = 0, lev = 0, cnt = 0, last = 0; s32 st = (s32)c->esi; u32_ *D = PX(d);
  for (u32 i = 0; i < n; i++, s += (u32)st) { u32 W = M32(s); if (!(W >> 24)) continue; if (!cnt) { C = M32(c->edi); lev = M32(c->edi + 4); } D[i] = tov1(W, C, lev, D[i]); cnt++; last = d + 4 * i; }
  if (cnt) { M32(c->ebp + 0x164) += cnt; c->eax = last; M32(c->esp + 0x20) = lev; M32(c->esp + 0x24) = c->edi; c->mm[5] = 0; }
  c->ecx = s; M32(c->esp + 0x10) = s; M32(c->esp + 0x34) = d + 4 * n; c->edx = 0; wr.a = d; wr.n = 4 * n; wr.dead = 1 | 2 | 4; }
// F_00476cc0's row: the water wobble of H_wobble2_row first, then as above (pixels whose wobbled alpha is 0 are skipped); counts at edi + 0x164
void H_wobtint_row(cpu_t *c) { u32 n = c->edx, s = c->ecx, d = M32(c->esp + 0x10), C = 0, lev = 0, f = (u16)c->mm[7], cnt = 0, last = 0, W = 0, S = 0; u64 cy = c->mm[6]; u32_ *D = PX(d);
  for (u32 i = 0; i < n; i++, s += 4) { S = M32(s); W = 0; u64 q = 0; for (int k = 0; k < 4; k++) { u32 v = S >> (8 * k) & 255, m = (v * f & 0xffff) >> 8, o = v - m + (u32)(cy >> (16 * k) & 0xffff); W |= (o > 255 ? 255 : o) << (8 * k); q |= (u64)m << (16 * k); } cy = q;
    if (!(W >> 24)) continue; if (!cnt) { C = M32(c->esi); lev = M32(c->esi + 4); } D[i] = tov1(W, C, lev, D[i]); cnt++; last = d + 4 * i; }
  if (cnt) { M32(c->edi + 0x164) += cnt; M32(c->esp + 0x38) = lev; M32(c->esp + 0x34) = c->esi; }
  c->eax = cnt && last == d + 4 * (n - 1) ? last : S; M32(c->esp + 0x20) = S; M32(c->esp + 0xc) = W; c->mm[6] = cy; c->ecx = s; M32(c->esp + 0x10) = d + 4 * n; c->edx = 0; wr.a = d; wr.n = 4 * n; wr.dead = 1 | 2 | 4; }
// (a loop that calls an empty constructor 1000 times for every picture drawn)
void H_nothing(cpu_t *c) { wr.a = c->ebx; wr.n = 0; wr.dead = 1 | 2 | 4 | 16 | 32; c->edi = 0; }
// the runtime's float to 64-bit integer (cuts towards zero), result in edx:eax
void H_ftol2(cpu_t *c) { double v = ST(0); FPOP; s64 r = v > -9.2e18 && v < 9.2e18 ? (s64)v : (s64)0x8000000000000000ll; c->eax = (u32)r; c->edx = (u32)(r >> 32); c->esp += 4; }
// Feeding Frenzy 2 44dc33..44dd57: one row of F_0044da80 (a picture moved by a part of a pixel both ways, tinted): each source pixel loses
// three parts (factors at [ebp-0x18], [ebp-0x10], [ebp-8]); the part for the row below is added to the line buffer (ecx-8), the part to the right of
// the pixel below replaces (ecx-4), the part to the right is carried (mm6); the rest plus the line buffer's pixel (ebx) plus the carry is drawn
// over the destination ([ebp-0x20]) with the alpha at [[ebp-0x40]]; counters at edx+0x15c/0x160/0x16c.
static inline u32 ff2_over(u32 d, u32 s, u32 al, u64 X, u64 K);
void H_tint4_row(cpu_t *c) {
  u32 n = M32(c->ebp - 0x28), src = c->esi, ln = c->ecx, B = c->ebx, E = c->edi, st = c->edx, dst = M32(c->ebp - 0x20), step = M32(c->ebp - 0x38) * 4, ap = M32(c->ebp - 0x40);
  u64 F1 = M64(c->ebp - 0x18), F2 = M64(c->ebp - 0x10), F3 = M64(c->ebp - 8), X = M64(0x5aa970u), K = M64(0x5aa968u), cw = c->mm[6];
  wr.a = dst; wr.n = 4 * n; wr.a2 = ln - 8; wr.n2 = 4 * n + 8; wr.dead = 1 | 2 | 16 | 32; wr.mm = 1 << 6;
  for (u32 i = 0; i < n; i++, dst += 4, src += step, ln += 4) {
    u32 p = M32(src);
    if (!(p >> 24) && !(B >> 24)) { B = E; E = M32(ln); cw = 0; M32(ln - 4) = 0; M32(c->ebp - 0x24) = B; continue; }
    u32 m1 = 0, m2 = 0, out = 0; u64 m4 = 0;
    for (int k = 0; k < 4; k++) { u32 pk = p >> 8 * k & 255, a1 = (pk * (u32)(F1 >> 16 * k & 0xffff) & 0xffff) >> 8, a2 = (pk * (u32)(F2 >> 16 * k & 0xffff) & 0xffff) >> 8, a4 = (pk * (u32)(F3 >> 16 * k & 0xffff) & 0xffff) >> 8;
      s32 r = (s32)pk - (s32)a1; if (r < 0) r = 0; r -= (s32)a2; if (r < 0) r = 0; r -= (s32)a4; if (r < 0) r = 0;
      u32 s = (B >> 8 * k & 255) + (u32)r; if (s > 0xffff) s = 0xffff; s += (u32)(cw >> 16 * k & 0xffff); if (s > 0xffff) s = 0xffff;
      m1 |= (a1 > 255 ? 255 : a1) << 8 * k; m2 |= (a2 > 255 ? 255 : a2) << 8 * k; m4 |= (u64)a4 << 16 * k; out |= (s > 255 ? 255 : s) << 8 * k; }
    M32(ln - 8) += m2; M32(ln - 4) = m1; u32 al = M32(ap); M32(st + 0x16c) += 1; cw = m4; M32(c->ebp - 0x1c) = out; M32(c->ebp - 0x2c) = al;
    B = E; E = M32(ln); M32(c->ebp - 0x24) = B; u32 a = out >> 24;
    if (a == 0xff && M32(ap) == 0x101) { M32(dst) = out; M32(st + 0x15c) += 1; }
    else if (a && (s32)M32(ap) > 0) { M32(st + 0x160) += 1; M32(dst) = ff2_over(M32(dst), out, al, X, K); } }
  M32(c->ebp - 0x20) = dst; M32(c->ebp - 0x28) = 0; c->esi = src; c->ecx = ln; c->ebx = B; c->edi = E; c->mm[6] = cw;
}
// ---- whole functions (hooks/<game>.txt "addr func H_name"; checked against the translated one with POP_NATIVE=2, native_check.c)
// Pizza Frenzy 47b130 (stdcall, 6 arguments): r, g, b bytes -> *h (degrees, -1 when grey and black), *s, *v; floats as the x87 code (double, rounded where it stores)
void H_rgb2hsv(cpu_t *c) {
  NC_VOID(); u32 sp = c->esp; double K = MF(0x503110u); u32 pH = M32(sp + 16), pS = M32(sp + 20), pV = M32(sp + 24); c->esp = sp + 0x1c;
  float R = (float)((double)M8(sp + 4) * K), Gr = (float)((double)M8(sp + 8) * K), B = (float)((double)M8(sp + 12) * K);
  float mn = Gr < R ? Gr : R; if (B < mn) mn = B; float mx = R < Gr ? Gr : R; if (mx < B) mx = B;
  MF(pV) = mx; float d = (float)((double)mx - (double)mn); double zero = MF(0x506714u);
  if (mx == zero) { M32(pS) = 0; M32(pH) = 0xbf800000u; return; }
  MF(pS) = (float)((double)d / (double)mx);
  if (d == zero) { M32(pH) = 0; return; }
  double h = mx == R ? ((double)Gr - (double)B) / (double)d : mx == Gr ? ((double)B - (double)R) / (double)d + MF(0x500670u) : ((double)R - (double)Gr) / (double)d + MF(0x5002ccu);
  MF(pH) = (float)h; double h2 = (double)MF(pH) * MF(0x4fa544u); MF(pH) = (float)h2; if (h2 < zero) MF(pH) = (float)(h2 + MF(0x50310cu));
}
// Feeding Frenzy 2 49c800 (cdecl; eax = destination image, esi -> alpha, [esp+4] = source image, [esp+8] = wobble table): the source drawn over
// the destination, each row moved right by the table's whole pixels (those repeat the row's first pixel) and its fraction (/256, carried
// pixel to pixel), blended with the alpha; the renderer's counters at [5ab9e4]+0x15c/0x160/0x16c count copied/blended/all pixels.
// An index outside the table makes the original throw: then the translated one runs.
extern void T_0049c800(cpu_t *c) __attribute__((weak));
static inline u32 ff2_over(u32 d, u32 s, u32 al, u64 X, u64 K) { // MMX: s' = s * al >> 8; d' = (t + (t >> 8)) >> 8 with t = d * (s'.a ^ X) + K; out = d' + s' saturated
  u32 sp[4], r = 0; for (int k = 0; k < 4; k++) sp[k] = ((s >> 8 * k & 255) * (al & 0xffff) & 0xffff) >> 8;
  for (int k = 0; k < 4; k++) { u32 m = (sp[3] ^ (u32)(X >> 16 * k)) & 0xffff, t = ((d >> 8 * k & 255) * m + (u32)(K >> 16 * k)) & 0xffff, v = ((t + (t >> 8)) & 0xffff) >> 8;
    u32 lo = (v & 255) + (sp[k] & 255); if (lo > 255) lo = 255; u32 hi = (v >> 8) + (sp[k] >> 8); if (hi > 255) hi = 255; u32 w = hi << 8 | lo; r |= (w > 255 ? 255 : w) << 8 * k; }
  return r; }
void H_ff2_wobble_draw(cpu_t *c) {
  u32 D = c->eax, S = M32(c->esp + 4), Q = M32(c->esp + 8), A = c->esi; s32 W = (s32)M32(S) < (s32)M32(D) ? (s32)M32(S) : (s32)M32(D), H = (s32)M32(S + 4) < (s32)M32(D + 4) ? (s32)M32(S + 4) : (s32)M32(D + 4);
  if (H <= 0) { c->ecx = M32(S + 4); c->edx = S; c->esp += 4; return; }
  u32 mod = M32(Q + 0x10), tb = M32(Q + 0x28); if (!mod || !tb) { T_0049c800(c); return; }
  u32 n_t = (u32)((s32)(M32(Q + 0x2c) - tb) >> 2);
  for (s32 y = 0; y < H; y++) if ((M32(Q + 0x20) + (u32)y + M32(S + 0xc)) % mod >= n_t) { T_0049c800(c); return; }
  u32 st = M32(0x5ab9e4u); u64 X = M64(0x5aa970u), K = M64(0x5aa968u); u32 dst = M32(D + 0x14), skip = (M32(D + 0x10) - (u32)W) * 4, src = 0;
  for (s32 y = 0; y < H; y++) {
    u32 v = M32(tb + (M32(Q + 0x20) + (u32)y + M32(S + 0xc)) % mod * 4), fr = v & 255; s32 n = (s32)v >> 8; src = M32(S + 0x14) + M32(S + 0x10) * (u32)y * 4; u32 first = M32(src);
    s32 i = 0;
    for (; i < n; i++) { if (i >= W) break; u32 al = M32(A); M32(st + 0x16c) += 1; u32 a = M8(src + 3);
      if (a == 0xff && M32(A) == 0x101) { M32(dst) = M32(src); M32(st + 0x15c) += 1; } else if (a && (s32)M32(A) > 0) { M32(st + 0x160) += 1; M32(dst) = ff2_over(M32(dst), M32(src), al, X, K); }
      dst += 4; }
    s32 cnt = W - n; if (cnt > 0) {
      u32 cy[4]; for (int k = 0; k < 4; k++) cy[k] = ((first >> 8 * k & 255) * fr & 0xffff) >> 8;
      for (s32 j = 0; j < cnt; j++, src += 4, dst += 4) { u32 p = M32(src), q = 0;
        for (int k = 0; k < 4; k++) { u32 b = p >> 8 * k & 255, m = (b * fr & 0xffff) >> 8, o = b > m ? b - m : 0; o += cy[k]; if (o > 0xffff) o = 0xffff; cy[k] = m; q |= (o > 255 ? 255 : o) << 8 * k; }
        u32 al = M32(A); M32(st + 0x16c) += 1; u32 a = q >> 24;
        if (a == 0xff && al == 0x101) { M32(dst) = q; M32(st + 0x15c) += 1; } else if (a && (s32)al > 0) { M32(st + 0x160) += 1; M32(dst) = ff2_over(M32(dst), q, al, X, K); } } }
    dst += skip; }
  c->eax = (u32)H; c->ecx = st; c->edx = src; c->esp += 4;
}
// ---- check mode
__attribute__((weak)) u32 nc_live = 7, nc_mm = 0xff; /* (the PC has the real ones: native_check.c) */
__attribute__((weak)) void nc_check(cpu_t *c, pop_fn nat, pop_fn tr, const char *name) { (void)tr; (void)name; nat(c); } /* (the PC has the real one: native_check.c) */
static u8 *before, *mine, mine2[5000]; static u32 cap; static cpu_t mc; static const char *hn; static u32 nchk, nbad;
__attribute__((weak)) int nc_range_begin(cpu_t *c, pop_fn h, cpu_t *mc, const char *name) { (void)c; (void)h; (void)mc; (void)name; return 0; }
__attribute__((weak)) void nc_range_end(cpu_t *c, cpu_t *mc, u32 cmp, u32 mm) { (void)c; (void)mc; (void)cmp; (void)mm; }
static int full_; // range hooks with spread-out writes ("H_zoom*"): checked page by page in native_check.c
void hook_begin(cpu_t *c, pop_fn h, const char *name) {
  if (!strncmp(name, "H_zoom", 6)) { hn = 0; wr.n2 = 0; wr.mm = 0; full_ = nc_range_begin(c, h, &mc, name); return; }
  hn = name; static u8 *stk; if (!stk) stk = malloc(8192); memcpy(stk, G + c->esp, 5120); wr.n2 = 0; wr.mm = 0; mc = *c; u32 room = 64 << 10; if (cap < room) { cap = room; before = realloc(before, cap); mine = realloc(mine, cap); }
  extern u32 hook_dst(cpu_t *, const char *); u32 d = hook_dst(c, name); if (d < 0x10000 || d > 0xE0000000u) { hn = 0; return; } memcpy(before, G + d, 16384); h(&mc); if (wr.a != d || wr.n > 16384) fprintf(stderr, "hook %s: row of %u bytes at %x, expected %x\n", name, wr.n, wr.a, d); memcpy(mine, G + d, wr.n < 16384 ? wr.n : 16384); memcpy(G + d, before, 16384); if (wr.n2) memcpy(mine2, G + wr.a2, wr.n2); memcpy(G + c->esp, stk, 5120);
}
// H_skip: the replaced code is left out (Zuma: 45dd76 skips the "check for updates?" question, which needs the internet; partner.xml sets DontUpdate false)
void H_skip(cpu_t *c) { (void)c; }
u32 hook_dst(cpu_t *c, const char *n) { if (!strcmp(n, "H_tint4_row")) return M32(c->ebp - 0x20); return !strcmp(n, "H_skip") ? 0 : !strcmp(n, "H_blend_row_a") ? c->edx : !strcmp(n, "H_blend_row_b") ? c->ecx : !strcmp(n, "H_blend_scaled") || !strcmp(n, "H_subpixel_row") ? M32(c->esp + 0xc) : !strncmp(n, "H_tint", 6) || !strcmp(n, "H_mul_row") || !strcmp(n, "H_wobble2_row") || !strncmp(n, "H_over_pairs", 12) ? c->esi : !strcmp(n, "H_subpix2_row") ? M32(c->ebp - 0x1c) : !strcmp(n, "H_add_row") ? M32(c->ebp + 8) : !strcmp(n, "H_tintover_row") ? M32(c->esp + 0x34) : !strcmp(n, "H_wobtint_row") ? M32(c->esp + 0x10) : c->ebx; }
void hook_end(cpu_t *c) {
  if (full_) { full_ = 0; u32 cmp = 0; for (int k = 0; k < 8; k++) if (k != 4 && !(wr.dead >> (k < 4 ? k : k == 6 ? 4 : k == 7 ? 5 : 30) & 1)) cmp |= 1u << k; nc_range_end(c, &mc, cmp, wr.mm); return; }
  if (!hn) return; // (rows the check could not copy: a destination without pixels, where nothing is drawn)
  nchk++; int bad = memcmp(mine, G + wr.a, wr.n) != 0 || (wr.n2 && memcmp(mine2, G + wr.a2, wr.n2)); u32 *a = &c->eax, *b = &mc.eax; for (int k = 0; k < 8; k++) if (!(wr.dead >> (k < 4 ? k : k == 6 ? 4 : k == 7 ? 5 : 30) & 1) && k != 4 && a[k] != b[k]) bad |= 2 << k;
  for (int k = 0; k < 8; k++) if (wr.mm >> k & 1 && c->mm[k] != mc.mm[k]) bad |= 0x1000 << k;
  if (bad && nbad++ < 20) { u32 k = 0; while (k < wr.n && mine[k] == M8(wr.a + k)) k++; fprintf(stderr, "hook %s differs (%x) at byte %u of %u\n", hn, bad, k, wr.n); } if (nchk % 100000 == 0) fprintf(stderr, "hooks: %u rows compared, %u different\n", nchk, nbad);
}
// the ARM versions against the plain ones, on made-up rows (at the program's start on the Vita: the log says how many differed)
static void wob_c(u32_ *D, const u32_ *S, u32 n, s32 x, s32 last, u32 f, u64 cy) { u32 i = 0; while (i < n) ONE }
int hooks_selftest(void) {
  static u32 s[520], d0[520], d1[520], d2[520]; u32 r = 1; int bad = 0; cpu_t c; u8 *g = G;
  #define RN (r = r * 1664525 + 1013904223, r >> 8 ^ r << 13)
  for (int t = 0; t < 400; t++) { u32 n = RN % 512, al = t % 3 == 0 ? 255 : RN % 257; for (int i = 0; i < 520; i++) { s[i] = RN; u32 q = RN % 8; if (q < 3) s[i] |= 0xff000000; else if (q < 6) s[i] &= 0xffffff; d0[i] = d1[i] = d2[i] = RN; } blend((u32_ *)d1, (u32_ *)s, n, al); blend_c((u32_ *)d2, (u32_ *)s, n, al); bad += memcmp(d1, d2, sizeof d1) != 0;
    memset(&c, 0, sizeof c); u32 f = RN % 257; s32 x = (s32)(RN % 12) - 6; c.eax = n; c.ecx = n ? n - 1 : 0; c.esi = (u32)x; c.mm[0] = f * 0x0001000100010001ull; static u32 arena[1400]; G = (u8 *)arena; c.edi = 64; c.ebx = 2400; c.esp = 4800; memcpy(G + 64, s, 2080); M64(c.esp + 0x30) = 0x0011002200330044ull; memset(G + 2400, 0, 2080); memset(d2, 0, sizeof d2); H_wobble_row(&c); wob_c((u32_ *)d2, (u32_ *)s, n, x, (s32)c.ecx, f, 0x0011002200330044ull); bad += memcmp(G + 2400, d2, sizeof d2) != 0; G = g;
    { u32 f2 = RN % 256; u64 y1 = 0x00110022003300ffull, y2; memset(d1, 0, sizeof d1); memset(d2, 0, sizeof d2); y2 = wob2((u32_ *)d1, (u32_ *)s, n, f2, y1); y1 = wob2_c((u32_ *)d2, (u32_ *)s, n, f2, y1); bad += memcmp(d1, d2, sizeof d1) != 0 || y1 != y2; }
    { u32 o1 = 0, b1 = 0, o2 = 0, b2 = 0; memcpy(d1, d0, sizeof d1); memcpy(d2, d0, sizeof d2); over2((u32_ *)d1, (u32_ *)s, n / 2, &o1, &b1); over2_c((u32_ *)d2, (u32_ *)s, n / 2, &o2, &b2); bad += memcmp(d1, d2, sizeof d1) != 0 || o1 != o2 || b1 != b2; }
    { static u32 ar[520]; u32 k = t % 4 == 0 ? 0x101 : RN % 300; memcpy(ar, s, sizeof ar); G = (u8 *)ar; memcpy(d1, d0, sizeof d1); memcpy(d2, d0, sizeof d2); u32 c1 = addk((u32_ *)d1, 0, 4, n, k), c2 = addk_c((u32_ *)d2, 0, 4, n, k); G = g; bad += memcmp(d1, d2, sizeof d1) != 0 || c1 != c2; }
    s32 tn[4] = {(s32)(RN % 511) - 255, (s32)(RN % 511) - 255, t & 1 ? 0 : (s32)(RN % 511) - 255, (s32)(RN % 256)}, tm[4] = {(s32)(RN % 256), (s32)(RN % 256), (s32)(RN % 256), (s32)(RN % 256)}; memcpy(d1, d0, sizeof d1); memcpy(d2, d0, sizeof d2); tint((u32_ *)d1, (u32_ *)s, n, tn); tint_c((u32_ *)d2, (u32_ *)s, n, tn); bad += memcmp(d1, d2, sizeof d1) != 0; mul((u32_ *)d1, (u32_ *)s, n, tm); mul_c((u32_ *)d2, (u32_ *)s, n, tm); bad += memcmp(d1, d2, sizeof d1) != 0;
    { static u32 l1[520], l2[520]; u32 fx = RN % 256, fy = RN % 256, ww[3] = {(u32)d255((s32)(fx * fy)), (u32)d255((s32)((255 - fx) * fy)), (u32)d255((s32)((255 - fy) * fx))}, a1 = RN & 0x3f3f3f3f, a2 = a1; u64 z1 = 0x0010002000300040ull, z2 = z1; memcpy(l1, d0, sizeof l1); memcpy(l2, d0, sizeof l2); memset(d1, 0, sizeof d1); memset(d2, 0, sizeof d2); sub(d1, (u32_ *)l1, (u32_ *)s, n, ww, &a1, &z1); sub_c(d2, (u32_ *)l2, (u32_ *)s, n, ww, &a2, &z2); bad += memcmp(d1, d2, sizeof d1) || memcmp(l1, l2, sizeof l1) || a1 != a2 || z1 != z2; } }
  fprintf(stderr, "native loops: %d of 2000 tests differ\n", bad); return bad;
}

// pizza 4c5400 (cdecl: dst image, src image, flags, int *alpha; images are w, h, pitch in pixels, bits): nearest-neighbour stretch of
// src over dst; flags bit 0 flips x, bit 1 flips y. Source alpha 255 with *alpha 255 copies; otherwise the MMX blend
// d + (((s - d) << 4) * f >> 16) per byte, f = a * *alpha >> 4 (pmulhw, saturating add, packuswb).
static inline u32 pz_blend(u32 s, u32 d, u32 f, u64 *q) {
  u32 o = 0; *q = 0; s16 f0 = (s16)f;
  for (int k = 0; k < 4; k++) { int sk = s >> 8 * k & 255, dk = d >> 8 * k & 255; s16 x = (s16)((sk - dk) << 4); s16 m = (s16)(((int)x * f0) >> 16);
    *q |= (u64)(u16)m << 16 * k; int r = dk + m; r = r < 0 ? 0 : r > 255 ? 255 : r; o |= (u32)r << 8 * k; }
  return o;
}
void H_stretch_blend(cpu_t *c) {
  u32 sp = c->esp, D = M32(sp + 4), S = M32(sp + 8), fl = M8(sp + 0xc), A = M32(sp + 0x10); s32 dw = M32(D), dh;
  c->esp += 4;
  if (!dw) { c->edx = 0; return; }
  dh = M32(D + 4); if (!dh) { c->eax = 0; c->edx = (u32)dw; return; }
  s32 spit = M32(S + 8), xs = fl & 1 ? -1 : 1, ys = fl & 2 ? -spit : spit; u32 x0 = fl & 1 ? M32(S) - 1 : 0, y0 = fl & 2 ? M32(S + 4) - 1 : 0;
  u32 srow = M32(S + 0xc) + ((u32)spit * y0 + x0) * 4, dst = M32(D + 0xc), skip = M32(D + 8) - (u32)dw; s32 sh = M32(S + 4);
  if (dh < 0) { c->eax = (u32)dh; c->ecx = skip; c->edx = (u32)dw; return; }
  skip *= 4; s32 yacc = 0, row = 0; u32 edx = (u32)dw, bs = 0, bf = 0; u64 bq = 0; int bl = 0;
  do {
    s32 sw = M32(S), xacc = 0, n = 0; u32 src = srow;
    if ((s32)edx > 0) { s32 w = (s32)edx;
      do { u32 a = M8(src + 3);
        if (a == 0xff && M32(A) == 0xff) M32(dst) = M32(src);
        else if (a) { s32 al = M32(A); if (al > 0) { u32 f = (u32)((s32)(a * (u32)al) >> 4); M32(dst) = bs = pz_blend(M32(src), M32(dst), f, &bq); bf = f; bl = 1; } }
        xacc += sw; n++; while (xacc >= w) { xacc -= w; src += (u32)xs * 4; }
        dst += 4; edx = M32(D);
      } while (n < (s32)edx); }
    yacc += sh; row++; while (yacc >= dh) { srow += (u32)ys * 4; yacc -= dh; }
    dst += skip;
  } while (row < (s32)M32(D + 4));
  if (bl) { u64 f0 = bf & 0xffff, f1 = bf >> 16 & 0xffff; c->mm[0] = bq; c->mm[1] = bs; c->mm[2] = f0 | f0 << 16 | f1 << 32 | f1 << 48; c->mm[3] = f0 * 0x0001000100010001ull; c->mm[5] = 0; }
  c->eax = D; c->ecx = (u32)row; c->edx = edx;
}

// pizza 4c55d0 (cdecl: image A (written), image B (read), int p1, int p2, int col[] (r, g, b ints, alpha byte at +0xc)): tints A from B
// with error diffusion. Per B pixel three MMX products with c1, c2, c3 = p1*p2, (255-p1)*p2, (255-p2)*p1 (scaled by 1/255) go to the
// next row (a 1000-dword buffer on the stack) and to the next pixel; A gets col blended by the diffused alpha. The last row uses only
// what was diffused into it. Wider than 999 pixels would run past the buffer: those run translated.
extern void T_004c55d0(cpu_t *c) __attribute__((weak));
static inline s32 sar_(u32 x, int n) { return (s32)x >> n; }
static inline u32 pz_rnd(u32 x) { x += 0x80; return (u32)sar_((u32)sar_(x, 8) + x, 8); }
static inline u32 pz_pack(u64 l) { u32 o = 0; for (int k = 0; k < 4; k++) { s16 v = (s16)(l >> 16 * k); o |= (u32)(v < 0 ? 0 : v > 255 ? 255 : v) << 8 * k; } return o; }
static inline void pz_apply(u32 a, u32 q, u32 col) {
  u32 k = pz_rnd(M8(col + 0xc) * (q >> 24));
  for (int j = 2; j >= 0; j--) { u32 aj = M8(a + j); s32 d = (s32)pz_rnd(((q >> 8 * j & 255) - aj + M32(col + 4 * (2 - j))) * k) + (s32)aj; M8(a + j) = d > 255 ? 255 : d > 0 ? d : 0; }
  u8 a3 = M8(a + 3); M8(a + 3) = (u8)(a3 - (u8)pz_rnd(a3 * k) + (u8)k);
}
void H_tint_dither(cpu_t *c) {
  u32 sp = c->esp, A = M32(sp + 4), B = M32(sp + 8), p1 = M32(sp + 0xc), p2 = M32(sp + 0x10), col = M32(sp + 0x14);
  s32 w = M32(A), h = M32(A + 4); if ((s32)M32(B) < w) w = M32(B); if ((s32)M32(B + 4) < h) h = M32(B + 4);
  if (w > 999) { T_004c55d0(c); return; }
  NC_VOID();
  u32 c3 = pz_rnd((255 - p2) * p1), f1 = pz_rnd(p1 * p2) & 0xffff, f2 = pz_rnd((255 - p1) * p2) & 0xffff, f3 = c3 & 0xffff;
  u32 ap = M32(A + 0xc), bp = M32(B + 0xc), askip = (M32(A + 8) - (u32)w) * 4 + 4, bskip = (M32(B + 8) - (u32)w) * 4 + 4;
  static u32 buf[1000]; memset(buf, 0, sizeof buf);
  u64 v0 = c3 & 0xffff, v1 = c3 >> 16 & 0xffff;
  c->mm[0] = v0 | v0 << 16 | v1 << 32 | v1 << 48; c->mm[1] = v0 * 0x0001000100010001ull;
  s32 rows = h - 1;
  if (rows > 0) {
    u64 m5 = 0; c->mm[1] = 0;
    for (s32 r = 0; r < rows; r++) {
      u32 prev = buf[0]; buf[0] = 0; m5 = 0; s32 n = w - 1;
      for (s32 i = 0; i < n; i++) {
        u32 px = M32(bp), nx = buf[i + 1]; u64 l0 = 0, l2 = 0, l3 = 0, l4 = 0, l6 = 0;
        for (int k = 0; k < 4; k++) { u32 p = px >> 8 * k & 255, a2 = (p * f1 & 0xffff) >> 8, a3 = (p * f2 & 0xffff) >> 8, a4 = (p * f3 & 0xffff) >> 8;
          u32 rr = p > a2 ? p - a2 : 0; rr = rr > a3 ? rr - a3 : 0; rr = rr > a4 ? rr - a4 : 0;
          u32 s6 = (prev >> 8 * k & 255) + rr; if (s6 > 0xffff) s6 = 0xffff; u32 s0 = s6 + (u32)(m5 >> 16 * k & 0xffff); if (s0 > 0xffff) s0 = 0xffff;
          l0 |= (u64)s0 << 16 * k; l2 |= (u64)a2 << 16 * k; l3 |= (u64)a3 << 16 * k; l4 |= (u64)a4 << 16 * k; l6 |= (u64)s6 << 16 * k; }
        u32 q2 = pz_pack(l2), q3 = pz_pack(l3);
        buf[i] += q3; buf[i + 1] = q2; m5 = l4; pz_apply(ap, pz_pack(l0), col); bp += 4; ap += 4; prev = nx;
        c->mm[2] = q2; c->mm[3] = q3; c->mm[4] = l4; c->mm[6] = l6;
      }
      u64 l0 = 0; for (int k = 0; k < 4; k++) { u32 s0 = (prev >> 8 * k & 255) + (u32)(m5 >> 16 * k & 0xffff); if (s0 > 0xffff) s0 = 0xffff; l0 |= (u64)s0 << 16 * k; }
      u32 q = pz_pack(l0); c->mm[0] = q; pz_apply(ap, q, col); bp += bskip; ap += askip;
    }
    c->mm[5] = m5;
  }
  for (s32 i = 0; i < w; i++, ap += 4) pz_apply(ap, buf[i], col);
  c->esp += 4;
}

// pizza F_004cf990 (the zoom filter: "general filtered image rescaling"), its two per-pixel passes. Each output pixel is the weighted sum
// of source bytes ([esp+0x14], one row or column) over its contributor list (esi -> per pixel {n, list of {index, double weight}}),
// started at the double at 0x502f68 (0), clamped to it and to 0x50bb90 (255) as the x87 compares do, truncated (ftol2) and stored
// through the row cache 0x540514 (image) / 0x5313e0 (row) / 0x540510 (row address). H_zoom_h 4cfd30..4cfe10: row [esp+0x10] of the
// temporary image edi; H_zoom_v 4d018e..4d0275: column [esp+0x10] of the destination image ebx. Images: w, h, step, pitch, bits.
static void zoom_pass(cpu_t *c, u32 img, int horiz) {
  u32 buf = M32(c->esp + 0x14), fix = M32(c->esp + 0x10), lim = horiz ? img : img + 4, last = 0; int any = 0; s32 i = 0;
  if ((s32)M32(lim) > 0) do {
    u32 e = M32(c->esi) + 8 * (u32)i; s32 n = M32(e); double s = MD(0x502f68u);
    if (n > 0) { u32 p = M32(e + 4); for (s32 k = n; k; k--, p += 16) { last = M8(buf + M32(p)); s = s + (double)(s32)last * MD(p + 8); } any = 1;
      double z = MD(0x502f68u); u16 f = c->fsw & ~0x4700; c->fsw = f | (s > z ? 0 : s < z ? 0x100 : s == z ? 0x4000 : 0x4500);
      if (s < z) s = z; else { double t = MD(0x50bb90u); c->fsw = f | (s > t ? 0 : s < t ? 0x100 : s == t ? 0x4000 : 0x4500); if (s > t) s = t; } }
    u8 al = (u8)(s > -9.2e18 && s < 9.2e18 ? (s64)s : (s64)0x8000000000000000ll);
    s32 x = horiz ? i : (s32)fix, y = horiz ? (s32)fix : i;
    if (x >= 0 && x < (s32)M32(img) && y >= 0 && y < (s32)M32(img + 4)) { u32 row;
      if (M32(0x540514u) != img || M32(0x5313e0u) != (u32)y) { row = M32(img + 0xc) * (u32)y + M32(img + 0x10); M32(0x5313e0u) = (u32)y; M32(0x540514u) = img; M32(0x540510u) = row; } else row = M32(0x540510u);
      M8(M32(img + 8) * (u32)x + row) = al; }
    i++;
  } while (i < (s32)M32(lim));
  if (any) { M32(c->esp + 0x20) = last; M32(c->esp + 0x1c) = 0; }
  if (horiz) c->ebx = (u32)i; else c->edi = (u32)i;
}
void H_zoom_h(cpu_t *c) { wr.dead = 1 | 2 | 4 | 8; zoom_pass(c, c->edi, 1); }
void H_zoom_v(cpu_t *c) { wr.dead = 1 | 2 | 4 | 32; zoom_pass(c, c->ebx, 0); }

// ff2 435310 (cdecl; edx = image W, written row by row; esi -> alpha; [esp+4] = image R, read, [esp+8] = flags: bit 0 flips x, bit 1
// flips y; images: w, h at 0/4, pitch in pixels at 0x10, bits at 0x14): draws R over W, min(w) x min(h) pixels; R alpha 0xff with
// *alpha 0x101 copies, otherwise the "over" blend (ff2_over); counters at M32(0x5ab9e4) +0x16c every pixel, +0x15c copied, +0x160
// blended. The width used is stored over [esp+8]. Returns with ecx = the counter object (h > 0) or h; eax and edx are not read after.
void H_ff2_flip_over(cpu_t *c) {
  u32 sp = c->esp, W = c->edx, R = M32(sp + 4), fl = M8(sp + 8), A = c->esi; s32 w = M32(W), h = M32(W + 4);
  if ((s32)M32(R) < w) w = M32(R); M32(sp + 8) = (u32)w; if ((s32)M32(R + 4) < h) h = M32(R + 4);
  nc_live = 2; NC_MM_DEAD(); c->esp += 4;
  u32 wskip = (M32(W + 0x10) - (u32)w) * 4; s32 xs = fl & 1 ? -4 : 4; u32 x0 = fl & 1 ? (u32)w - 1 : 0, y0 = fl & 2 ? (u32)h - 1 : 0, rp = M32(R + 0x10);
  u32 rstep = (fl & 2 ? -rp : rp) * 4;
  if (h <= 0) { c->ecx = (u32)h; return; }
  u32 r0 = M32(R + 0x14) + (rp * y0 + x0) * 4, wp = M32(W + 0x14), st = M32(0x5ab9e4u); u64 X = M64(0x5aa970u), K = M64(0x5aa968u);
  for (s32 y = 0; y < h; y++, r0 += rstep, wp += wskip) { u32 r = r0;
    for (s32 x = 0; x < w; x++, r += (u32)xs, wp += 4) { u32 al = M32(A); M32(st + 0x16c) += 1; u32 a = M8(r + 3);
      if (a == 0xff && M32(A) == 0x101) { M32(wp) = M32(r); M32(st + 0x15c) += 1; }
      else if (a && (s32)M32(A) > 0) { M32(st + 0x160) += 1; M32(wp) = ff2_over(M32(wp), M32(r), al, X, K); } } }
  c->ecx = st;
}

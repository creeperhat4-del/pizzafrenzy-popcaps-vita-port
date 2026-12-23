// win_d3d.h: Direct3D 7 for 2D games (Chuzzle), drawn in software into the DirectDraw surfaces of win32.c.
// Objects: 8 = IDirect3D7, 9 = IDirect3DDevice7, 10 = IDirect3DVertexBuffer7. Fixed-function only: texture stage 0 (stage 1 logged),
// alpha blending, alpha test, colour key, point or bilinear sampling, transformed (XYZRHW) or untransformed (XYZ) vertices.
#include <math.h>
typedef struct { u32 target; u32 rs[256]; u32 tss[8][32]; u32 tex[8]; s32 vx, vy, vw, vh; float m[3][16]; } d3ddev;
static d3ddev DV[4]; static int ndv;
typedef struct { u32 fvf, n, mem, used; } d3dvb; static d3dvb VB[256];
static d3ddev *dvh(u32 o) { return &DV[M32(o + 8) & 3]; }

static void d3d_caps(u32 d) { memset(G + d, 0, 236); M32(d) = 0xffffffff; for (int t = 0; t < 2; t++) { u32 p = d + 4 + 56 * (u32)t; M32(p) = 56; for (u32 i = 4; i < 48; i += 4) M32(p + i) = 0xffffffff;
    M32(p + 32) = 0x1 | 0x4 | 0x8 | 0x1000; /* texture caps: perspective, alpha, transparency, colour key; no power-of-2 rule */ }
  M32(d + 116) = 0x400 | 0x100; M32(d + 120) = 0x400; M32(d + 124) = 1; M32(d + 128) = 1; M32(d + 132) = 2048; M32(d + 136) = 2048; M32(d + 140) = 2048; M32(d + 144) = 2048; M32(d + 148) = 1;
  M32(d + 176) = 8; M32(d + 180) = 0xffffffff; M16(d + 184) = 8; M16(d + 186) = 8; M32(d + 188) = 8; float big = 1e10f; memcpy(G + d + 192, &big, 4);
  static const u8 hal[16] = {0xe0, 0x3d, 0xe6, 0x84, 0xaa, 0x46, 0xcf, 0x11, 0x81, 0x6f, 0x00, 0x00, 0xc0, 0x20, 0x15, 0x6e}; memcpy(G + d + 196, hal, 16); }
static void d3d_defaults(d3ddev *v) { memset(v->rs, 0, sizeof v->rs); memset(v->tss, 0, sizeof v->tss); v->rs[19] = 2; v->rs[20] = 1; v->rs[25] = 8; v->rs[22] = 3; v->rs[7] = 0;
  for (int i = 0; i < 8; i++) { v->tss[i][1] = i ? 1 : 4; v->tss[i][2] = 2; v->tss[i][3] = 1; v->tss[i][4] = i ? 1 : 2; v->tss[i][5] = 2; v->tss[i][6] = 1; v->tss[i][13] = v->tss[i][14] = 1; v->tss[i][16] = v->tss[i][17] = 1; }
  for (int k = 0; k < 3; k++) for (int i = 0; i < 16; i++) v->m[k][i] = i % 5 ? 0.f : 1.f; }

// pixels as A8R8G8B8
static inline u32 px_get(const surf *s, u32 x, u32 y) { u32 a = s->bits + y * s->pitch;
  switch (s->fmt) { case 0: return M32(a + x * 4) | 0xff000000u; case 1: return M32(a + x * 4);
    case 2: { u32 v = M16(a + x * 2), r = v >> 11, g = v >> 5 & 63, b = v & 31; return 0xff000000u | (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2); }
    case 3: case 5: { u32 v = M16(a + x * 2), r = v >> 10 & 31, g = v >> 5 & 31, b = v & 31; return (s->fmt == 5 || v & 0x8000 ? 0xff000000u : 0) | (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2); }
    default: { u32 v = M16(a + x * 2); return (v >> 12) * 0x11000000u | (v >> 8 & 15) * 0x110000u | (v >> 4 & 15) * 0x1100u | (v & 15) * 0x11u; } } }
static inline void px_put(const surf *s, u32 x, u32 y, u32 c) { u32 a = s->bits + y * s->pitch, r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255, al = c >> 24;
  switch (s->fmt) { case 0: case 1: M32(a + x * 4) = c; return; case 2: M16(a + x * 2) = (u16)((r >> 3) << 11 | (g >> 2) << 5 | b >> 3); return;
    case 3: M16(a + x * 2) = (u16)((al >= 128 ? 0x8000 : 0) | (r >> 3) << 10 | (g >> 3) << 5 | b >> 3); return; case 5: M16(a + x * 2) = (u16)((r >> 3) << 10 | (g >> 3) << 5 | b >> 3); return;
    default: M16(a + x * 2) = (u16)((al >> 4) << 12 | (r >> 4) << 8 | (g >> 4) << 4 | b >> 4); } }
static inline u32 px_raw(const surf *s, u32 x, u32 y) { u32 a = s->bits + y * s->pitch; return s->bpp == 32 ? M32(a + x * 4) : M16(a + x * 2); }

typedef struct { float x, y, z, w, u, v; float c[4]; } d3dv; // c: a, r, g, b in 0..255
static int d3d_vert(d3ddev *v, u32 fvf, u32 p, d3dv *o) { const float *f = (const float *)(G + p); u32 pos = fvf & 0xe; int k;
  if (pos == 4) { o->x = f[0]; o->y = f[1]; o->z = f[2]; o->w = f[3]; k = 4; }
  else { float x = f[0], y = f[1], z = f[2], cl[4], t[4]; const float *M[3] = {v->m[0], v->m[1], v->m[2]}; float in[4] = {x, y, z, 1};
    for (int m = 0; m < 3; m++) { for (int j = 0; j < 4; j++) t[j] = in[0] * M[m][j] + in[1] * M[m][4 + j] + in[2] * M[m][8 + j] + in[3] * M[m][12 + j]; memcpy(in, t, sizeof t); } memcpy(cl, in, sizeof cl);
    if (cl[3] <= 1e-6f) return 0; o->x = (float)v->vx + (cl[0] / cl[3] + 1) * (float)v->vw * 0.5f; o->y = (float)v->vy + (1 - cl[1] / cl[3]) * (float)v->vh * 0.5f; o->z = cl[2] / cl[3]; o->w = 1 / cl[3];
    k = 3 + (pos >= 6 ? (int)(pos - 4) / 2 : 0); }
  if (fvf & 0x10) k += 3; if (fvf & 0x20) k++;
  u32 col = 0xffffffffu; if (fvf & 0x40) col = M32(p + 4 * (u32)k++); if (fvf & 0x80) k++;
  o->c[0] = (float)(col >> 24); o->c[1] = (float)(col >> 16 & 255); o->c[2] = (float)(col >> 8 & 255); o->c[3] = (float)(col & 255);
  if ((fvf >> 8 & 15) >= 1) { o->u = f[k]; o->v = f[k + 1]; } else o->u = o->v = 0; return 1; }
static u32 fvf_size(u32 fvf) { u32 pos = fvf & 0xe, n = pos == 4 ? 4 : pos == 2 ? 3 : 3 + (pos - 4) / 2; if (fvf & 0x10) n += 3; if (fvf & 0x20) n++; if (fvf & 0x40) n++; if (fvf & 0x80) n++;
  u32 nt = fvf >> 8 & 15; for (u32 i = 0; i < nt; i++) { u32 sz = fvf >> (16 + 2 * i) & 3; n += sz == 0 ? 2 : sz == 1 ? 3 : sz == 2 ? 4 : 1; } return n * 4; }

static inline u32 tex_sample(const surf *t, float u, float v, int bil, int clampu, int clampv, int *keyed) {
  int w = (int)t->w, h = (int)t->h;
  if (!bil) { int x = (int)floorf(u * (float)w), y = (int)floorf(v * (float)h); x = clampu ? (x < 0 ? 0 : x >= w ? w - 1 : x) : ((x % w) + w) % w; y = clampv ? (y < 0 ? 0 : y >= h ? h - 1 : y) : ((y % h) + h) % h;
    if (t->keyon && px_raw(t, (u32)x, (u32)y) == t->key) { *keyed = 1; return 0; } return px_get(t, (u32)x, (u32)y); }
  float fx = u * (float)w - 0.5f, fy = v * (float)h - 0.5f; int x0 = (int)floorf(fx), y0 = (int)floorf(fy); int ax = (int)((fx - (float)x0) * 256), ay = (int)((fy - (float)y0) * 256);
  int xs[2] = {x0, x0 + 1}, ys[2] = {y0, y0 + 1}; for (int i = 0; i < 2; i++) { xs[i] = clampu ? (xs[i] < 0 ? 0 : xs[i] >= w ? w - 1 : xs[i]) : ((xs[i] % w) + w) % w; ys[i] = clampv ? (ys[i] < 0 ? 0 : ys[i] >= h ? h - 1 : ys[i]) : ((ys[i] % h) + h) % h; }
  u32 q[4]; int nk = 0; for (int i = 0; i < 4; i++) { u32 x = (u32)xs[i & 1], y = (u32)ys[i >> 1]; if (t->keyon && px_raw(t, x, y) == t->key) { q[i] = 0; nk++; } else q[i] = px_get(t, x, y); }
  if (nk == 4) { *keyed = 1; return 0; }
  u32 r = 0; for (int sh = 0; sh < 32; sh += 8) { int c00 = (int)(q[0] >> sh & 255), c10 = (int)(q[1] >> sh & 255), c01 = (int)(q[2] >> sh & 255), c11 = (int)(q[3] >> sh & 255);
    int a = c00 + ((c10 - c00) * ax >> 8), b = c01 + ((c11 - c01) * ax >> 8); r |= (u32)(a + ((b - a) * ay >> 8)) << sh; } return r; }

static inline float blendf(u32 f, const float *s, const float *d, int ch) { // ch 0 = alpha, 1..3 = colour; values 0..1
  switch (f) { case 1: return 0; case 2: return 1; case 3: return s[ch]; case 4: return 1 - s[ch]; case 5: return s[0]; case 6: return 1 - s[0]; case 7: return d[0]; case 8: return 1 - d[0];
    case 9: return d[ch]; case 10: return 1 - d[ch]; case 11: { float a = s[0] < 1 - d[0] ? s[0] : 1 - d[0]; return ch ? a : 1; } } return 1; }
static inline void stage_arg(u32 a, const float *dif, const float *cur, const float *tex, const float *tf, float *o) { const float *s = (a & 15) == 0 ? dif : (a & 15) == 1 ? cur : (a & 15) == 2 ? tex : tf;
  for (int i = 0; i < 4; i++) { float x = (a & 0x20) ? s[0] : s[i]; o[i] = (a & 0x10) ? 1 - x : x; } }
static inline float stage_op(u32 op, float a, float b) { switch (op) { case 2: return a; case 3: return b; case 4: return a * b; case 5: { float r = 2 * a * b; return r > 1 ? 1 : r; } case 6: { float r = 4 * a * b; return r > 1 ? 1 : r; }
    case 7: { float r = a + b; return r > 1 ? 1 : r; } case 8: { float r = a + b - .5f; return r < 0 ? 0 : r > 1 ? 1 : r; } case 10: { float r = a - b; return r < 0 ? 0 : r; } } return a * b; }

static void d3d_tri(d3ddev *v, const d3dv *a, const d3dv *b, const d3dv *c) {
  surf *t = sf(v->target); if (!t) return; float area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x); if (fabsf(area) < 1e-6f) return; if (area < 0) { const d3dv *k = b; b = c; c = k; area = -area; }
  int x0 = (int)floorf(fminf(a->x, fminf(b->x, c->x))), x1 = (int)ceilf(fmaxf(a->x, fmaxf(b->x, c->x))), y0 = (int)floorf(fminf(a->y, fminf(b->y, c->y))), y1 = (int)ceilf(fmaxf(a->y, fmaxf(b->y, c->y)));
  int cx0 = v->vx, cy0 = v->vy, cx1 = v->vx + v->vw, cy1 = v->vy + v->vh; if (cx1 > (int)t->w) cx1 = (int)t->w; if (cy1 > (int)t->h) cy1 = (int)t->h; if (cx0 < 0) cx0 = 0; if (cy0 < 0) cy0 = 0;
  if (x0 < cx0) x0 = cx0; if (y0 < cy0) y0 = cy0; if (x1 > cx1 - 1) x1 = cx1 - 1; if (y1 > cy1 - 1) y1 = cy1 - 1; if (x0 > x1 || y0 > y1) return;
  surf *tx = v->tex[0] ? sf(v->tex[0]) : 0; u32 *ts = v->tss[0]; int bil = ts[16] >= 2 || ts[17] >= 2, cu = ts[13] == 3 || ts[13] == 4, cv = ts[14] == 3 || ts[14] == 4;
  int blend = v->rs[27] != 0, atest = v->rs[15] != 0, ckey = v->rs[41] != 0; u32 sbf = v->rs[19], dbf = v->rs[20], afn = v->rs[25], aref = v->rs[24] & 255; u32 tfc = v->rs[60];
  float tf[4] = {(float)(tfc >> 24) / 255, (float)(tfc >> 16 & 255) / 255, (float)(tfc >> 8 & 255) / 255, (float)(tfc & 255) / 255};
  // edge functions E(x, y) = A x + B y + C, positive inside; top-left rule
  const d3dv *P[3] = {a, b, c}; float A[3], B[3], C[3]; int bias[3];
  for (int i = 0; i < 3; i++) { const d3dv *p = P[(i + 1) % 3], *q = P[(i + 2) % 3]; A[i] = p->y - q->y; B[i] = q->x - p->x; C[i] = p->x * q->y - p->y * q->x; bias[i] = (A[i] > 0 || (A[i] == 0 && B[i] < 0)) ? 0 : 1; }
  float inv = 1 / area;
  for (int y = y0; y <= y1; y++) { float fy = (float)y; float e[3]; for (int i = 0; i < 3; i++) e[i] = A[i] * (float)x0 + B[i] * fy + C[i];
    for (int x = x0; x <= x1; x++, e[0] += A[0], e[1] += A[1], e[2] += A[2]) {
      if (e[0] < 0 || e[1] < 0 || e[2] < 0 || (e[0] == 0 && bias[0]) || (e[1] == 0 && bias[1]) || (e[2] == 0 && bias[2])) continue;
      float l0 = e[0] * inv, l1 = e[1] * inv, l2 = 1 - l0 - l1;
      float dif[4]; for (int i = 0; i < 4; i++) dif[i] = (a->c[i] * l0 + b->c[i] * l1 + c->c[i] * l2) * (1.f / 255);
      float tex[4] = {1, 1, 1, 1};
      if (tx) { int k = 0; u32 s = tex_sample(tx, a->u * l0 + b->u * l1 + c->u * l2, a->v * l0 + b->v * l1 + c->v * l2, bil, cu, cv, &k); if (k && ckey) continue; if (k) s = 0;
        tex[0] = (float)(s >> 24) / 255; tex[1] = (float)(s >> 16 & 255) / 255; tex[2] = (float)(s >> 8 & 255) / 255; tex[3] = (float)(s & 255) / 255; }
      float out[4], x1v[4], x2v[4];
      if (ts[1] == 1) memcpy(out, dif, sizeof out); else { stage_arg(ts[2], dif, dif, tex, tf, x1v); stage_arg(ts[3], dif, dif, tex, tf, x2v); for (int i = 1; i < 4; i++) out[i] = stage_op(ts[1], x1v[i], x2v[i]); }
      if (ts[4] == 1) out[0] = ts[1] == 1 ? dif[0] : tex[0] * dif[0]; else { stage_arg(ts[5], dif, dif, tex, tf, x1v); stage_arg(ts[6], dif, dif, tex, tf, x2v); out[0] = stage_op(ts[4], x1v[0], x2v[0]); }
      if (atest) { u32 al = (u32)(out[0] * 255 + .5f); int pass = afn == 1 ? 0 : afn == 2 ? al < aref : afn == 3 ? al == aref : afn == 4 ? al <= aref : afn == 5 ? al > aref : afn == 6 ? al != aref : afn == 7 ? al >= aref : 1; if (!pass) continue; }
      if (blend) { u32 dc = px_get(t, (u32)x, (u32)y); float d[4] = {(float)(dc >> 24) / 255, (float)(dc >> 16 & 255) / 255, (float)(dc >> 8 & 255) / 255, (float)(dc & 255) / 255};
        for (int i = 0; i < 4; i++) { float r = out[i] * blendf(sbf, out, d, i) + d[i] * blendf(dbf, out, d, i); out[i] = r > 1 ? 1 : r < 0 ? 0 : r; } }
      px_put(t, (u32)x, (u32)y, (u32)(out[0] * 255 + .5f) << 24 | (u32)(out[1] * 255 + .5f) << 16 | (u32)(out[2] * 255 + .5f) << 8 | (u32)(out[3] * 255 + .5f)); } } }

static void d3d_draw(d3ddev *v, u32 type, u32 fvf, u32 base, u32 nv, u32 idx, u32 ni) { u32 st = fvf_size(fvf), n = idx ? ni : nv; if (n > 65536) return;
  static d3dv V[65536]; static u8 ok[65536]; if (nv > 65536) return; for (u32 i = 0; i < nv; i++) ok[i] = (u8)d3d_vert(v, fvf, base + i * st, &V[i]);
  #define VI(k) (idx ? (u32)M16(idx + 2 * (k)) : (k))
  if (type == 4) { for (u32 i = 0; i + 2 < n; i += 3) { u32 p = VI(i), q = VI(i + 1), r = VI(i + 2); if (p < nv && q < nv && r < nv && ok[p] && ok[q] && ok[r]) d3d_tri(v, &V[p], &V[q], &V[r]); } }
  else if (type == 5) { for (u32 i = 0; i + 2 < n; i++) { u32 p = VI(i), q = VI(i + 1), r = VI(i + 2); if (p < nv && q < nv && r < nv && ok[p] && ok[q] && ok[r]) d3d_tri(v, &V[p], &V[q], &V[r]); } }
  else if (type == 6) { for (u32 i = 1; i + 1 < n; i++) { u32 p = VI(0), q = VI(i), r = VI(i + 1); if (p < nv && q < nv && r < nv && ok[p] && ok[q] && ok[r]) d3d_tri(v, &V[p], &V[q], &V[r]); } }
  else { static int w; if (w++ < 5) lg("[d3d] primitive type %u not drawn\n", type); }
  #undef VI
}

static void d3d_clear(d3ddev *v, u32 nr, u32 rects, u32 flags, u32 col) { surf *t = sf(v->target); if (!t || !(flags & 1)) return;
  for (u32 k = 0; k < (nr ? nr : 1); k++) { s32 x0 = v->vx, y0 = v->vy, x1 = v->vx + v->vw, y1 = v->vy + v->vh;
    if (nr && rects) { u32 r = rects + 16 * k; x0 = (s32)M32(r); y0 = (s32)M32(r + 4); x1 = (s32)M32(r + 8); y1 = (s32)M32(r + 12); }
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > (s32)t->w) x1 = (s32)t->w; if (y1 > (s32)t->h) y1 = (s32)t->h;
    for (s32 y = y0; y < y1; y++) for (s32 x = x0; x < x1; x++) px_put(t, (u32)x, (u32)y, col); } }

static void d3d_target(d3ddev *v, u32 o) { v->target = o; surf *t = sf(o); if (t) { v->vx = 0; v->vy = 0; v->vw = (s32)t->w; v->vh = (s32)t->h; } }

static void d3d_call(cpu_t *c, u32 kind, u32 f) { u32 me = ARG(0);
  if (g_trace > 1) lg("[d3d] %u.%u (%x %x %x %x)\n", kind, f, ARG(1), ARG(2), ARG(3), ARG(4));
  if (f == 0) { M32(ARG(2)) = me; M32(me + 4)++; RET(0, 3); }
  if (kind == 8) switch (f) { // IDirect3D7
    case 3: { u32 d = galloc(236), s1 = galloc(64); d3d_caps(d); strcpy(STR(s1), "Direct3D HAL"); strcpy(STR(s1 + 32), "Direct3D HAL"); guest(c, ARG(1), 4, s1, s1 + 32, d, ARG(2)); gfree(d); gfree(s1); RET(0, 3); }
    case 4: { if (ndv >= 4) RET(0x80004005, 4); u32 o = comobj(9); M32(o + 8) = (u32)ndv; d3ddev *v = &DV[ndv++]; memset(v, 0, sizeof *v); d3d_defaults(v); d3d_target(v, ARG(2)); M32(ARG(3)) = o; lg("[d3d] device on a %ux%u surface\n", sf(ARG(2))->w, sf(ARG(2))->h); RET(0, 4); }
    case 5: { u32 d = ARG(1); int i = 0; while (i < 256 && VB[i].used) i++; if (i == 256) RET(0x80004005, 4); VB[i].used = 1; VB[i].fvf = M32(d + 8); VB[i].n = M32(d + 12); VB[i].mem = galloc(fvf_size(VB[i].fvf) * VB[i].n + 16);
      u32 o = comobj(10); M32(o + 8) = (u32)i; M32(ARG(2)) = o; RET(0, 4); }
    case 6: RET(0, 4); case 7: RET(0, 1); }
  if (kind == 9) { d3ddev *v = dvh(me); switch (f) { // IDirect3DDevice7
    case 2: RET(1, 1);
    case 3: d3d_caps(ARG(1)); RET(0, 2);
    case 4: { u32 p = galloc(32); static const u32 F[5][6] = {{0x41, 32, 0xff0000, 0xff00, 0xff, 0xff000000}, {0x40, 16, 0xf800, 0x7e0, 0x1f, 0}, {0x41, 16, 0x7c00, 0x3e0, 0x1f, 0x8000}, {0x41, 16, 0xf00, 0xf0, 0xf, 0xf000}, {0x40, 32, 0xff0000, 0xff00, 0xff, 0}};
      for (int i = 0; i < 5; i++) { memset(G + p, 0, 32); M32(p) = 32; M32(p + 4) = F[i][0]; M32(p + 12) = F[i][1]; M32(p + 16) = F[i][2]; M32(p + 20) = F[i][3]; M32(p + 24) = F[i][4]; M32(p + 28) = F[i][5]; if (!guest(c, ARG(1), 2, p, ARG(2))) break; } gfree(p); RET(0, 3); }
    case 5: case 6: RET(0, 1);
    case 7: M32(ARG(1)) = comobj(8); RET(0, 2);
    case 8: d3d_target(v, ARG(1)); RET(0, 3); case 9: M32(ARG(1)) = v->target; RET(0, 2);
    case 10: d3d_clear(v, ARG(1), ARG(2), ARG(3), ARG(4)); RET(0, 7);
    case 11: if (ARG(1) >= 1 && ARG(1) <= 3) memcpy(v->m[ARG(1) - 1], G + ARG(2), 64); RET(0, 3);
    case 12: if (ARG(1) >= 1 && ARG(1) <= 3) memcpy(G + ARG(2), v->m[ARG(1) - 1], 64); RET(0, 3);
    case 13: { u32 p = ARG(1); v->vx = (s32)M32(p); v->vy = (s32)M32(p + 4); v->vw = (s32)M32(p + 8); v->vh = (s32)M32(p + 12); RET(0, 2); }
    case 14: RET(0, 3);
    case 15: { u32 p = ARG(1); M32(p) = (u32)v->vx; M32(p + 4) = (u32)v->vy; M32(p + 8) = (u32)v->vw; M32(p + 12) = (u32)v->vh; float z0 = 0, z1 = 1; memcpy(G + p + 16, &z0, 4); memcpy(G + p + 20, &z1, 4); RET(0, 2); }
    case 16: case 17: RET(0, 2); case 18: case 19: RET(0, 3);
    case 20: if (ARG(1) < 256) v->rs[ARG(1)] = ARG(2); RET(0, 3); case 21: M32(ARG(2)) = ARG(1) < 256 ? v->rs[ARG(1)] : 0; RET(0, 3);
    case 22: RET(0, 1); case 23: M32(ARG(1)) = 1; RET(0, 2); case 24: RET(0, 2);
    case 25: d3d_draw(v, ARG(1), ARG(2), ARG(3), ARG(4), 0, 0); RET(0, 6);
    case 26: d3d_draw(v, ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6)); RET(0, 8);
    case 27: case 28: RET(0, 2);
    case 31: { d3dvb *b = &VB[M32(ARG(2) + 8) & 255]; u32 st = fvf_size(b->fvf); d3d_draw(v, ARG(1), b->fvf, b->mem + ARG(3) * st, ARG(4), 0, 0); RET(0, 6); }
    case 32: { d3dvb *b = &VB[M32(ARG(2) + 8) & 255]; u32 st = fvf_size(b->fvf); d3d_draw(v, ARG(1), b->fvf, b->mem + ARG(3) * st, ARG(4), ARG(5), ARG(6)); RET(0, 8); }
    case 34: M32(ARG(2)) = ARG(1) < 8 ? v->tex[ARG(1)] : 0; RET(0, 3);
    case 35: if (ARG(1) < 8) v->tex[ARG(1)] = ARG(2); RET(0, 3);
    case 36: M32(ARG(3)) = ARG(1) < 8 && ARG(2) < 32 ? v->tss[ARG(1)][ARG(2)] : 0; RET(0, 4);
    case 37: if (ARG(1) < 8 && ARG(2) < 32) { v->tss[ARG(1)][ARG(2)] = ARG(3); if (ARG(2) == 12) v->tss[ARG(1)][13] = v->tss[ARG(1)][14] = ARG(3); if (ARG(1) == 1 && ARG(2) == 1 && ARG(3) != 1) { static int w; if (!w++) lg("[d3d] texture stage 1 used (not drawn)\n"); } } RET(0, 4);
    case 38: if (ARG(1)) M32(ARG(1)) = 1; RET(0, 2);
    case 39: case 40: case 41: RET(0, 2); case 42: M32(ARG(2)) = 1; RET(0, 3);
    case 44: case 45: case 46: case 47: RET(0, 3); case 48: RET(1, 4);
    } }
  if (kind == 10) { d3dvb *b = &VB[M32(me + 8) & 255]; switch (f) { // IDirect3DVertexBuffer7
    case 2: { u32 n = --M32(me + 4); if (!n) { b->used = 0; gfree(b->mem); } RET(n, 1); }
    case 3: M32(ARG(2)) = b->mem; if (ARG(3)) M32(ARG(3)) = fvf_size(b->fvf) * b->n; RET(0, 4);
    case 4: RET(0, 1); case 7: RET(0, 3);
    case 6: { u32 d = ARG(1); M32(d + 4) = 0; M32(d + 8) = b->fvf; M32(d + 12) = b->n; RET(0, 2); } } }
  die(c, "Direct3D object %u, function %u (args %08x %08x %08x %08x)", kind, f, ARG(0), ARG(1), ARG(2), ARG(3));
}

// Memory DCs and bitmaps (32-bit A8R8G8B8 in host memory). DCs 0x60000+i, bitmaps 0x70000+i; a surface's DC is 0x50000+surface.
// Other objects (fonts, brushes, DIB sections) stay dummies as before: SelectObject returns 0x700 for them.
typedef struct { int used, w, h; u32 *px; } gbm; static gbm GB[256]; typedef struct { int used; u32 bm; } gdc; static gdc GD[64];
static gbm *gb(u32 h) { return (h & 0xffff0000u) == 0x70000 && (h & 0xffff) < 256 && GB[h & 0xffff].used ? &GB[h & 0xffff] : 0; }
static gdc *gd(u32 h) { return (h & 0xffff0000u) == 0x60000 && (h & 0xffff) < 64 && GD[h & 0xffff].used ? &GD[h & 0xffff] : 0; }
static u32 gb_new(int w, int h) { if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return 0; for (int i = 1; i < 256; i++) if (!GB[i].used) { GB[i].used = 1; GB[i].w = w; GB[i].h = h; GB[i].px = calloc((size_t)w * (size_t)h, 4); return 0x70000u | (u32)i; } lg("[gdi] no bitmap left\n"); return 0; }
// the pixels behind a DC: a bitmap or a surface
static int dc_get(u32 dc, int x, int y, u32 *c) { gdc *d = gd(dc); gbm *b = d ? gb(d->bm) : 0; if (b) { if (x < 0 || y < 0 || x >= b->w || y >= b->h) return 0; *c = b->px[y * b->w + x]; return 1; }
  if ((dc & 0xffff0000u) == 0x50000 && (dc & 0xffff) < (u32)nsf) { surf *t = &SF[dc & 0xffff]; if (x < 0 || y < 0 || x >= (int)t->w || y >= (int)t->h) return 0; *c = px_get(t, (u32)x, (u32)y); return 1; } return 0; }
static void dc_put(u32 dc, int x, int y, u32 c) { gdc *d = gd(dc); gbm *b = d ? gb(d->bm) : 0; if (b) { if (x >= 0 && y >= 0 && x < b->w && y < b->h) b->px[y * b->w + x] = c; return; }
  if ((dc & 0xffff0000u) == 0x50000 && (dc & 0xffff) < (u32)nsf) { surf *t = &SF[dc & 0xffff]; if (x >= 0 && y >= 0 && x < (int)t->w && y < (int)t->h) px_put(t, (u32)x, (u32)y, c); } }
W(CreateCompatibleDC) { for (int i = 1; i < 64; i++) if (!GD[i].used) { GD[i].used = 1; GD[i].bm = 0; RET(0x60000u | (u32)i, 1); } RET(0x301, 1); }
W(DeleteDC) { gdc *d = gd(ARG(0)); if (d) d->used = 0; RET(1, 1); }
W(CreateCompatibleBitmap) { RET(gb_new((int)ARG(1), (int)ARG(2)), 3); }
W(CreateBitmap) { int w = (int)ARG(0), h = (int)ARG(1); u32 bpp = ARG(3), src = ARG(4); u32 hb = gb_new(w, h); gbm *b = gb(hb); if (b && src) { u32 pitch = (u32)((w * (int)bpp + 15) / 16 * 2);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { u32 row = src + (u32)y * pitch; u32 c = 0;
      if (bpp == 32) c = M32(row + 4 * (u32)x); else if (bpp == 24) c = 0xff000000u | (u32)G[row + 3 * x + 2] << 16 | (u32)G[row + 3 * x + 1] << 8 | G[row + 3 * x]; else if (bpp == 1) c = G[row + (u32)x / 8] >> (7 - x % 8) & 1 ? 0xffffffffu : 0xff000000u; else if (bpp == 16) { u32 v = M16(row + 2 * (u32)x); c = 0xff000000u | ((v >> 11) << 3) << 16 | (((v >> 5) & 63) << 2) << 8 | (v & 31) << 3; }
      b->px[y * w + x] = c; } } RET(hb, 5); }
W(SelectObject) { gdc *d = gd(ARG(0)); if (d && gb(ARG(1))) { u32 o = d->bm; d->bm = ARG(1); RET(o ? o : 0x7ffff, 2); } if (d && ARG(1) == 0x7ffff) { u32 o = d->bm; d->bm = 0; RET(o, 2); } RET(0x700, 2); }
W(DeleteObject) { gbm *b = gb(ARG(0)); if (b) { free(b->px); b->px = 0; b->used = 0; } RET(1, 1); }
W(GetObjectA) { gbm *b = gb(ARG(0)); u32 n = ARG(1), p = ARG(2); if (p && n) memset(G + p, 0, n); if (b) { if (p && n >= 24) { M32(p + 4) = (u32)b->w; M32(p + 8) = (u32)b->h; M32(p + 12) = (u32)b->w * 4; M16(p + 16) = 1; M16(p + 18) = 32; } RET(24, 3); } RET(0, 3); }
W(GetBitmapBits) { gbm *b = gb(ARG(0)); if (g_trace) lg("[gdi] GetBitmapBits %u bytes\n", ARG(1)); if (!b) RET(0, 3); u32 n = ARG(1), mx = (u32)(b->w * b->h * 4); if (n > mx) n = mx; if (ARG(2)) memcpy(G + ARG(2), b->px, n); RET(n, 3); }
W(GetDIBits) { gbm *b = gb(ARG(1)); u32 start = ARG(2), nl = ARG(3), bits = ARG(4), bmi = ARG(5); if (!b) RET(0, 7);
  if (!bits) { M32(bmi + 4) = (u32)b->w; M32(bmi + 8) = (u32)b->h; M16(bmi + 12) = 1; if (!M16(bmi + 14)) M16(bmi + 14) = 32; M32(bmi + 16) = 0; M32(bmi + 20) = (u32)(b->w * b->h * 4); RET((u32)b->h, 7); }
  s32 bh = (s32)M32(bmi + 8); u32 bpp = M16(bmi + 14); int up = bh > 0; if (g_trace) lg("[gdi] GetDIBits %dx%d as %u bits (%dx%d), lines %u+%u\n", b->w, b->h, bpp, (s32)M32(bmi + 4), bh, start, nl); u32 pitch = (u32)(((b->w * (int)bpp + 31) / 32) * 4); u32 done = 0;
  for (u32 i = 0; i < nl; i++) { s32 sy = up ? b->h - 1 - (s32)(start + i) : (s32)(start + i); if (sy < 0 || sy >= b->h) continue; u32 row = bits + i * pitch; const u32 *s = b->px + sy * b->w;
    for (int x = 0; x < b->w; x++) { u32 c = s[x]; if (bpp == 32) M32(row + 4 * (u32)x) = c; else if (bpp == 24) { G[row + 3 * x] = (u8)c; G[row + 3 * x + 1] = (u8)(c >> 8); G[row + 3 * x + 2] = (u8)(c >> 16); }
      else if (bpp == 16) M16(row + 2 * (u32)x) = (u16)(((c >> 19) & 31) << 10 | ((c >> 11) & 31) << 5 | ((c >> 3) & 31)); } done++; }
  RET(done, 7); }
W(BitBlt) { u32 dd = ARG(0), sd = ARG(5), rop = ARG(8); int x = (int)ARG(1), y = (int)ARG(2), w = (int)ARG(3), h = (int)ARG(4), sx = (int)ARG(6), sy = (int)ARG(7);
  if (rop != 0xcc0020) { static int n; if (n++ < 3) lg("[gdi] BitBlt rop %x not done\n", rop); RET(1, 9); }
  for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) { u32 c; if (dc_get(sd, sx + i, sy + j, &c)) dc_put(dd, x + i, y + j, c); } RET(1, 9); }

// SetDIBitsToDevice into a surface's DC (Chuzzle draws its backdrops row by row this way); 16-bit (555 or bit fields), 24- and 32-bit pictures
W(SetDIBitsToDevice) { u32 dc = ARG(0), bits = ARG(9), bmi = ARG(10); s32 xd = (s32)ARG(1), yd = (s32)ARG(2), w = (s32)ARG(3), h = (s32)ARG(4), xs = (s32)ARG(5), ys = (s32)ARG(6); u32 first = ARG(7), nl = ARG(8);
  if (!gd(dc) && ((dc & 0xffff0000u) != 0x50000 || (dc & 0xffff) >= (u32)nsf)) { static int n; if (!n++) lg("SetDIBitsToDevice on DC %x (not a surface)\n", dc); RET(nl, 12); }
  s32 bw = (s32)M32(bmi + 4), bh = (s32)M32(bmi + 8); u32 bpp = M16(bmi + 14), comp = M32(bmi + 16); { static int n; if (g_trace && n++ < 20) lg("[gdi] SetDIBitsToDevice DC %x, %dx%d %u bits comp %u, %dx%d at %d,%d\n", dc, bw, bh, bpp, comp, w, h, xd, yd); } int up = bh > 0; if (bh < 0) bh = -bh;
  u32 pitch = (u32)(((bw * (s32)bpp + 31) / 32) * 4); u32 rm = 0x7c00, gm = 0x3e0, bm = 0x1f; if (bpp == 16 && comp == 3) { rm = M32(bmi + 40); gm = M32(bmi + 44); bm = M32(bmi + 48); }
  for (s32 r = 0; r < h; r++) { s32 ty = yd + r; s32 mr = (up ? ys + (h - 1 - r) : ys + r) - (s32)first; /* bottom-up pictures: ySrc is the lower-left corner, counted from the bottom */ if (mr < 0 || mr >= (s32)nl) continue; u32 row = bits + (u32)mr * pitch;
    for (s32 x = 0; x < w; x++) { s32 sx = xs + x, tx = xd + x; if (sx < 0 || sx >= bw) continue; u32 col;
      if (bpp == 32) col = M32(row + 4 * (u32)sx) | 0xff000000u; else if (bpp == 24) { u32 a = row + 3 * (u32)sx; col = 0xff000000u | (u32)G[a + 2] << 16 | (u32)G[a + 1] << 8 | G[a]; }
      else if (bpp == 16) { u32 v = M16(row + 2 * (u32)sx); u32 R = rm == 0xf800 ? (v >> 11) << 3 : ((v >> 10) & 31) << 3, Gc = gm == 0x7e0 ? ((v >> 5) & 63) << 2 : ((v >> 5) & 31) << 3, B = (v & 31) << 3; col = 0xff000000u | R << 16 | Gc << 8 | B; }
      else continue; dc_put(dc, tx, ty, col); } }
  RET(nl, 12); }


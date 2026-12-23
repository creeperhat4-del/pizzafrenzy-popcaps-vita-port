// bars.h: artwork for the Vita's side bars (2026-12-23; the game's 4:3 picture is 728x544 in the middle of 960x544: two bars of 116).
// Each bar shows the game's own picture continued past its edge: the topmost textured quad of the frame that covers the full height
// at that edge (the menu background, the level map on the left, the HUD's wooden border on the right) is sampled in a strip next to
// the edge, mirrored outward, blurred and darkened (darker toward the screen's edge). Built only when that quad changes (texture,
// version, place), into BAR_W x BAR_H pixels that the GPU stretches over the bar with linear filtering; frames without such a quad
// keep the last bars. Pixels in the game's own byte order (B, G, R, A in memory). Shared by host_vita.c (the bars) and host_sdl.c (a
// 960x544 preview with POP_BARS=1, written next to the test screenshots). Off on the Vita: nobars.txt.
#ifndef BARS_H
#define BARS_H
#define BAR_W 32
#define BAR_H 136
typedef struct { u64 key; int ok; u32 px[BAR_W * BAR_H]; } bar_img;
static u64 bar_mix(u64 h, u64 v) { h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); return h; }
// side 0 = left, 1 = right; bw = the bar's width in game pixels. Returns 1 when the picture changed.
static int bar_build(bar_img *b, const hg_quad *q, int n, const hg_tex *t, int nt, u32 gw, u32 gh, int side, float bw) {
  int best = -1; float fgw = (float)gw, fgh = (float)gh;
  for (int k = 0; k < n; k++) { const hg_quad *z = &q[k]; if (z->tex >= nt || !t[z->tex].w || !t[z->tex].bits) continue;
    if (z->h < fgh * 0.95f || z->y > fgh * 0.03f || z->w < 24.0f || !z->sw || !z->sh) continue;
    if (side == 0 ? z->x > 0.5f : z->x + z->w < fgw - 0.5f) continue;
    if (z->mode && z->mul[3] < 200) continue; // (faint overlays: not artwork)
    best = k; }
  if (best < 0) return 0;
  const hg_quad *z = &q[best]; const hg_tex *ht = &t[z->tex];
  u64 key = bar_mix(bar_mix(bar_mix(bar_mix(ht->bits, ht->ver), ((u64)z->sx << 48) | ((u64)z->sy << 32) | ((u64)z->sw << 16) | z->sh), (u64)z->fl << 32 | side),
                    ((u64)(s32)(z->x * 4) << 32) | (u32)(s32)(z->w * 4)) ^ (u64)z->tex << 40;
  if (b->ok && b->key == key) return 0;
  float strip = bw * 0.6f < z->w * 0.3f ? bw * 0.6f : z->w * 0.3f, /* (a strip next to the edge, stretched: colours, not shapes) */ edge = side == 0 ? (z->x > 0 ? z->x : 0) : (z->x + z->w < fgw ? z->x + z->w : fgw);
  static float acc[BAR_H][BAR_W][3];
  for (int v = 0; v < BAR_H; v++) for (int u = 0; u < BAR_W; u++) {
    float s[3] = { 0, 0, 0 };
    for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) { // 4x4 samples per output pixel
      float d = ((side == 0 ? (float)(BAR_W - 1 - u) : (float)u) + (i + 0.5f) / 4) / BAR_W * strip; // distance from the picture's edge
      float gx = side == 0 ? edge + d : edge - d, gy = ((float)v + (j + 0.5f) / 4) / BAR_H * fgh;
      float fu = (gx - z->x) / z->w, fv = (gy - z->y) / z->h; if (fu < 0) fu = 0; if (fu > 0.9999f) fu = 0.9999f; if (fv < 0) fv = 0; if (fv > 0.9999f) fv = 0.9999f;
      if (z->fl & 1) fu = 0.9999f - fu; if (z->fl & 2) fv = 0.9999f - fv;
      u32 tx = z->sx + (u32)(fu * z->sw), ty = z->sy + (u32)(fv * z->sh); if (tx >= ht->w) tx = ht->w - 1; if (ty >= ht->h) ty = ht->h - 1;
      const u8 *p = G + ht->bits + ((size_t)ty * ht->pitch + tx) * 4; s[0] += p[0]; s[1] += p[1]; s[2] += p[2]; }
    for (int c = 0; c < 3; c++) acc[v][u][c] = s[c] / 16; }
  static float tmp[BAR_H][BAR_W][3]; // blur: box radius 2 across, radius 3 down, three times (clamped at the borders)
  for (int pass = 0; pass < 3; pass++) {
    for (int v = 0; v < BAR_H; v++) for (int u = 0; u < BAR_W; u++) for (int c = 0; c < 3; c++) { float s = 0; for (int k = -2; k <= 2; k++) { int x = u + k; x = x < 0 ? 0 : x >= BAR_W ? BAR_W - 1 : x; s += acc[v][x][c]; } tmp[v][u][c] = s / 5; }
    for (int v = 0; v < BAR_H; v++) for (int u = 0; u < BAR_W; u++) for (int c = 0; c < 3; c++) { float s = 0; for (int k = -3; k <= 3; k++) { int y = v + k; y = y < 0 ? 0 : y >= BAR_H ? BAR_H - 1 : y; s += tmp[y][u][c]; } acc[v][u][c] = s / 7; } }
  for (int v = 0; v < BAR_H; v++) for (int u = 0; u < BAR_W; u++) {
    float d = (side == 0 ? (float)(BAR_W - 1 - u) : (float)u) / (BAR_W - 1), k = 0.62f - 0.30f * d; // darker toward the screen's edge
    u32 o = 0xff000000u; for (int c = 0; c < 3; c++) { float x = acc[v][u][c] * k; o |= (u32)(x > 255 ? 255 : x) << (8 * c); } b->px[v * BAR_W + u] = o; }
  b->key = key; b->ok = 1; return 1;
}
#endif

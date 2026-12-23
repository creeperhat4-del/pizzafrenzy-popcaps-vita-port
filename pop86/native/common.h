// native/common.h: helpers for the rewritten (native) functions in native/<game>/*.c.
// A rewritten function replaces a translated one through hooks/<game>.txt ("addr func H_name"); with POP_NATIVE=2 every one is
// checked against the translated version (native_check.c: memory, registers, x87, allocator). See port/PLAN.md, "decompilation".
#pragma once
#include "pop.h"
#include <string.h>

static inline s32 sar_(u32 x, int n) { return (s32)x >> n; }
// x / 255 rounded the way the games' MMX/integer code does it: ((x + 0x80) >> 8) + (x + 0x80), >> 8 (arithmetic shifts, 32-bit wrap)
static inline u32 px_rnd(u32 x) { x += 0x80; return (u32)sar_((u32)sar_(x, 8) + x, 8); }
// packuswb of four signed 16-bit lanes (to 0..255)
static inline u32 px_pack(u64 l) { u32 o = 0; for (int k = 0; k < 4; k++) { s16 v = (s16)(l >> 16 * k); o |= (u32)(v < 0 ? 0 : v > 255 ? 255 : v) << 8 * k; } return o; }
// d + (((s - d) << 4) * f >> 16) per byte (psubsw, psllw 4, pmulhw by the low 16 bits of f, paddsw, packuswb)
static inline u32 px_blend(u32 s, u32 d, u32 f) {
  u32 o = 0; s16 f0 = (s16)f;
  for (int k = 0; k < 4; k++) { int sk = s >> 8 * k & 255, dk = d >> 8 * k & 255; s16 x = (s16)((sk - dk) << 4); s16 m = (s16)(((int)x * f0) >> 16);
    int r = dk + m; o |= (u32)(r < 0 ? 0 : r > 255 ? 255 : r) << 8 * k; }
  return o;
}

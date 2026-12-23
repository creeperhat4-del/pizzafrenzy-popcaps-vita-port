// pop86 runtime: the parts every host shares.
#include "pop.h"
double p_ld80(u32 a) { u64 m = M64(a); u16 e = M16(a + 8); if (!m && !(e & 0x7fff)) return e >> 15 ? -0.0 : 0.0; double v = (e & 0x7fff) == 0x7fff ? (m << 1 ? NAN : INFINITY) : ldexp((double)m, (e & 0x7fff) - 16383 - 63); return e >> 15 ? -v : v; }
void p_st80(u32 a, double v) { u16 s = signbit(v) ? 0x8000 : 0; v = fabs(v); if (v == 0) { M64(a) = 0; M16(a + 8) = s; return; } if (!isfinite(v)) { M64(a) = isnan(v) ? 0xC000000000000000ull : 0x8000000000000000ull; M16(a + 8) = s | 0x7fff; return; }
  int e; double m = frexp(v, &e); M64(a) = (u64)ldexp(m, 64); M16(a + 8) = s | (u16)(e - 1 + 16383); }
void p_fnstenv(cpu_t *c, u32 a) { M32(a) = 0xffff0000u | c->fcw; M32(a + 4) = 0xffff0000u | FSW; M32(a + 8) = 0xffffffffu; for (int i = 12; i < 28; i += 4) M32(a + i) = 0; }
void p_fldenv(cpu_t *c, u32 a) { c->fcw = M16(a); c->fsw = M16(a + 4) & ~0x3800; c->top = M16(a + 4) >> 11 & 7; }
void p_fnsave(cpu_t *c, u32 a) { p_fnstenv(c, a); for (int i = 0; i < 8; i++) p_st80(a + 28 + 10 * i, ST(i)); c->fcw = 0x37f; c->fsw = 0; c->top = 0; }
void p_frstor(cpu_t *c, u32 a) { p_fldenv(c, a); for (int i = 0; i < 8; i++) ST(i) = p_ld80(a + 28 + 10 * i); }
void p_fxam(cpu_t *c) { double v = ST(0); u16 f = isnan(v) ? 0x100 : isinf(v) ? 0x500 : v == 0 ? 0x4000 : 0x400; c->fsw = (c->fsw & ~0x4700) | f | (signbit(v) ? 0x200 : 0); }
void p_fxtract(cpu_t *c) { int e; double m = frexp(ST(0), &e); ST(0) = e - 1; FPUSH(m * 2); }
void p_fprem(cpu_t *c) { double a = ST(0), b = ST(1), q = trunc(a / b); u32 n = fabs(q) < 4e9 ? (u32)fabs(q) : 0; ST(0) = fmod(a, b); c->fsw = (c->fsw & ~0x4700) | (n & 1 ? 0x200 : 0) | (n & 2 ? 0x4000 : 0) | (n & 4 ? 0x100 : 0); }

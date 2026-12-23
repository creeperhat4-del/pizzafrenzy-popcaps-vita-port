// pop86 runtime interface: what the translated code uses. Guest memory: host address = G + guest address (G = 0 in the 32-bit PC check).
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;
typedef struct cpu { u32 eax, ecx, edx, ebx, esp, ebp, esi, edi, fs; s32 top; u16 fcw, fsw; u32 fsw_read; double st[8]; u64 mm[8]; void *host; } cpu_t;
typedef void (*pop_fn)(cpu_t *);
#ifdef POP_FPROF /* Vita function profiler: the running translated function (guest address) and the import being run; a sampler thread counts them */
extern volatile u32 pf_cur; extern const char *volatile pf_imp;
#ifdef __vita__
#define PFS(x) (pf_cur = (x))
#define PFE(x) (pf_cur = (x), pf_imp = 0)
#else /* PC: the screen-writer trace (POP_BBTRACE=1) re-protects pages when the running function changes */
void pf_set(u32 x);
#define PFS(x) pf_set(x)
#define PFE(x) (pf_set(x), pf_imp = 0)
#endif
#else
#define PFS(x) ((void)0)
#define PFE(x) ((void)0)
#endif
typedef struct { u32 addr; pop_fn fn; } pop_ent; 
typedef struct { const char *name; pop_fn fn; } pop_imp;
#ifdef POP_G0
#define G ((u8 *)0)
#else
extern u8 *G;
#endif
typedef u16 __attribute__((aligned(1), may_alias)) u16_; typedef s16 __attribute__((aligned(1), may_alias)) s16_; typedef u32 __attribute__((aligned(1), may_alias)) u32_; typedef u64 __attribute__((aligned(1), may_alias)) u64_;
typedef float __attribute__((aligned(1), may_alias)) f32_; typedef double __attribute__((aligned(1), may_alias)) f64_;
static inline u8 *pop_g(void) { return G; } /* (the translated functions copy it into a local, G_) */
#define M8(a) (*(u8 *)(G + (a)))
#define M16(a) (*(u16_ *)(G + (a)))
#define M32(a) (*(u32_ *)(G + (a)))
#define M64(a) (*(u64_ *)(G + (a)))
#define MF(a) (*(f32_ *)(G + (a)))
#define MD(a) (*(f64_ *)(G + (a)))
#define PAR(r) (!__builtin_parity((u8)(r)))
#define ST(i) c->st[(c->top + (i)) & 7]
#define FPUSH(v) do { double t_ = (v); c->top = (c->top - 1) & 7; c->st[c->top] = t_; } while (0)
#define FPOP c->top = (c->top + 1) & 7
#ifdef POP_G0
#define FSW (c->fsw_read = 1, (u16)((c->fsw & ~0x3800) | c->top << 11))
#else
#define FSW (u16)((c->fsw & ~0x3800) | c->top << 11)
#endif
#define FCMP(x, y) do { double a_ = (x), b_ = (y); c->fsw = (c->fsw & ~0x4700) | (a_ > b_ ? 0 : a_ < b_ ? 0x100 : a_ == b_ ? 0x4000 : 0x4500); } while (0)
#define FCMI(x, y) do { double a_ = (x), b_ = (y); cf = !(a_ >= b_); zf = !(a_ < b_ || a_ > b_); pf = a_ != a_ || b_ != b_; of = sf = 0; } while (0)
void p_dyn(cpu_t *c, u32 addr);   // calls the function at a guest address (or an import)
void p_bad(cpu_t *c, u32 at);     // something not translated was reached
u64 p_tsc(void);
static inline double p_rnd(cpu_t *c, double v) { switch (c->fcw >> 10 & 3) { case 0: return nearbyint(v); case 1: return floor(v); case 2: return ceil(v); default: return trunc(v); } }
static inline s32 p_rnd32(cpu_t *c, double v) { v = p_rnd(c, v); return v > -2147483649.0 && v < 2147483648.0 ? (s32)v : (s32)0x80000000; }
static inline s64 p_rnd64(cpu_t *c, double v) { v = p_rnd(c, v); return v >= -9223372036854775808.0 && v < 9223372036854775808.0 ? (s64)v : (s64)0x8000000000000000ull; }
// fild + fistp of 8 bytes is also a way to copy them: the exact integer is kept beside the double until the slot changes.
static inline void p_fild64(cpu_t *c, u32 a) { s64 v = (s64)M64(a); FPUSH((double)v); c->mm[c->top] = (u64)v; }
static inline void p_fistp64(cpu_t *c, u32 a) { s64 v = (s64)c->mm[c->top]; M64(a) = (u64)((double)v == ST(0) && v ? v : p_rnd64(c, ST(0))); FPOP; }
static inline void p_movs(u32 d, u32 s, u32 n, u32 z) {
  if (d - s >= n || d == s) { memcpy(G + d, G + s, n); return; }
  if (z == 4) for (u32 i = 0; i < n; i += 4) M32(d + i) = M32(s + i); else if (z == 2) for (u32 i = 0; i < n; i += 2) M16(d + i) = M16(s + i); else for (u32 i = 0; i < n; i++) *(volatile u8 *)(G + d + i) = M8(s + i);
}
static inline void p_stos8(u32 d, u32 v, u32 n) { memset(G + d, (int)(v & 255), n); }
static inline void p_stos16(u32 d, u32 v, u32 n) { for (u32 i = 0; i < n; i++) M16(d + 2 * i) = (u16)v; }
static inline void p_stos32(u32 d, u32 v, u32 n) { for (u32 i = 0; i < n; i++) M32(d + 4 * i) = v; }
double p_ld80(u32 a); void p_st80(u32 a, double v);
void p_fldenv(cpu_t *c, u32 a); void p_fnstenv(cpu_t *c, u32 a); void p_frstor(cpu_t *c, u32 a); void p_fnsave(cpu_t *c, u32 a);
void p_fxam(cpu_t *c); void p_fxtract(cpu_t *c); void p_fprem(cpu_t *c);
// MMX
#define LANES(T, n, e) { union { u64 q; T v[n]; } A, B, R; A.q = x; B.q = y; for (int i = 0; i < n; i++) R.v[i] = (T)(e); return R.q; }
#define OP2(name, T, n, e) static inline u64 p_##name(u64 x, u64 y) LANES(T, n, e)
static inline s32 sat_(s32 v, s32 lo, s32 hi) { return v < lo ? lo : v > hi ? hi : v; }
OP2(paddb, u8, 8, A.v[i] + B.v[i]) OP2(paddw, u16, 4, A.v[i] + B.v[i]) OP2(paddd, u32, 2, A.v[i] + B.v[i])
OP2(psubb, u8, 8, A.v[i] - B.v[i]) OP2(psubw, u16, 4, A.v[i] - B.v[i]) OP2(psubd, u32, 2, A.v[i] - B.v[i])
OP2(paddusb, u8, 8, sat_(A.v[i] + B.v[i], 0, 255)) OP2(paddusw, u16, 4, sat_(A.v[i] + B.v[i], 0, 65535)) OP2(paddsw, s16, 4, sat_(A.v[i] + B.v[i], -32768, 32767)) OP2(paddsb, s8, 8, sat_(A.v[i] + B.v[i], -128, 127))
OP2(psubusb, u8, 8, sat_(A.v[i] - B.v[i], 0, 255)) OP2(psubusw, u16, 4, sat_(A.v[i] - B.v[i], 0, 65535)) OP2(psubsw, s16, 4, sat_(A.v[i] - B.v[i], -32768, 32767)) OP2(psubsb, s8, 8, sat_(A.v[i] - B.v[i], -128, 127))
OP2(pmullw, s16, 4, (u32)A.v[i] * (u32)B.v[i]) OP2(pmulhw, s16, 4, (s32)A.v[i] * B.v[i] >> 16) OP2(pmulhuw, u16, 4, (u32)A.v[i] * B.v[i] >> 16)
OP2(pcmpeqb, u8, 8, A.v[i] == B.v[i] ? 255 : 0) OP2(pcmpeqw, u16, 4, A.v[i] == B.v[i] ? 65535 : 0) OP2(pcmpeqd, u32, 2, A.v[i] == B.v[i] ? ~0u : 0) OP2(pcmpgtb, s8, 8, A.v[i] > B.v[i] ? -1 : 0) OP2(pcmpgtw, s16, 4, A.v[i] > B.v[i] ? -1 : 0) OP2(pcmpgtd, s32, 2, A.v[i] > B.v[i] ? -1 : 0)
OP2(punpcklbw, u8, 8, i & 1 ? B.v[i / 2] : A.v[i / 2]) OP2(punpckhbw, u8, 8, i & 1 ? B.v[4 + i / 2] : A.v[4 + i / 2]) OP2(punpcklwd, u16, 4, i & 1 ? B.v[i / 2] : A.v[i / 2]) OP2(punpckhwd, u16, 4, i & 1 ? B.v[2 + i / 2] : A.v[2 + i / 2]) OP2(punpckldq, u32, 2, i ? B.v[0] : A.v[0]) OP2(punpckhdq, u32, 2, i ? B.v[1] : A.v[1])
static inline u64 p_pand(u64 x, u64 y) { return x & y; } static inline u64 p_pandn(u64 x, u64 y) { return ~x & y; } static inline u64 p_por(u64 x, u64 y) { return x | y; } static inline u64 p_pxor(u64 x, u64 y) { return x ^ y; }
static inline u64 p_pmaddwd(u64 x, u64 y) { union { u64 q; s16 v[4]; } A, B; union { u64 q; u32 v[2]; } R; A.q = x; B.q = y; for (int i = 0; i < 2; i++) R.v[i] = (u32)(A.v[2 * i] * B.v[2 * i]) + (u32)(A.v[2 * i + 1] * B.v[2 * i + 1]); return R.q; }
static inline u64 p_packuswb(u64 x, u64 y) { union { u64 q; s16 v[4]; } A, B; union { u64 q; u8 v[8]; } R; A.q = x; B.q = y; for (int i = 0; i < 8; i++) R.v[i] = (u8)sat_(i < 4 ? A.v[i] : B.v[i - 4], 0, 255); return R.q; }
static inline u64 p_packsswb(u64 x, u64 y) { union { u64 q; s16 v[4]; } A, B; union { u64 q; s8 v[8]; } R; A.q = x; B.q = y; for (int i = 0; i < 8; i++) R.v[i] = (s8)sat_(i < 4 ? A.v[i] : B.v[i - 4], -128, 127); return R.q; }
static inline u64 p_packssdw(u64 x, u64 y) { union { u64 q; s32 v[2]; } A, B; union { u64 q; s16 v[4]; } R; A.q = x; B.q = y; for (int i = 0; i < 4; i++) R.v[i] = (s16)sat_(i < 2 ? A.v[i] : B.v[i - 2], -32768, 32767); return R.q; }
OP2(psllw, u16, 4, y > 15 ? 0 : A.v[i] << y) OP2(pslld, u32, 2, y > 31 ? 0 : A.v[i] << y) OP2(psrlw, u16, 4, y > 15 ? 0 : A.v[i] >> y) OP2(psrld, u32, 2, y > 31 ? 0 : A.v[i] >> y) OP2(psraw, s16, 4, A.v[i] >> (y > 15 ? 15 : y)) OP2(psrad, s32, 2, A.v[i] >> (y > 31 ? 31 : y))
static inline u64 p_psllq(u64 x, u64 y) { return y > 63 ? 0 : x << y; } static inline u64 p_psrlq(u64 x, u64 y) { return y > 63 ? 0 : x >> y; }
extern const u32 pop_base, pop_size, pop_entry, pop_nfuncs, pop_stamp, pop_nimports; extern const pop_ent pop_tab[]; extern const pop_imp pop_imports[];

// parts of functions replaced by native code (hooks.c). pop_native: 0 off, 1 on, 2 both run and every result is compared
extern int pop_native; void hook_begin(cpu_t *c, pop_fn h, const char *name); void hook_end(cpu_t *c);
extern u32 nc_live; /* a native sets which of eax 1, ecx 2, edx 4 it returns (default all): NC_VOID() for none */
#define NC_VOID() (nc_live = 0)
extern u32 nc_mm; /* which MMX registers the check compares (default all); NC_MM_DEAD() for none: a whole function that ends with emms
   leaves nothing in them a caller may use (Windows x86 calling convention) */
#define NC_MM_DEAD() (nc_mm = 0)
void nc_check(cpu_t *c, pop_fn native, pop_fn translated, const char *name); // a whole function replaced: both run, compared (native_check.c, PC)

// C++ exceptions: a function with try blocks runs inside p_try; the runtime's jump behind the catch block (p_continue) drops the host's frames down to it
void p_try(cpu_t *c, pop_fn body); void p_continue(cpu_t *c, u32 to);
#define P_PUSHAL() do { u32 s_ = esp; esp -= 32; M32(esp + 28) = eax; M32(esp + 24) = ecx; M32(esp + 20) = edx; M32(esp + 16) = ebx; M32(esp + 12) = s_; M32(esp + 8) = ebp; M32(esp + 4) = esi; M32(esp) = edi; } while (0)
#define P_POPAL() do { edi = M32(esp); esi = M32(esp + 4); ebp = M32(esp + 8); ebx = M32(esp + 16); edx = M32(esp + 20); ecx = M32(esp + 24); eax = M32(esp + 28); esp += 32; } while (0)

// win32.c: the Windows functions a translated PopCap-era game calls. Guest memory is one block (as on the Vita). Files: the game's folder is read
// only; what the game writes goes to the save folder. Handlers read their arguments from the guest stack and remove them (stdcall).
#define _GNU_SOURCE
#include "pop.h"
#include "pop_funcs.h"
#include <ctype.h>
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include "host.h"
u8 *G; static const char *g_dir, *g_save; static cpu_t *g_cpu; int g_trace;
#ifdef __vita__
#ifndef MEM_MB
#define MEM_MB 112
#endif
#else
#define MEM_MB 192
#endif
enum { MEM = MEM_MB << 20, TEB = 0x10000, STACK_LO = 0x100000, STACK_HI = 0x300000, HEAP = 0x1000000 };
#define ARG(i) M32(c->esp + 4 + 4 * (i))
#define RET(v, n) do { u32 r_ = (u32)(v); c->eax = r_; c->esp += 4 + 4 * (n); return; } while (0)
#ifdef POP_FPROF
#define PF_IMP_RUN(n, x) do { const char *o_ = pf_imp; pf_imp = n; x; pf_imp = o_; } while (0)
#else
#define PF_IMP_RUN(n, x) x
#endif
#define W(name) static void J_##name(cpu_t *c); void I_##name(cpu_t *c) { if (g_trace > 2) lg("[imp] " #name " from %08x\n", M32(c->esp)); PF_IMP_RUN(#name, J_##name(c)); } static void J_##name(cpu_t *c)
void threads_run(void); int thread_inside(void); void thread_stop(void); void th_sleep(u32 ms);
#define STR(a) ((char *)(G + (a)))
#include <malloc.h>
static unsigned heap_kb(void) {
#ifdef __vita__
  return (unsigned)(mallinfo().uordblks >> 10);
#else
  return (unsigned)(mallinfo2().uordblks >> 10);
#endif
}
static void lg(const char *f, ...) { va_list a; va_start(a, f); vfprintf(stderr, f, a); va_end(a); fflush(stderr); }
void die(cpu_t *c, const char *f, ...) { va_list a; va_start(a, f); fprintf(stderr, "STOP: "); vfprintf(stderr, f, a); va_end(a); fprintf(stderr, "\n  esp %08x, stack:", c->esp); for (int i = 0, k = 0; i < 400 && k < 14; i++) { u32 v = M32(c->esp + 4 * i); if (v >= pop_base + 0x1000 && v < pop_base + 0x1000 + 0xa0000) fprintf(stderr, " %08x", v), k++; } fputc('\n', stderr); host_end(); exit(3); }
void p_bad(cpu_t *c, u32 at) { die(c, "not translated: %08x", at); }
u64 p_tsc(void) { return host_us() * 1000; }
// ---- calls by address
static void com_call(cpu_t *c, u32 k); static void bass_call(cpu_t *c, u32 k); static u32 bass_addr(const char *s); static void extra_call(cpu_t *c, u32 k); static void j2k_call(cpu_t *c, u32 k); static u32 j2k_addr(const char *s);
void p_dyn(cpu_t *c, u32 a) {
  if (a >= 0xF0000000u) { u32 k = (a - 0xF0000000u) / 4; if (k < pop_nimports) { pop_imports[k].fn(c); return; } if (a >= 0xF4000000u) { j2k_call(c, (a - 0xF4000000u) / 4); return; } if (a >= 0xF3000000u) { extra_call(c, (a - 0xF3000000u) / 4); return; } if (a >= 0xF2000000u) { bass_call(c, (a - 0xF2000000u) / 4); return; } if (a >= 0xF1000000u) { com_call(c, a - 0xF1000000u); return; } }
  static struct { u32 a; pop_fn f; } dc[4096]; u32 h = (a ^ a >> 12) & 4095; if (dc[h].a == a && dc[h].f) { dc[h].f(c); return; }
  int lo = 0, hi = (int)pop_nfuncs - 1; while (lo <= hi) { int m = (lo + hi) / 2; u32 v = pop_tab[m].addr; if (v == a) { dc[h].a = a; dc[h].f = pop_tab[m].fn; pop_tab[m].fn(c); return; } if (v < a) lo = m + 1; else hi = m - 1; }
  die(c, "call of %08x: no function there", a);
}
static u32 guest(cpu_t *c, u32 fn, int n, ...) { u32 save = c->esp; va_list a; va_start(a, n); c->esp -= 4 * n + 4; M32(c->esp) = 0xdead0000; for (int i = 0; i < n; i++) M32(c->esp + 4 + 4 * i) = va_arg(a, u32); va_end(a); p_dyn(c, fn); c->esp = save; return c->eax; }
// ---- memory: size classes, a header of 16 bytes
static u32 brk_ = HEAP, freel[128]; static u32 used;
static int cls(u32 n) { if (n < 64) n = 64; int b = 31 - __builtin_clz(n); u32 q = (n - (1u << b) + (1u << (b - 2)) - 1) >> (b - 2); return b * 4 + (int)q; }
static u32 csize(int k) { return (1u << (k >> 2)) + (u32)(k & 3) * (1u << ((k >> 2) - 2)); }
// blocks of 64 KB and more: a free list sorted by address; neighbours merge, a bigger block is split, the end gives memory back
static struct { u32 a, n; } LF[4096]; static int nlf; static u32 brk_top;
u32 pop_mem_size = MEM; /* (native_check.c: the guest allocator's state, saved and put back around a check) */
u32 alloc_snap_size = sizeof brk_ + sizeof freel + sizeof used + sizeof LF + sizeof nlf + sizeof brk_top;
void alloc_snap(int save, void *buf) { u8 *b = buf; void *v[6] = {&brk_, freel, &used, LF, &nlf, &brk_top}; size_t n[6] = {sizeof brk_, sizeof freel, sizeof used, sizeof LF, sizeof nlf, sizeof brk_top}; for (int k = 0; k < 6; k++) { if (save) memcpy(b, v[k], n[k]); else memcpy(v[k], b, n[k]); b += n[k]; } }
static void lf_put(u32 a, u32 n) { int i = 0; while (i < nlf && LF[i].a < a) i++;
  if (i > 0 && LF[i - 1].a + LF[i - 1].n == a) { LF[i - 1].n += n; if (i < nlf && LF[i - 1].a + LF[i - 1].n == LF[i].a) { LF[i - 1].n += LF[i].n; memmove(&LF[i], &LF[i + 1], sizeof LF[0] * (size_t)(nlf - i - 1)); nlf--; } i--; }
  else if (i < nlf && a + n == LF[i].a) { LF[i].a = a; LF[i].n += n; }
  else { if (nlf == 4096) { lg("guest memory: free list full\n"); return; } memmove(&LF[i + 1], &LF[i], sizeof LF[0] * (size_t)(nlf - i)); LF[i].a = a; LF[i].n = n; nlf++; }
  if (LF[i].a + LF[i].n == brk_) { brk_ = LF[i].a; memmove(&LF[i], &LF[i + 1], sizeof LF[0] * (size_t)(nlf - i - 1)); nlf--; } }
u32 pop_galloc_n; // (counted: native/pizza/sound.c test)
u32 galloc(u32 n) { pop_galloc_n++;
  if (n + 16 >= 65536) { u32 s = (n + 16 + 4095) & ~4095u, p = 0; int b = -1; for (int i = 0; i < nlf; i++) if (LF[i].n >= s && (b < 0 || LF[i].n < LF[b].n)) b = i;
    if (b >= 0) { p = LF[b].a; if (LF[b].n - s >= 65536) { LF[b].a += s; LF[b].n -= s; } else { s = LF[b].n; memmove(&LF[b], &LF[b + 1], sizeof LF[0] * (size_t)(nlf - b - 1)); nlf--; } }
    else { p = brk_; brk_ += s; if (brk_ > MEM) { lg("out of guest memory (%u)\n", n); exit(4); } if (brk_ > brk_top) brk_top = brk_; }
    M32(p) = n; M32(p + 4) = 255; M32(p + 8) = 0x706f70; M32(p + 12) = s; used += s; return p + 16; }
  int k = cls(n + 16); u32 s = (csize(k) + 15) & ~15u, p = freel[k]; if (p) freel[k] = M32(p); else { p = brk_; brk_ += s; if (brk_ > MEM) { lg("out of guest memory (%u)\n", n); exit(4); } if (brk_ > brk_top) brk_top = brk_; } M32(p) = n; M32(p + 4) = (u32)k; M32(p + 8) = 0x706f70; used += s; return p + 16; }
void gfree(u32 a) { if (!a) return; u32 p = a - 16; if (M32(p + 8) != 0x706f70) { lg("free of a wrong address %08x\n", a); return; } int k = (int)M32(p + 4); M32(p + 8) = 0;
  if (k == 255) { u32 s = M32(p + 12); used -= s; lf_put(p, s); return; } M32(p) = freel[k]; freel[k] = p; used -= (csize(k) + 15) & ~15u; }
static u32 gsize(u32 a) { return M32(a - 16); }
static u32 err_; 
W(HeapCreate) { RET(0x1000, 3); } W(HeapDestroy) { RET(1, 1); } W(GetLastError) { RET(err_, 0); }
W(HeapAlloc) { u32 n = ARG(2), f = ARG(1), p = galloc(n); if (f & 8) memset(G + p, 0, n); RET(p, 3); }
W(HeapFree) { gfree(ARG(2)); RET(1, 3); } W(HeapSize) { RET(gsize(ARG(2)), 3); }
W(HeapReAlloc) { u32 a = ARG(2), n = ARG(3), o = gsize(a), p = galloc(n); memcpy(G + p, G + a, o < n ? o : n); if (ARG(1) & 8 && n > o) memset(G + p + o, 0, n - o); gfree(a); RET(p, 4); }
W(VirtualAlloc) { u32 a = ARG(0), n = ARG(1); if (a) RET(a, 4); n = (n + 0xffff) & ~0xffffu; a = (brk_ + 0xffff) & ~0xffffu; brk_ = a + n; if (brk_ > MEM) RET(0, 4); if (brk_ > brk_top) brk_top = brk_; memset(G + a, 0, n); RET(a, 4); }
W(VirtualFree) { RET(1, 3); } W(VirtualProtect) { if (ARG(3)) M32(ARG(3)) = 4; RET(1, 4); }
W(VirtualQuery) { u32 b = ARG(1), a = ARG(0) & ~0xfffu; memset(G + b, 0, 28); M32(b) = a; M32(b + 4) = a >= pop_base && a < pop_base + pop_size ? pop_base : a; M32(b + 8) = 4; M32(b + 12) = 0x1000; M32(b + 16) = 0x1000; M32(b + 20) = 4; M32(b + 24) = 0x20000; RET(28, 3); }
W(IsBadReadPtr) { RET(!ARG(0) || ARG(0) >= MEM, 2); } W(IsBadWritePtr) { RET(!ARG(0) || ARG(0) >= MEM, 2); } W(IsBadCodePtr) { RET(!ARG(0), 1); }
// ---- files
int game_file_patch(const char *path) __attribute__((weak)); void game_file_read(int id, u32 off, u8 *d, u32 n) __attribute__((weak));
typedef struct { int kind; FILE *f; DIR *d; char pat[128], dir[512]; u8 *cb; u32 ro, pos, coff, clen, size; int patch, wr; } hnd; static void sv_poke(void); /* (win_reg.h: a save backup follows a file the game wrote) */ static hnd H[256]; // ro: read-only file, read through cb (own cache: newlib's fseek drops its buffer, each seek = a system call on the Vita)
static int hnew(void) { for (int i = 1; i < 256; i++) if (!H[i].kind) { memset(&H[i], 0, sizeof H[i]); return i; } return 0; }
static char cwd_[300] = "";
static int find_ci(const char *root, const char *rel, char *out, size_t n) { // the path whatever its upper and lower case
  snprintf(out, n, "%s", root); char t[512]; snprintf(t, sizeof t, "%s", rel); for (char *p = strtok(t, "/"); p; p = strtok(0, "/")) { if (!strcmp(p, ".")) continue; size_t l = strlen(out); snprintf(out + l, n - l, "/%s", p); struct stat st; if (!stat(out, &st)) continue; out[l] = 0; DIR *d = opendir(out); int hit = 0; if (d) { struct dirent *e; while ((e = readdir(d))) if (!strcasecmp(e->d_name, p)) { snprintf(out + l, n - l, "/%s", e->d_name); hit = 1; break; } closedir(d); } if (!hit) return 0; } return 1; }
static void relpath(const char *w, char *o, size_t n) { char t[512]; if (w[0] && w[1] == ':') { w += 2; while (*w == '\\' || *w == '/') w++; if (!strncasecmp(w, "game", 4) && (w[4] == '\\' || w[4] == '/' || !w[4])) w += w[4] ? 5 : 4; snprintf(t, sizeof t, "%s", w); } else snprintf(t, sizeof t, "%s%s%s", cwd_, *cwd_ ? "/" : "", w); size_t k = 0; for (char *p = t; *p && k + 1 < n; p++) { char ch = *p == '\\' ? '/' : *p; if (ch == '/' && (k == 0 || o[k - 1] == '/')) continue; o[k++] = ch; } o[k] = 0; }
FILE *pop_open_game(const char *rel) { char p[1024]; return find_ci(g_dir, rel, p, sizeof p) ? fopen(p, "rb") : 0; } // (a file of the game's folder, for natives)
static FILE *openw(const char *w, int wr, int create) { char r[512], p[1024]; relpath(w, r, sizeof r); if (find_ci(g_save, r, p, sizeof p)) { FILE *f = fopen(p, wr ? (create == 2 ? "w+b" : "r+b") : "rb"); if (f) return f; } if (!wr) return find_ci(g_dir, r, p, sizeof p) ? fopen(p, "rb") : 0; if (!create) return 0;
  for (char *q = r; *q; q++) if (*q == '/') { *q = 0; snprintf(p, sizeof p, "%s/%s", g_save, r); mkdir(p, 0755); *q = '/'; } snprintf(p, sizeof p, "%s/%s", g_save, r); return fopen(p, "w+b"); }
W(CreateFileA) { const char *w = STR(ARG(0)); u32 acc = ARG(1), disp = ARG(4); int wr = (acc & 0x40000000) != 0; FILE *f = openw(w, wr, disp == 2 || disp == 1 ? 2 : disp == 4 ? 1 : 0); struct stat st; if (f && !fstat(fileno(f), &st) && S_ISDIR(st.st_mode)) { fclose(f); f = 0; } if (g_trace || !f) lg("[file] %s %s%s\n", wr ? "write" : "read", w, f ? "" : ": not there"); if (!f) { err_ = 2; RET(-1, 7); } int h = hnew(); H[h].kind = 1; H[h].f = f; H[h].patch = 0; H[h].wr = wr; if (!wr && !getenv("POP_NOFCACHE")) { H[h].ro = 1; H[h].size = (u32)st.st_size; H[h].patch = game_file_patch ? game_file_patch(w) : 0; } err_ = 0; RET(0x100 + h * 4, 7); }
static hnd *hd(u32 h) { h -= 0x100; return h / 4 < 256 && H[h / 4].kind ? &H[h / 4] : 0; }
#define FCB 65536u
static u32 ro_read(hnd *h, u8 *d, u32 n) { u32 got = 0; // read-only files: copy from the cache; big reads go straight to the file
  while (n) { if (h->pos >= h->coff && h->pos < h->coff + h->clen) { u32 k = h->coff + h->clen - h->pos; if (k > n) k = n; memcpy(d, h->cb + (h->pos - h->coff), k); d += k; n -= k; got += k; h->pos += k; continue; }
    if (n >= FCB) { fseek(h->f, (long)h->pos, SEEK_SET); u32 k = (u32)fread(d, 1, n, h->f); got += k; h->pos += k; break; }
    if (!h->cb && h->size && h->size <= (16u << 20) && (h->cb = malloc(h->size))) { fseek(h->f, 0, SEEK_SET); h->coff = 0; h->clen = (u32)fread(h->cb, 1, h->size, h->f); h->ro = 2; if (h->pos >= h->clen) break; continue; } // files up to 16 MB: read whole, once (ro 2 = whole file in cb)
    if (h->ro == 2) break; // whole file in cb: past its end
    if (!h->cb && !(h->cb = malloc(FCB))) { h->ro = 0; fseek(h->f, (long)h->pos, SEEK_SET); return got + (u32)fread(d, 1, n, h->f); }
    h->coff = h->pos & ~(FCB - 1); fseek(h->f, (long)h->coff, SEEK_SET); h->clen = (u32)fread(h->cb, 1, FCB, h->f); if (h->pos >= h->coff + h->clen) break; }
  return got; }
// game_file_patch(path) (weak, native/<game>/): a non-zero id = bytes of this read-only file are changed as they are read, by
// game_file_read(id, file offset, data, n) (same length: e.g. a game's text worded for the controller; Pizza Frenzy: native/pizza/text.c)
W(ReadFile) { hnd *h = hd(ARG(0)); u64 t0_ = host_tick(); u32 p0_ = h ? h->pos : 0; u32 n = h && h->f ? h->ro ? ro_read(h, G + ARG(1), ARG(2)) : (u32)fread(G + ARG(1), 1, ARG(2), h->f) : 0; if (h && h->ro && h->patch && game_file_read) game_file_read(h->patch, p0_, G + ARG(1), n); pop_st[8]++; pop_st[9] += host_tick() - t0_; if (ARG(3)) M32(ARG(3)) = n; RET(h != 0, 5); }
W(WriteFile) { hnd *h = hd(ARG(0)); u32 n = ARG(2); if (h && h->f) { fflush(h->f); n = (u32)fwrite(G + ARG(1), 1, n, h->f); } else lg("%.*s", (int)n, STR(ARG(1))); if (ARG(3)) M32(ARG(3)) = n; RET(1, 5); }
W(SetFilePointer) { hnd *h = hd(ARG(0)); if (!h || !h->f) { err_ = 6; RET(-1, 4); } u64 t0_ = host_tick(); u32 fp_; if (h->ro) { s64 q = (s64)(s32)ARG(1) + (ARG(3) == 0 ? 0 : ARG(3) == 1 ? (s64)h->pos : (s64)h->size); if (q >= 0) h->pos = (u32)q; fp_ = h->pos; } else { fseek(h->f, (s32)ARG(1), ARG(3) == 0 ? SEEK_SET : ARG(3) == 1 ? SEEK_CUR : SEEK_END); fp_ = (u32)ftell(h->f); } err_ = 0; pop_st[10]++; pop_st[11] += host_tick() - t0_; RET(fp_, 4); } // (ro: a negative result keeps the old position, as fseek did; the high dword (ARG(2)) is ignored, as before)
W(CloseHandle) { hnd *h = hd(ARG(0)); if (h) { if (h->f) { fclose(h->f); if (h->kind == 1 && h->wr) sv_poke(); } /* (a file the game wrote: a save backup follows) */ free(h->cb); h->cb = 0; if (h->d) closedir(h->d); h->kind = 0; } RET(1, 1); }
W(FlushFileBuffers) { RET(1, 1); } W(SetEndOfFile) { hnd *h = hd(ARG(0)); if (h && h->f) { fflush(h->f); if (ftruncate(fileno(h->f), ftell(h->f))) {} } RET(1, 1); } W(GetFileType) { RET(hd(ARG(0)) ? 1 : 2, 1); }
static int nextf(hnd *h, u32 o) { struct dirent *e; while ((e = readdir(h->d))) { const char *s = e->d_name, *p = h->pat; if (s[0] == '.') continue; const char *star = 0, *ss = 0; int ok = 1; while (*s) { if (*p == '*') { star = p++; ss = s; } else if (*p == '?' || tolower(*p) == tolower(*s)) { p++; s++; } else if (star) { p = star + 1; s = ++ss; } else { ok = 0; break; } } while (*p == '*') p++; if (!ok || (*p && strcmp(h->pat, "*.*"))) continue; char f[800]; snprintf(f, sizeof f, "%s/%s", h->dir, e->d_name); struct stat st; if (stat(f, &st)) continue; memset(G + o, 0, 320); M32(o) = S_ISDIR(st.st_mode) ? 16 : 128; M32(o + 32) = (u32)st.st_size; snprintf(STR(o + 44), 260, "%s", e->d_name); return 1; } return 0; }
W(FindFirstFileA) { char r[512], p[1024]; if (g_trace) lg("[find] %s\n", STR(ARG(0))); relpath(STR(ARG(0)), r, sizeof r); char *s = strrchr(r, '/'); int h = hnew(); snprintf(H[h].pat, 128, "%s", s ? s + 1 : r); if (s) *s = 0; else r[0] = 0; if (find_ci(g_dir, r, p, sizeof p) && (H[h].d = opendir(p))) { H[h].kind = 2; snprintf(H[h].dir, 512, "%s", p); if (nextf(&H[h], ARG(1))) RET(0x100 + h * 4, 2); closedir(H[h].d); H[h].kind = 0; } err_ = 2; RET(-1, 2); }
W(FindClose) { hnd *h = hd(ARG(0)); if (h) { if (h->d) closedir(h->d); h->kind = 0; } RET(1, 1); } W(SetCurrentDirectoryA) { char r[300]; relpath(STR(ARG(0)), r, sizeof r); snprintf(cwd_, sizeof cwd_, "%s", r); RET(1, 1); }
W(SetHandleCount) { RET(ARG(0), 1); } W(GetStdHandle) { RET(0xfff0 + (ARG(0) & 15), 1); } W(SetStdHandle) { RET(1, 2); }
// ---- process, time
W(GetModuleHandleA) { RET(!ARG(0) ? pop_base : 0x70000000, 1); } W(GetModuleFileNameA) { strcpy(STR(ARG(1)), "C:\\game\\Game.exe"); RET(16, 3); }
static u32 cmdl, envs; W(GetCommandLineA) { if (!cmdl) { cmdl = galloc(64); strcpy(STR(cmdl), "\"C:\\game\\Game.exe\""); } RET(cmdl, 0); }
W(GetEnvironmentStrings) { if (!envs) { envs = galloc(16); memset(G + envs, 0, 16); } RET(envs, 0); } W(GetEnvironmentStringsW) { err_ = 120; RET(0, 0); } W(FreeEnvironmentStringsA) { RET(1, 1); } W(FreeEnvironmentStringsW) { RET(1, 1); } W(SetEnvironmentVariableA) { RET(1, 2); }
W(GetStartupInfoA) { memset(G + ARG(0), 0, 68); M32(ARG(0)) = 68; M32(ARG(0) + 48) = 1; RET(0, 1); } W(GetVersionExA) { u32 p = ARG(0); M32(p + 4) = 5; M32(p + 8) = 1; M32(p + 12) = 2600; M32(p + 16) = 2; M8(p + 20) = 0; RET(1, 1); }
W(GetSystemInfo) { u32 p = ARG(0); memset(G + p, 0, 36); M32(p + 4) = 4096; M32(p + 8) = 0x10000; M32(p + 12) = 0x7ffeffff; M32(p + 20) = 1; M32(p + 24) = 586; M32(p + 28) = 0x10000; RET(0, 1); }
W(GetCurrentProcessId) { RET(2, 0); } W(GetCurrentProcess) { RET(-1, 0); } W(ExitProcess) { pop_end("the game ended"); } W(TerminateProcess) { die(c, "TerminateProcess"); }
W(GetTickCount) { RET(host_us() / 1000 + 100000, 0); } W(timeGetTime) { RET(host_us() / 1000 + 100000, 0); } /* (both: cheap; the spin around them shows as polling only inside PeekMessage) */ W(Sleep) { if (ARG(0)) th_sleep(ARG(0)); else threads_run(); RET(0, 1); }
volatile int pop_polling; static u64 qpc_n[2]; W(QueryPerformanceCounter) { qpc_n[pop_polling]++; M64(ARG(0)) = host_us(); RET(1, 1); } W(QueryPerformanceFrequency) { M64(ARG(0)) = 1000000; RET(1, 1); } W(GetSystemTimeAsFileTime) { M64(ARG(0)) = ((u64)host_wall() + 11644473600ull) * 10000000ull; RET(0, 1); }
W(FileTimeToLocalFileTime) { M64(ARG(1)) = M64(ARG(0)); RET(1, 2); } W(FileTimeToSystemTime) { memset(G + ARG(1), 0, 16); M16(ARG(1)) = 2005; M16(ARG(1) + 2) = 7; M16(ARG(1) + 6) = 18; RET(1, 2); } W(GetTimeZoneInformation) { memset(G + ARG(0), 0, 172); RET(0, 1); }
W(InterlockedExchange) { u32 o = M32(ARG(0)); M32(ARG(0)) = ARG(1); RET(o, 2); } W(OutputDebugStringA) { lg("[game] %s\n", STR(ARG(0))); RET(0, 1); } W(SetUnhandledExceptionFilter) { RET(0, 1); } W(UnhandledExceptionFilter) { die(c, "unhandled exception"); }
W(RtlUnwind) { // (frame, address, record, value): the handlers down to the frame clean up and are removed
  u32 to = ARG(0), rec = ARG(2), sp = c->esp; c->esp = (c->esp - 1024) & ~15u; if (!rec) { rec = c->esp + 64; memset(G + rec, 0, 80); M32(rec) = 0xC0000027; } M32(rec + 4) |= to ? 2 : 6;
  for (u32 f = M32(c->fs); f != ~0u && f && f != to; ) { u32 nx = M32(f), sv[4] = {c->ebx, c->esi, c->edi, c->ebp}; guest(c, M32(f + 4), 4, rec, f, c->esp + 160, c->esp + 32); c->ebx = sv[0]; c->esi = sv[1]; c->edi = sv[2]; c->ebp = sv[3]; M32(c->fs) = nx; f = nx; }
  c->esp = sp; RET(ARG(3), 4); }
#include <setjmp.h>
typedef struct trya { struct trya *up; u32 esp; jmp_buf j; } trya; static trya *tries; static u32 go_on;
void p_try(cpu_t *c, pop_fn body) {
#ifdef __arm__
  __asm__ volatile("" ::: "d8", "d9", "d10", "d11", "d12", "d13", "d14", "d15"); // newlib's setjmp does not keep these; so this function saves them for its caller
#endif
  trya t; t.up = tries; t.esp = c->esp; tries = &t; if (!setjmp(t.j)) body(c); else p_dyn(c, go_on); tries = t.up; }
void p_continue(cpu_t *c, u32 to) { u32 at = c->ebp; trya *t = tries; while (t && t->esp <= at - 12) t = t->up; if (!t) die(c, "no function to continue in at %08x", to); tries = t; go_on = to; longjmp(t->j, 1); }
// handlers are asked from the newest to the oldest; the one that catches does not come back
W(RaiseException) {
  u32 k = ARG(0), fl = ARG(1), na = ARG(2), p = ARG(3), ret = M32(c->esp); char n[80] = "?"; if (k == 0xE06D7363 && p) { u32 t = M32(p + 8), a = t ? M32(t + 12) : 0, e = a ? M32(a + 4) : 0, d = e ? M32(e + 4) : 0; if (d && d < MEM) snprintf(n, sizeof n, "%s", STR(d + 8)); } if (g_trace) lg("[throw] %08x %s\n", k, n);
  u32 sp = c->esp; c->esp = (c->esp - 80 - 716 - 16) & ~15u; u32 rec = c->esp, ctx = rec + 80; memset(G + rec, 0, 80 + 716); M32(rec) = k; M32(rec + 4) = fl & 1; M32(rec + 12) = ret; if (na > 15) na = 15; M32(rec + 16) = na; for (u32 i = 0; i < na; i++) M32(rec + 20 + 4 * i) = M32(p + 4 * i); M32(ctx) = 0x10007; M32(ctx + 0xb4) = c->ebp; M32(ctx + 0xb8) = ret; M32(ctx + 0xc4) = sp;
  for (u32 f = M32(c->fs); f != ~0u && f; f = M32(f)) { u32 sv[4] = {c->ebx, c->esi, c->edi, c->ebp}, r = guest(c, M32(f + 4), 4, rec, f, ctx, 0); c->ebx = sv[0]; c->esi = sv[1]; c->edi = sv[2]; c->ebp = sv[3]; if (!r) { c->esp = sp; RET(0, 4); } }
  die(c, "exception %08x %s: nobody caught it", k, n);
}

// ---- libraries, resources
W(LoadLibraryA) { const char *s = STR(ARG(0)); lg("LoadLibrary %s\n", s); RET(strcasestr(s, "ddraw") ? 0x71000000 : strcasestr(s, "bass") ? 0x72000000 : strcasestr(s, "version") ? 0x73000000 : strcasestr(s, "dsound") ? 0x74000000 : strcasestr(s, "j2k") ? 0x75000000 : 0, 1); } W(FreeLibrary) { RET(1, 1); }
static u32 proc_addr(const char *s);
W(GetProcAddress) { const char *s = ARG(1) < 0x10000 ? "(ordinal)" : STR(ARG(1)); if (!strcmp(s, "DirectDrawCreate")) RET(0xF1000000, 2); if (!strcmp(s, "DirectDrawCreateEx")) RET(0xF1000004, 2); if (ARG(0) == 0x72000000) RET(bass_addr(s), 2); if (ARG(0) == 0x75000000) RET(j2k_addr(s), 2); u32 a = proc_addr(s); if (!a) lg("GetProcAddress %s: no\n", s); RET(a, 2); }
static u32 resdir(u32 d, u32 id) { u32 n = M16(d + 12) + M16(d + 14); for (u32 i = 0; i < n; i++) { u32 e = d + 16 + 8 * i; if (id == ~0u || M32(e) == id) return M32(e + 4); } return 0; }
static u32 rsrc(void) { u32 pe = M32(pop_base + 60); return pop_base + M32(pop_base + pe + 24 + 96 + 16); }
W(FindResourceA) { u32 b = rsrc(), t = resdir(b, ARG(2)), n = t ? resdir(b + (t & 0x7fffffff), ARG(1)) : 0, l = n ? resdir(b + (n & 0x7fffffff), ~0u) : 0; if (!l) lg("resource %x/%x: none\n", ARG(2), ARG(1)); RET(l ? b + l : 0, 3); }
W(LoadResource) { RET(ARG(1) ? pop_base + M32(ARG(1)) : 0, 2); } W(LockResource) { RET(ARG(0), 1); } W(SizeofResource) { RET(M32(ARG(1) + 4), 2); }
// ---- text
W(GetACP) { RET(1252, 0); } W(GetOEMCP) { RET(437, 0); } W(GetCPInfo) { memset(G + ARG(1), 0, 18); M32(ARG(1)) = 1; M8(ARG(1) + 4) = '?'; RET(1, 2); }
static u16 ctype1(u32 ch) { if (ch > 255) return 0; u16 r = 0; if (isupper(ch)) r |= 1; if (islower(ch)) r |= 2; if (isdigit(ch)) r |= 4; if (isspace(ch)) r |= 8; if (ispunct(ch)) r |= 16; if (iscntrl(ch)) r |= 32; if (ch == ' ' || ch == 9) r |= 64; if (isxdigit(ch)) r |= 128; if (isalpha(ch)) r |= 256; return r; }
W(GetStringTypeA) { u32 n = ARG(3); if (n == ~0u) n = strlen(STR(ARG(2))) + 1; for (u32 i = 0; i < n; i++) M16(ARG(4) + 2 * i) = ARG(1) == 1 ? ctype1(M8(ARG(2) + i)) : 0; RET(1, 5); }
static u32 wlen(u32 a) { u32 n = 0; while (M16(a + 2 * n)) n++; return n; }
W(GetStringTypeW) { u32 n = ARG(2); if (n == ~0u) n = wlen(ARG(1)) + 1; for (u32 i = 0; i < n; i++) M16(ARG(3) + 2 * i) = ARG(0) == 1 ? ctype1(M16(ARG(1) + 2 * i)) : 0; RET(1, 4); }
W(LCMapStringA) { u32 f = ARG(1), n = ARG(3); if (n == ~0u) n = strlen(STR(ARG(2))) + 1; if (ARG(5)) for (u32 i = 0; i < n && i < ARG(5); i++) { u8 ch = M8(ARG(2) + i); M8(ARG(4) + i) = (u8)(f & 0x100 ? tolower(ch) : f & 0x200 ? toupper(ch) : ch); } RET(n, 6); }
W(LCMapStringW) { u32 f = ARG(1), n = ARG(3); if (n == ~0u) n = wlen(ARG(2)) + 1; if (ARG(5)) for (u32 i = 0; i < n && i < ARG(5); i++) { u16 ch = M16(ARG(2) + 2 * i); if (ch < 128) ch = (u16)(f & 0x100 ? tolower(ch) : f & 0x200 ? toupper(ch) : ch); M16(ARG(4) + 2 * i) = ch; } RET(n, 6); }
W(MultiByteToWideChar) { u32 n = ARG(3); if (n == ~0u) n = strlen(STR(ARG(2))) + 1; if (ARG(5)) { if (n > ARG(5)) n = ARG(5); for (u32 i = 0; i < n; i++) M16(ARG(4) + 2 * i) = M8(ARG(2) + i); } RET(n, 6); }
W(WideCharToMultiByte) { u32 n = ARG(3); if (n == ~0u) n = wlen(ARG(2)) + 1; if (ARG(5)) { if (n > ARG(5)) n = ARG(5); for (u32 i = 0; i < n; i++) { u16 ch = M16(ARG(2) + 2 * i); M8(ARG(4) + i) = (u8)(ch > 255 ? '?' : ch); } } RET(n, 8); }
W(CompareStringA) { u32 a = ARG(3), b = ARG(5); int r = ARG(1) & 1 ? strcasecmp(STR(ARG(2)), STR(ARG(4))) : strcmp(STR(ARG(2)), STR(ARG(4))); if ((s32)a > 0 && (s32)b > 0) { u32 m = a < b ? a : b; r = ARG(1) & 1 ? strncasecmp(STR(ARG(2)), STR(ARG(4)), m) : strncmp(STR(ARG(2)), STR(ARG(4)), m); if (!r) r = (int)a - (int)b; } RET(r < 0 ? 1 : r ? 3 : 2, 6); } W(CompareStringW) { RET(2, 6); }
// one locale, English (United States); LOCALE_RETURN_NUMBER (0x20000000) gives the number as a DWORD
W(GetLocaleInfoA) { u32 t = ARG(1) & 0xffff; static const struct { u32 t; const char *v; } L[] = { {1, "0409"}, {2, "English (United States)"}, {3, "ENU"}, {4, "English"}, {5, "1"}, {6, "United States"},
    {7, "USA"}, {8, "United States"}, {0xb, "437"}, {0xe, "."}, {0xf, ","}, {0x14, "$"}, {0x1001, "English"}, {0x1002, "United States"}, {0x1004, "1252"}, {0x59, "en"}, {0x5a, "US"}, {0x5c, "en-US"}, {0, 0} };
  const char *v = "0"; for (int i = 0; L[i].v; i++) if (L[i].t == t) { v = L[i].v; break; }
  if (ARG(1) & 0x20000000) { if (ARG(3) >= 2) M32(ARG(2)) = (u32)strtoul(v, 0, t == 1 ? 16 : 10); RET(2, 4); }
  u32 n = (u32)strlen(v) + 1; if (ARG(3)) { if (ARG(3) < n) { err_ = 122; RET(0, 4); } strcpy(STR(ARG(2)), v); } RET(n, 4); }
W(GetNumberFormatA) { const char *s = STR(ARG(2)); char t[64]; int l = (int)strcspn(s, "."), k = 0; for (int i = 0; i < l && k < 60; i++) { t[k++] = s[i]; if (l - i > 1 && (l - i - 1) % 3 == 0 && s[i] != '-') t[k++] = ','; } t[k] = 0; if (ARG(5)) snprintf(STR(ARG(4)), ARG(5), "%s", t); RET(k + 1, 6); } W(GetTimeFormatA) { if (ARG(5)) strcpy(STR(ARG(4)), "12:00"); RET(6, 6); } W(FormatMessageA) {
  u32 fl = ARG(0); char o[4096]; u32 n = 0; if (!(fl & 0x400)) { n = (u32)snprintf(o, sizeof o, "error %u", ARG(2)); } else {
    const char *p = STR(ARG(1)); u32 av = ARG(6) ? (fl & 0x2000 ? ARG(6) : M32(ARG(6))) : 0;
    while (*p && n < sizeof o - 600) { if (*p != '%') { o[n++] = *p++; continue; } p++; if (*p == '0') break; if (*p == 'n') { o[n++] = '\n'; p++; continue; } if (*p < '1' || *p > '9') { if (*p) o[n++] = *p++; continue; }
      int k = *p++ - '0'; if (*p >= '0' && *p <= '9') k = k * 10 + *p++ - '0'; char f[32] = "%s"; if (*p == '!') { const char *e = strchr(p + 1, '!'); if (e && e - p < 28) { memcpy(f + 1, p + 1, (size_t)(e - p - 1)); f[e - p] = 0; p = e + 1; } }
      u32 v = M32(av + 4 * (u32)(k - 1)); char t = f[strlen(f) - 1]; n += (u32)(t == 's' ? snprintf(o + n, 512, f, v ? STR(v) : "(null)") : snprintf(o + n, 512, f, v)); } o[n] = 0; }
  if (fl & 0x100) { u32 b = galloc(n + 1); memcpy(G + b, o, n + 1); M32(ARG(4)) = b; } else { if (n + 1 > ARG(5)) RET(0, 7); memcpy(G + ARG(4), o, n + 1); } RET(n, 7);
}
#include "win_reg.h"
// ---- window
static u32 wproc, wlong[64], wstyle; static struct { u32 m, w, l; } Q[256]; static u32 qr, qw; static int mx, my; enum { HWND_ = 0x200 }; static int WW = 640, HH = 480;
static int mb_l, mb_r; void win_post(u32 m, u32 w, u32 l) { if (m == 0x201) mb_l = 1; if (m == 0x202) mb_l = 0; if (m == 0x204) mb_r = 1; if (m == 0x205) mb_r = 0; if (qw - qr < 256) { Q[qw & 255].m = m; Q[qw & 255].w = w; Q[qw & 255].l = l; qw++; } }
void win_mouse(int x, int y) { mx = x; my = y; }
static u32 sendm(cpu_t *c, u32 m, u32 w, u32 l) { return wproc ? guest(c, wproc, 4, HWND_, m, w, l) : 0; }
// window classes by name/atom; windows of the main thread share HWND_ (the game window), windows that other threads make get their own
// handle and procedure (Peggle's message thread has a hidden window: its class must not take over the game window's messages)
static struct { char n[64]; u32 proc; } CL[16]; static int ncl; static u32 lastproc; static u32 TW[8]; static u32 TWL[8][64]; /* window longs of thread windows */
static u32 cls_proc(u32 a) { for (int i = 0; i < ncl; i++) if (a < 0x10000 ? a == 0xc001u + (u32)i : !strcasecmp(CL[i].n, STR(a))) return CL[i].proc; return lastproc; }
static u32 reg_class(u32 proc, u32 name) { lastproc = proc; if (ncl == 16) return 0xc001; snprintf(CL[ncl].n, 64, "%s", name >= 0x10000 ? STR(name) : ""); CL[ncl].proc = proc; return 0xc001u + (u32)ncl++; }
static u32 wnd_proc(u32 h) { return h >= 0x240 && h < 0x260 && TW[(h - 0x240) / 4] ? TW[(h - 0x240) / 4] : wproc; }
static u32 sendw(cpu_t *c, u32 h, u32 m, u32 w, u32 l) { u32 p = wnd_proc(h); return p ? guest(c, p, 4, h >= 0x240 && h < 0x260 ? h : (u32)HWND_, m, w, l) : 0; }
W(RegisterClassA) { RET(reg_class(M32(ARG(0) + 4), M32(ARG(0) + 36)), 1); }
W(CreateWindowExA) { lg("window \"%s\" %dx%d\n", ARG(2) ? STR(ARG(2)) : "", ARG(6), ARG(7)); u32 cs = galloc(48); memset(G + cs, 0, 48); M32(cs) = ARG(11); M32(cs + 4) = ARG(10); M32(cs + 16) = ARG(7); M32(cs + 20) = ARG(6); u32 pr = cls_proc(ARG(1));
  if (thread_inside()) { int i = 0; while (i < 8 && TW[i]) i++; if (i < 8) { u32 h = 0x240 + 4 * (u32)i; TW[i] = pr; memset(TWL[i], 0, sizeof TWL[i]); sendw(c, h, 0x81, 0, cs); sendw(c, h, 1, 0, cs); RET(h, 12); } }
  wproc = pr; wstyle = ARG(3); sendm(c, 0x81, 0, cs); sendm(c, 1, 0, cs); win_post(0x1c, 1, 0); win_post(6, 1, 0); win_post(7, 0, 0); RET(HWND_, 12); }
W(DefWindowProcA) { u32 m = ARG(1); RET(m == 0x81 ? 1 : 0, 4); } W(DestroyWindow) { u32 h = ARG(0); sendw(c, h, 2, 0, 0); if (h >= 0x240 && h < 0x260) TW[(h - 0x240) / 4] = 0; RET(1, 1); } W(UpdateWindow) { sendm(c, 15, 0, 0); RET(1, 1); } W(ShowWindow) { RET(0, 2); } W(SetFocus) { RET(HWND_, 1); } W(LoadIconA) { RET(0x300, 2); } W(LoadCursorA) { RET(0x301, 2); } W(GetParent) { RET(0, 1); } W(OpenIcon) { RET(1, 1); } W(CloseWindow) { RET(1, 1); }
W(MessageBoxA) { lg("MessageBox: %s / %s\n", ARG(1) ? STR(ARG(1)) : "", ARG(2) ? STR(ARG(2)) : ""); RET((ARG(3) & 15) >= 3 ? 6 : 1, 4); } W(DialogBoxParamA) { lg("DialogBox\n"); RET(1, 5); } W(GetDlgItem) { RET(0, 2); } W(EndDialog) { RET(1, 2); } W(SendMessageA) { RET(sendw(c, ARG(0), ARG(1), ARG(2), ARG(3)), 4); }
static void rect(u32 p, int l, int t, int r, int b) { M32(p) = l; M32(p + 4) = t; M32(p + 8) = r; M32(p + 12) = b; }
W(AdjustWindowRect) { RET(1, 3); } W(GetWindowRect) { rect(ARG(1), 0, 0, WW, HH); RET(1, 2); } W(GetSystemMetrics) { RET(ARG(0) == 0 ? WW : ARG(0) == 1 ? HH : 0, 1); } W(SetCursor) { RET(0, 1); } W(ClipCursor) { RET(1, 1); } static int curs; W(ShowCursor) { curs += ARG(0) ? 1 : -1; RET(curs, 1); }
W(GetCursorPos) { M32(ARG(0)) = mx; M32(ARG(0) + 4) = my; RET(1, 1); } W(ScreenToClient) { RET(1, 2); } W(ClientToScreen) { RET(1, 2); } W(SetCursorPos) { mx = (int)ARG(0); my = (int)ARG(1); RET(1, 2); } W(SetCapture) { RET(0, 1); } W(ReleaseCapture) { RET(1, 0); } W(IsIconic) { RET(0, 1); } W(IsWindowVisible) { RET(1, 1); } W(GetForegroundWindow) { RET(HWND_, 0); } W(MoveWindow) { RET(1, 6); } W(SetMenu) { RET(1, 2); }
W(GetDC) { RET(0x400, 1); } W(ReleaseDC) { RET(1, 2); } static u32 *wl_slot(u32 h, s32 i) { if (h >= 0x240 && h < 0x260) { int t = (int)(h - 0x240) / 4; return i == -4 ? &TW[t] : &TWL[t][i & 63]; } return i == -16 ? &wstyle : i == -4 ? &wproc : &wlong[i & 63]; }
W(GetWindowLongA) { RET(*wl_slot(ARG(0), (s32)ARG(1)), 2); } W(SetWindowLongA) { u32 *p = wl_slot(ARG(0), (s32)ARG(1)), o = *p; *p = ARG(2); RET(o, 3); }
static int quit_ = 0; W(PostQuitMessage) { quit_ = 1; RET(0, 1); }
void win_timers(void); static int msg(cpu_t *c, u32 p, int rem) { host_events(); win_timers(); if (qr == qw) { if (quit_) { memset(G + p, 0, 28); M32(p + 4) = 0x12; return 1; } return 0; } M32(p) = HWND_; M32(p + 4) = Q[qr & 255].m; M32(p + 8) = Q[qr & 255].w; M32(p + 12) = Q[qr & 255].l; M32(p + 16) = host_us() / 1000; M32(p + 20) = mx; M32(p + 24) = my; if (rem) qr++; (void)c; return 1; }
u64 pop_st[12]; // 8..11: file reads, their us, seeks, their us
W(PeekMessageA) { pop_polling = 1; static u64 out_; u64 t0 = host_us(); if (out_ && t0 - out_ > 200) { pop_st[6]++; pop_st[7] += t0 - out_; } pop_st[4]++; threads_run(); int r = msg(c, ARG(0), ARG(4) & 1); out_ = host_us(); pop_polling = 0; RET(r, 5); } W(GetMessageA) { if (thread_inside()) thread_stop(); threads_run(); while (!msg(c, ARG(0), 1)) th_sleep(5); RET(M32(ARG(0) + 4) != 0x12, 4); } W(TranslateMessage) { u32 m = M32(ARG(0) + 4), w = M32(ARG(0) + 8); if (m == 0x100 && (w >= 32 && w < 91)) win_post(0x102, w, 0); RET(1, 1); } W(DispatchMessageA) { u32 p = ARG(0); RET(sendm(c, M32(p + 4), M32(p + 8), M32(p + 12)), 1); }
// ---- DirectDraw: objects whose functions are numbers 0xF1000000 + kind * 0x1000 + index * 4
typedef struct { u32 obj, w, h, bpp, pitch, bits, caps, back, clip, key, rm, gm, bm, am, keyon; int fmt; u32 pend; } surf; static surf SF[512]; static int nsf; static u32 vt[16]; static void snd_call(cpu_t *c, u32 kind, u32 f); static void d3d_call(cpu_t *c, u32 kind, u32 f); static void snd_release(u32 kind, u32 me); static u32 dmode_bpp = 32; // (pend: the primary's contents are still in that surface: deferred present)
static u32 comobj(int kind) { if (!vt[kind]) { vt[kind] = galloc(64 * 4); for (u32 i = 0; i < 64; i++) M32(vt[kind] + 4 * i) = 0xF1000000u + (u32)kind * 0x1000 + i * 4; } u32 o = galloc(16); M32(o) = vt[kind]; M32(o + 4) = 1; M32(o + 8) = 0; M32(o + 12) = 0; return o; }
static surf *sf(u32 o) { return o ? &SF[M32(o + 8)] : 0; }
static void pixfmt(u32 p, u32 bpp) { memset(G + p, 0, 32); M32(p) = 32; M32(p + 4) = 0x40; M32(p + 12) = bpp; if (bpp == 16) { M32(p + 16) = 0xf800; M32(p + 20) = 0x7e0; M32(p + 24) = 0x1f; } else { M32(p + 16) = 0xff0000; M32(p + 20) = 0xff00; M32(p + 24) = 0xff; } }
static void desc(u32 d, surf *s) { u32 z = M32(d); memset(G + d, 0, z == 124 ? 124 : 108); M32(d) = z; M32(d + 4) = 0x100f; M32(d + 8) = s->h; M32(d + 12) = s->w; M32(d + 16) = s->pitch; M32(d + 36) = s->bits; pixfmt(d + 72, s->bpp);
  if (s->rm) { M32(d + 76) = s->am ? 0x41 : 0x40; M32(d + 88) = s->rm; M32(d + 92) = s->gm; M32(d + 96) = s->bm; M32(d + 100) = s->am; } M32(d + 104) = s->caps; }
// pixel formats: 0 = 32-bit X8R8G8B8, 1 = A8R8G8B8, 2 = R5G6B5, 3 = A1R5G5B5, 4 = A4R4G4B4, 5 = X1R5G5B5
static void set_fmt(surf *s, u32 rm, u32 gm, u32 bm, u32 am) { if (!rm) { if (s->bpp == 16) rm = 0xf800, gm = 0x7e0, bm = 0x1f, am = 0; else rm = 0xff0000, gm = 0xff00, bm = 0xff, am = 0; } s->rm = rm; s->gm = gm; s->bm = bm; s->am = am;
  s->fmt = s->bpp == 32 ? (am ? 1 : 0) : rm == 0xf800 ? 2 : rm == 0xf00 ? 4 : am ? 3 : 5; }
static u32 newsurf(u32 w, u32 h, u32 bpp, u32 caps) { if (nsf >= 512) return 0; surf *s = &SF[nsf]; u32 o = comobj(2); M32(o + 8) = (u32)nsf++; s->obj = o; s->w = w; s->h = h; s->bpp = bpp; s->pitch = w * bpp / 8; s->caps = caps; s->bits = galloc(s->pitch * h + 64); memset(G + s->bits, 0, s->pitch * h); set_fmt(s, 0, 0, 0, 0); return o; }

#if defined(POP_FPROF) && !defined(__vita__) /* PC screen-writer trace (POP_BBTRACE=1): the back buffer shown by the last Blt to the primary surface is write-protected;
  every first write to a page by a function is counted under that function (pages are protected again when the running function changes) */
#include <sys/mman.h>
volatile u32 pf_cur; const char *volatile pf_imp; static u8 *bb_lo, *bb_hi; static int bb_on = -1; static u8 *bb_up[1024]; static int bb_nup;
static struct { u32 id; const char *imp; u64 n; u32 frames, last; } BB[4096]; static u32 bb_frame;
void pf_set(u32 x) { if (x != pf_cur && bb_nup) { for (int k = 0; k < bb_nup; k++) mprotect(bb_up[k], 4096, PROT_READ); bb_nup = 0; } pf_cur = x; }
int bb_fault(void *a) { if (!bb_lo || (u8 *)a < bb_lo || (u8 *)a >= bb_hi) return 0; u8 *pg = (u8 *)((uintptr_t)a & ~(uintptr_t)4095); mprotect(pg, 4096, PROT_READ | PROT_WRITE); if (bb_nup < 1024) bb_up[bb_nup++] = pg;
  const char *im = pf_imp; u32 id = im ? 0 : pf_cur; u32 h = ((id ? id : (u32)(uintptr_t)im) * 2654435761u) >> 20; for (int k = 0; k < 4096; k++, h = (h + 1) & 4095) { if (!BB[h].n) { BB[h].id = id; BB[h].imp = im; } if (BB[h].id == id && BB[h].imp == im) { BB[h].n++; if (BB[h].last != bb_frame) { BB[h].last = bb_frame; BB[h].frames++; } break; } } return 1; }
static void bb_arm(u8 *lo, u8 *hi) { if (bb_on < 0) bb_on = getenv("POP_BBTRACE") != 0; if (!bb_on) return; bb_frame++; if (bb_lo) mprotect(bb_lo, bb_hi - bb_lo, PROT_READ | PROT_WRITE); bb_nup = 0;
  bb_lo = (u8 *)(((uintptr_t)lo + 4095) & ~(uintptr_t)4095); bb_hi = (u8 *)((uintptr_t)hi & ~(uintptr_t)4095); if (bb_hi > bb_lo) mprotect(bb_lo, bb_hi - bb_lo, PROT_READ); else bb_lo = 0; }
static void bb_report(void) { if (bb_on <= 0) return; if (bb_lo) mprotect(bb_lo, bb_hi - bb_lo, PROT_READ | PROT_WRITE); lg("screen writers (page first-writes, frames seen; %u frames):\n", bb_frame);
  for (int r = 0; r < 60; r++) { int b = -1; for (int k = 0; k < 4096; k++) if (BB[k].n && (b < 0 || BB[k].n > BB[b].n)) b = k; if (b < 0) break; if (BB[b].imp) lg("  %10llu %6u  [%s]\n", (unsigned long long)BB[b].n, BB[b].frames, BB[b].imp); else lg("  %10llu %6u  F_%08x\n", (unsigned long long)BB[b].n, BB[b].frames, BB[b].id); BB[b].n = 0; } }
#else
static void bb_arm(u8 *lo, u8 *hi) { (void)lo; (void)hi; } static void bb_report(void) {} int bb_fault(void *a) { (void)a; return 0; }
#endif
static void blt(surf *d, int dx, int dy, int dw, int dh, surf *s, int sx, int sy, int sw, int sh, int key);
static surf *shown_src; static int defer_on = -1; static u32 n_lock_src, n_shows;
u32 pop_bb_lo, pop_bb_hi, pop_gd_depth, pop_gd_flock, pop_gd_fblt; // GPU-drawing check (native/pizza/gdraw.c): the shown back buffer's guest range; inside a draw dispatcher; locks/blits of it from elsewhere
u32 pop_bb_pitch, pop_bb_w, pop_bb_h;
static void show(surf *s) { surf *o = s->pend ? sf(s->pend) : s; shown_src = o; n_shows++; pop_bb_lo = o->bits; pop_bb_hi = o->bits + o->pitch * o->h; pop_bb_pitch = o->pitch; pop_bb_w = o->w; pop_bb_h = o->h; { extern void gd_frame(void) __attribute__((weak)); if (gd_frame) gd_frame(); } { extern int gd_present(int deferred) __attribute__((weak)); if (gd_present && o->bpp == 32 && gd_present(s->pend != 0)) return; } host_frame(G + o->bits, o->w, o->h, o->pitch, o->bpp); }
static void prim_flush(surf *s) { if (!s->pend) return; surf *o = sf(s->pend); s->pend = 0; host_frame_wait(); blt(s, 0, 0, (int)s->w, (int)s->h, o, 0, 0, (int)o->w, (int)o->h, 0); } // the deferred copy, when the primary itself is needed
// Deferred present: a BltFast/Blt of a whole same-size surface onto the primary (the engine's present) is not copied; the render thread takes
// the picture from the source surface. Off switch: POP_NODEFER=1 (PC) / nodefer.txt (Vita, read by host via getenv-less check below).
static int defer_ok(surf *s, surf *o, int dx, int dy, int sx, int sy, int sw, int sh, int key) { if (defer_on < 0) defer_on = !getenv("POP_NODEFER") && !host_flag("nodefer.txt"); return defer_on && (s->caps & 0x200) && !key && !dx && !dy && !sx && !sy && sw == (int)s->w && sh == (int)s->h && o->w == s->w && o->h == s->h && o->bpp == s->bpp && o != s; }
static void blt(surf *d, int dx, int dy, int dw, int dh, surf *s, int sx, int sy, int sw, int sh, int key) {
  if (sw == dw && sh == dh && d->bpp == s->bpp && (d->bpp == 32 || d->bpp == 16)) { /* fast path: clip once, then whole rows */
    int x0 = 0, y0 = 0, x1 = dw, y1 = dh;
    if (dx + x0 < 0) x0 = -dx; if (sx + x0 < 0) x0 = -sx; if (dy + y0 < 0) y0 = -dy; if (sy + y0 < 0) y0 = -sy;
    if (dx + x1 > (int)d->w) x1 = (int)d->w - dx; if (sx + x1 > (int)s->w) x1 = (int)s->w - sx; if (dy + y1 > (int)d->h) y1 = (int)d->h - dy; if (sy + y1 > (int)s->h) y1 = (int)s->h - sy;
    if (x0 >= x1 || y0 >= y1) return; u32 bp = d->bpp / 8, n = (u32)(x1 - x0);
    int up = d == s && dy > sy; /* (same surface moved down: rows from the bottom, as DirectDraw handles overlap) */
    for (int yy = y0; yy < y1; yy++) { int y = up ? y1 - 1 - (yy - y0) : yy; u8 *D = G + d->bits + (u32)(dy + y) * d->pitch + (u32)(dx + x0) * bp; const u8 *S = G + s->bits + (u32)(sy + y) * s->pitch + (u32)(sx + x0) * bp;
      if (!key) { memmove(D, S, n * bp); continue; }
      if (bp == 4) { u32 k = s->key; for (u32 x = 0; x < n; x++) { u32 v = ((const u32_ *)S)[x]; if (v != k) ((u32_ *)D)[x] = v; } } else { u16 k = (u16)s->key; for (u32 x = 0; x < n; x++) { u16 v = ((const u16_ *)S)[x]; if (v != k) ((u16_ *)D)[x] = v; } } }
    return; }
 for (int y = 0; y < dh; y++) { int ty = dy + y, fy = sy + (sh == dh ? y : y * sh / dh); if (ty < 0 || ty >= (int)d->h || fy < 0 || fy >= (int)s->h) continue; for (int x = 0; x < dw; x++) { int tx = dx + x, fx = sx + (sw == dw ? x : x * sw / dw); if (tx < 0 || tx >= (int)d->w || fx < 0 || fx >= (int)s->w) continue; if (d->bpp == 32) { u32 v = M32(s->bits + (u32)fy * s->pitch + (u32)fx * 4); if (!key || v != s->key) M32(d->bits + (u32)ty * d->pitch + (u32)tx * 4) = v; } else { u16 v = M16(s->bits + (u32)fy * s->pitch + (u32)fx * 2); if (!key || v != (u16)s->key) M16(d->bits + (u32)ty * d->pitch + (u32)tx * 2) = v; } } } }
static void com_call(cpu_t *c, u32 k) {
  u32 kind = k >> 12, f = (k & 0xfff) / 4, me = ARG(0); if (!kind) { u32 o = comobj(1); if (f == 1) { M32(o + 12) = 1; M32(ARG(1)) = o; RET(0, 4); } M32(ARG(1)) = o; RET(0, 3); } // DirectDrawCreate; DirectDrawCreateEx (IDirectDraw7)
  if (g_trace > 1) lg("[dd] %s.%u\n", kind == 1 ? "ddraw" : kind == 2 ? "surface" : "clipper", f);
  if (f == 1) RET(++M32(me + 4), 1); if (f == 2) { u32 n = --M32(me + 4); if (!n) snd_release(kind, me); RET(n, 1); } if (kind >= 8) { d3d_call(c, kind, f); return; } if (kind >= 4) { snd_call(c, kind, f); return; }
  if (kind == 1) switch (f) { // IDirectDraw .. IDirectDraw7
    case 0: { u32 v = M32(ARG(1)); lg("[dd] QueryInterface %08x\n", v); if (v == 0xf5049e77) { M32(ARG(2)) = comobj(8); RET(0, 3); } if (v != 0x6c14db80 && v != 0xb3a6f3e0 && v != 0x9c59509a && v != 0x15e65ec0) { M32(ARG(2)) = 0; RET(0x80004002, 3); } u32 o = comobj(1); M32(o + 12) = v != 0x6c14db80; M32(ARG(2)) = o; RET(0, 3); }
    case 4: M32(ARG(2)) = comobj(3); RET(0, 4);
    case 5: lg("[dd] palette\n"); RET(0x80004001, 5);
    case 6: { u32 d = ARG(1), fl = M32(d + 4), caps = fl & 1 ? M32(d + 104) : 0, w = fl & 4 ? M32(d + 12) : WW, h = fl & 2 ? M32(d + 8) : HH, bpp = fl & 0x1000 ? M32(d + 84) : dmode_bpp; if (caps & 0x200) w = WW, h = HH; u32 o = newsurf(w, h, bpp, caps); surf *s = sf(o); if (fl & 0x1000) set_fmt(s, M32(d + 88), M32(d + 92), M32(d + 96), M32(d + 76) & 1 ? M32(d + 100) : 0); if (fl & 0x20 && M32(d + 20)) { s->back = newsurf(w, h, bpp, 4); } lg("[dd] surface %ux%u %u bits, caps %x, backs %u, format %x/%x %x %x %x\n", w, h, bpp, caps, fl & 0x20 ? M32(d + 20) : 0, fl & 0x1000 ? M32(d + 76) : 0, s->rm, s->gm, s->bm, s->am); M32(ARG(2)) = o; RET(0, 4); }
    case 8: { u32 d = galloc(124); memset(G + d, 0, 124); M32(d) = 124; M32(d + 4) = 0x1006; M32(d + 8) = HH; M32(d + 12) = WW; pixfmt(d + 72, 32); u32 x = ARG(3), cb = ARG(4); guest(c, cb, 2, d, x); pixfmt(d + 72, 16); guest(c, cb, 2, d, x); gfree(d); RET(0, 5); }
    case 10: RET(0, 1); case 11: for (int j = 1; j < 3; j++) if (ARG(j)) { u32 p = ARG(j), z = M32(p); memset(G + p, 0, z < 400 && z ? z : 316); M32(p) = z; M32(p + 4) = 0x40; } RET(0, 3);
    case 12: { static surf s; s.w = WW; s.h = HH; s.bpp = 32; s.pitch = WW * 4; desc(ARG(1), &s); M32(ARG(1) + 36) = 0; RET(0, 2); }
    case 25: RET(0, 1); // IDirectDraw7: RestoreAllSurfaces (26 TestCooperativeLevel below)
    case 27: memset(G + ARG(1), 0, 1068); strcpy(STR(ARG(1)), "vita"); strcpy(STR(ARG(1) + 512), "PS Vita"); RET(0, 3); // GetDeviceIdentifier
    case 15: M32(ARG(1)) = 60; RET(0, 2); case 16: M32(ARG(1)) = (u32)(host_us() / 30 % 525); RET(0, 2);
    case 17: M32(ARG(1)) = 1; RET(0, 2); case 19: RET(0, 1); case 20: lg("[dd] SetCooperativeLevel %x\n", ARG(2)); RET(0, 3);
    case 21: lg("[dd] SetDisplayMode %ux%ux%u\n", ARG(1), ARG(2), ARG(3)); dmode_bpp = ARG(3) ? ARG(3) : 32; WW = (int)ARG(1); HH = (int)ARG(2); RET(0, M32(me + 12) ? 6 : 4); case 22: host_vsync(); RET(0, 3); case 23: M32(ARG(2)) = 64 << 20; M32(ARG(3)) = 60 << 20; RET(0, 4); case 26: RET(0, 1); }
  if (kind == 2) { surf *s = sf(me); if (((s->caps & 0x204) || s == shown_src) && (f == 5 || f == 7 || f == 11 || f == 17 || f == 25)) host_frame_wait(); if (s->pend && f > 2 && f != 5 && f != 7) prim_flush(s); if (f == 25 && s == shown_src) n_lock_src++; /* Blt, BltFast, Flip, GetDC, Lock on the shown surface or its back buffer: the render thread's copy of the last picture must be done */ switch (f) { // IDirectDrawSurface
    case 0: M32(ARG(2)) = me; M32(me + 4)++; RET(0, 3); case 3: RET(0, 2);
    case 5: { u32 r = ARG(1), so = ARG(2), q = ARG(3), fl = ARG(4), fx = ARG(5); if (pop_bb_lo && !(s->caps & 0x200) && (s->bits == pop_bb_lo || (so && sf(so)->bits == pop_bb_lo))) { pop_gd_fblt++; static int n; if (n++ < 8) lg("[gd] Blt flags %x %s the back buffer\n", fl, s->bits == pop_bb_lo ? "into" : "from"); } if (g_trace == 1) { static u32 seen[16]; int i = 0; while (i < 16 && seen[i] && seen[i] != (fl | 0x80000000u)) i++; if (i < 16 && !seen[i]) { seen[i] = fl | 0x80000000u; lg("[dd] Blt flags %x\n", fl); } } int dx = 0, dy = 0, dw = (int)s->w, dh = (int)s->h; if (r) dx = (s32)M32(r), dy = (s32)M32(r + 4), dw = (s32)M32(r + 8) - dx, dh = (s32)M32(r + 12) - dy; if (fl & 0x400) { prim_flush(s); u32 v = M32(fx + 80); for (int y = dy; y < dy + dh; y++) for (int x = dx; x < dx + dw; x++) if (x >= 0 && y >= 0 && x < (int)s->w && y < (int)s->h) { if (s->bpp == 32) M32(s->bits + (u32)y * s->pitch + (u32)x * 4) = v; else M16(s->bits + (u32)y * s->pitch + (u32)x * 2) = (u16)v; } } else if (so) { surf *o = sf(so); int sx = 0, sy = 0, sw = (int)o->w, sh = (int)o->h; if (q) sx = (s32)M32(q), sy = (s32)M32(q + 4), sw = (s32)M32(q + 8) - sx, sh = (s32)M32(q + 12) - sy; if (o->pend) prim_flush(o); if (dw == sw && dh == sh && defer_ok(s, o, dx, dy, sx, sy, sw, sh, (fl & 0x8000) != 0)) s->pend = so; else { prim_flush(s); blt(s, dx, dy, dw, dh, o, sx, sy, sw, sh, (fl & 0x8000) != 0); } if (s->caps & 0x200) bb_arm(G + o->bits, G + o->bits + o->pitch * o->h); } else prim_flush(s); if (s->caps & 0x200) show(s); RET(0, 6); }
    case 7: { if (pop_bb_lo && !(s->caps & 0x200) && (s->bits == pop_bb_lo || sf(ARG(3))->bits == pop_bb_lo)) { pop_gd_fblt++; static int n; if (n++ < 8) lg("[gd] BltFast %s the back buffer\n", s->bits == pop_bb_lo ? "into" : "from"); } if (g_trace == 1) { static u32 seen[16]; int i = 0; while (i < 16 && seen[i] && seen[i] != (ARG(5) | 0x80000000u)) i++; if (i < 16 && !seen[i]) { seen[i] = ARG(5) | 0x80000000u; lg("[dd] BltFast flags %x\n", ARG(5)); } } surf *o = sf(ARG(3)); u32 q = ARG(4); int sx = 0, sy = 0, sw = (int)o->w, sh = (int)o->h; if (q) sx = (s32)M32(q), sy = (s32)M32(q + 4), sw = (s32)M32(q + 8) - sx, sh = (s32)M32(q + 12) - sy; if (o->pend) prim_flush(o); if (defer_ok(s, o, (s32)ARG(1), (s32)ARG(2), sx, sy, sw, sh, ARG(5) & 1)) s->pend = ARG(3); else { prim_flush(s); blt(s, (s32)ARG(1), (s32)ARG(2), sw, sh, o, sx, sy, sw, sh, ARG(5) & 1); } if (s->caps & 0x200) { bb_arm(G + o->bits, G + o->bits + o->pitch * o->h); show(s); } RET(0, 6); }
    case 11: if (s->back) { surf *b = sf(s->back); u32 t = s->bits; s->bits = b->bits; b->bits = t; } show(s); RET(0, 3);
    case 12: M32(ARG(2)) = s->back ? s->back : me; RET(0, 3); case 13: RET(0, 2); case 14: memset(G + ARG(1), 0, 16); M32(ARG(1)) = s->caps; RET(0, 2); case 18: RET(0, 2); case 21: pixfmt(ARG(1), s->bpp); RET(0, 2); case 22: desc(ARG(1), s); RET(0, 2); case 24: RET(0, 1);
    case 17: M32(ARG(1)) = 0x50000 | M32(me + 8); RET(0, 2); case 26: RET(0, 2); // GetDC (the DC names the surface; SetDIBitsToDevice draws into it), ReleaseDC
    case 25: { u32 r = ARG(1), d = ARG(2); if (s->bits == pop_bb_lo && !pop_gd_depth) { pop_gd_flock++; static u32 seen[8]; u32 ra = M32(c->esp); for (int i = 0; i < 8; i++) { if (seen[i] == ra) break; if (!seen[i]) { seen[i] = ra; lg("[gd] lock of the back buffer outside the draw functions, from %08x\n", ra); break; } } } desc(d, s); if (r) M32(d + 36) += M32(r + 4) * s->pitch + M32(r) * s->bpp / 8; RET(0, 5); } case 27: RET(0, 1); case 28: s->clip = ARG(1); RET(0, 2); case 29: s->key = ARG(2) ? M32(ARG(2)) : 0; s->keyon = ARG(2) && (ARG(1) & 8); RET(0, 3); case 31: RET(0, 2); case 32: if (s->caps & 0x200) show(s); RET(0, 2); } }
  if (kind == 3) switch (f) { case 0: M32(ARG(2)) = me; RET(0, 3); case 8: RET(0, 3); case 7: RET(0, 3); }
  die(c, "DirectDraw object %u, function %u (args %08x %08x %08x %08x)", kind, f, ARG(0), ARG(1), ARG(2), ARG(3));
}
 W(ShellExecuteA) { lg("ShellExecute %s\n", ARG(2) ? STR(ARG(2)) : ""); RET(33, 6); }
#include "win_more.h"
#include <errno.h>
#include "win_sexy.h"
#define wopen(p, m) openw(p, 0, 0)
#include "win_media.h"
#include "win_bass.h"
#include "win_j2k.h"
#include "win_d3d.h"
#ifndef __vita__
#include <execinfo.h>
#include <signal.h>
#include <sys/mman.h>
int nc_fault(void *addr); static void onsig(int g, siginfo_t *i, void *u) { if (g == SIGSEGV && (nc_fault(i->si_addr) || bb_fault(i->si_addr))) return; void *b[40]; int n = backtrace(b, 40); char **y = backtrace_symbols(b, n); lg("SIGNAL %d, guest address %08x, functions:", g, (u32)((u8 *)i->si_addr - G)); for (int k = 0; k < n; k++) { char *p = strstr(y[k], "(F_"); if (!p) p = strstr(y[k], "(I_"); if (p) lg(" %.*s", (int)strcspn(p + 1, ")"), p + 1); } lg("\n"); if (g_cpu) { cpu_t *c = g_cpu; lg("eax %08x ecx %08x edx %08x ebx %08x esp %08x ebp %08x esi %08x edi %08x\n", c->eax, c->ecx, c->edx, c->ebx, c->esp, c->ebp, c->esi, c->edi); for (int k = 0; k < 64; k++) lg("%08x%s", M32(c->esp + 4 * k), k % 8 == 7 ? "\n" : " "); } (void)u; _exit(5); }
// POP_PROF=1: where the processor time goes (SIGPROF samples of the program counter, by function)
#include <dlfcn.h>
#include <sys/time.h>
#include <ucontext.h>
static int npoll; static void *pf_[200000]; static int npf; static void onprof(int g, siginfo_t *i, void *u) { if (pop_polling) { npoll++; return; } if (npf < 200000) pf_[npf++] = (void *)((ucontext_t *)u)->uc_mcontext.gregs[REG_RIP]; }
static u32 off[4096], cnt[4096]; static int no; /* (samples in the program's own static functions, by offset: POP_PROF_STATIC=<file>, names with nm) */
static void prof_out(void) { alarm(0); if (!npf) return; struct itimerval z = {0}; setitimer(ITIMER_PROF, &z, 0); struct { const char *n; int c; } T[3000]; int nt = 0; for (int k = 0; k < npf; k++) { Dl_info d; static char lib[64][96]; static int nl; const char *n = "(unknown)"; if (dladdr(pf_[k], &d)) { if (d.dli_sname) n = d.dli_sname; else if (d.dli_fname) { const char *b = strrchr(d.dli_fname, '/'); b = b ? b + 1 : d.dli_fname; int q; for (q = 0; q < nl && strcmp(lib[q] + 1, b); q++); if (q == nl && nl < 64) { lib[nl][0] = '@'; snprintf(lib[nl] + 1, 95, "%s", b); nl++; } if (q < nl) n = lib[q]; if (!strcmp(b, "game")) {  u32 o = (u32)((char *)pf_[k] - (char *)d.dli_fbase); int z; for (z = 0; z < no && off[z] != o; z++); if (z == no && no < 4096) { off[no] = o; cnt[no++] = 0; } if (z < no) cnt[z]++; } } } int j; for (j = 0; j < nt && strcmp(T[j].n, n); j++); if (j == nt) { if (nt == 3000) continue; T[nt].n = n; T[nt++].c = 0; } T[j].c++; }
  { FILE *f = getenv("POP_PROF_STATIC") ? fopen(getenv("POP_PROF_STATIC"), "w") : 0; if (f) { for (int y = 0; y < no; y++) fprintf(f, "%x %u\n", off[y], cnt[y]); fclose(f); } }
  lg("processor time: %.2f s of work (+ %.2f s polling, not counted)\n", npf / 1000.0, npoll / 1000.0); for (int r = 0; r < 25; r++) { int b = 0; for (int j = 0; j < nt; j++) if (T[j].c > T[b].c) b = j; if (!T[b].c) break; lg("  %5.1f %%  %s\n", 100.0 * T[b].c / npf, T[b].n); T[b].c = 0; } }
static void protect(void) { if (getenv("POP_PROF")) { struct sigaction sp = {.sa_sigaction = onprof, .sa_flags = SA_SIGINFO | SA_RESTART}; sigaction(SIGPROF, &sp, 0); struct itimerval t = {{0, 1000}, {0, 1000}}; setitimer(ITIMER_PROF, &t, 0); }  mprotect(G, 4096, 0); struct sigaction sa = {.sa_sigaction = onsig, .sa_flags = SA_SIGINFO}; sigaction(SIGSEGV, &sa, 0); sigaction(SIGFPE, &sa, 0); sigaction(SIGBUS, &sa, 0); sigaction(SIGALRM, &sa, 0); if (getenv("POP_SECS")) alarm((u32)atof(getenv("POP_SECS")) + 4); }
u8 *guest_block(u32 n) { return mmap(0, n, 3, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); }
#else
static void protect(void) {} static void prof_out(void) {}
#endif
// the player's own program file, loaded as Windows does; its imports become the numbers 0xF0000000 + 4 * k. It must be the version that was translated.
static int load_exe(const char *p) {
  FILE *f = fopen(p, "rb"); if (!f) return 1; fseek(f, 0, SEEK_END); u32 n = (u32)ftell(f); rewind(f); u8 *b = malloc(n); if (!b || fread(b, 1, n, f) != n) { fclose(f); free(b); return 1; } fclose(f);
  #define B32(o) (*(u32_ *)(b + (o)))
  u32 o = n > 64 ? B32(60) : 0; if (!o || o + 0x200 > n || B32(o) != 0x4550 || B32(o + 8) != pop_stamp || B32(o + 24 + 28) != pop_base || B32(o + 24 + 56) != pop_size) { free(b); return 2; }
  u32 so = o + 24 + (B32(o + 20) & 0xffff), ns = B32(o + 4) >> 16; memcpy(G + pop_base, b, 0x400); for (u32 i = 0; i < ns; i++) { u32 s = so + 40 * i, vs = B32(s + 8), va = B32(s + 12), rs = B32(s + 16), ro = B32(s + 20), m = vs && vs < rs ? vs : rs; if (va + m <= pop_size && ro + m <= n) memcpy(G + pop_base + va, b + ro, m); }
  for (u32 i = pop_base + B32(o + 24 + 104); M32(i + 12); i += 20) { char dll[32]; snprintf(dll, sizeof dll, "%s", STR(pop_base + M32(i + 12))); dll[strcspn(dll, ".")] = 0; for (char *q = dll; *q; q++) *q = (char)toupper((u8)*q);
    for (u32 k = pop_base + (M32(i) ? M32(i) : M32(i + 16)), t = pop_base + M32(i + 16); M32(k); k += 4, t += 4) { u32 v = M32(k), j; char nm[96]; if (v >> 31) snprintf(nm, sizeof nm, "%s_ord%u", dll, v & 0xffff); else snprintf(nm, sizeof nm, "%s", STR(pop_base + v + 2)); for (j = 0; j < pop_nimports && strcmp(pop_imports[j].name, nm); j++); M32(t) = 0xF0000000u + 4 * j; } }
  free(b); return 0;
}
// start of the game: the folder with the player's files, the program's name in it, the folder for what the game writes
int pop_main(const char *dir, const char *exe, const char *save, int trace) {
  g_dir = dir; g_save = save; g_trace = trace; mkdir(g_save, 0755); G = guest_block(MEM + 4096); if (!G) { lg("no memory for the game\n"); return 1; }
  char p[1024]; find_ci(g_dir, exe, p, sizeof p); int r = load_exe(p); if (r) { lg(r == 1 ? "%s is missing\n" : "%s is another version of the game\n", p); return 1 + r; } if (getenv("POP_NATIVE")) pop_native = atoi(getenv("POP_NATIVE")); protect(); sv_check(); reg_load(); if (game_reg_loaded) game_reg_loaded();
  static cpu_t c; g_cpu = &c; c.esp = STACK_HI - 64; c.fs = TEB; c.fcw = 0x27f; M32(TEB) = ~0u; M32(TEB + 4) = STACK_HI; M32(TEB + 8) = STACK_LO; M32(TEB + 0x18) = TEB; host_begin(save); p_dyn(&c, pop_entry); pop_end("the program returned"); return 0;
}

void pop_end(const char *why) { lg("QueryPerformanceCounter: %llu during work, %llu while polling\n", (unsigned long long)qpc_n[0], (unsigned long long)qpc_n[1]); lg("sleeps %llu (%.1f s), hand-overs %llu (%.1f s), PeekMessage %llu, events %.1f s, work between polls: %llu times, %.1f s\n", (unsigned long long)pop_st[0], pop_st[1] / 1e6, (unsigned long long)pop_st[2], pop_st[3] / 1e6, (unsigned long long)pop_st[4], pop_st[5] / 1e6, (unsigned long long)pop_st[6], pop_st[7] / 1e6); lg("file reads %llu (%.2f s), seeks %llu (%.2f s)\n", (unsigned long long)pop_st[8], pop_st[9] / 1e6, (unsigned long long)pop_st[10], pop_st[11] / 1e6); lg("%s; guest memory used up to %u KB, now %u KB\n", why, brk_top >> 10, used >> 10); prof_out(); { extern void nc_report(void) __attribute__((weak)); if (nc_report) nc_report(); bb_report(); lg("pictures shown %u, locks of the shown surface %u\n", n_shows, n_lock_src); extern void gd_report(void) __attribute__((weak)); if (gd_report) gd_report(); } reg_flush(); sv_final(); host_end(); exit(0); }
#ifndef __vita__
int main(int n, char **v) { if (n < 4) { lg("usage: %s <game folder> <program> <save folder> [trace]\n", v[0]); return 1; } return pop_main(v[1], v[2], v[3], n > 4 ? atoi(v[4]) : 0); }
#endif

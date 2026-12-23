// native_check.c (PC only): a native function against the translated one it replaces, on the same state.
// F_<addr> calls nc_check(c, native, translated, name) when POP_NATIVE=2. The translated version runs first with the guest memory
// write-protected: the first write to a page is caught (SIGSEGV), the page's original is kept and the page made writable. Then the
// pages it changed go back to their originals, the native version runs the same way, and every page either one touched is compared,
// as are the registers, the x87 stack and the guest allocator. Bytes below the entry esp (the callee's own stack scratch) are left out.
// The translated result is the one kept. Inside a check, nested replaced functions run translated in the first run, native in the second.
#include "pop.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
extern u32 pop_mem_size; void alloc_snap(int save, void *buf); extern u32 alloc_snap_size;
u32 nc_live = 7, nc_mm = 0xff; int nc_mode = -1;                       // inside a check: 0 = the translated run, 1 = the native run; -1 = no check running
static int tracking; static u32 npages; static u8 *seen; static u8 **orig; static u32 *list; static u32 nlist;
static u8 *pool; static u32 npool, pool_cap;
static u8 *page_buf(void) { if (npool == pool_cap) { fprintf(stderr, "native check: page pool full\n"); abort(); } return pool + (size_t)npool++ * 4096; }
int nc_fault(void *addr) { // from the SIGSEGV handler: 1 = handled
  if (!tracking) return 0; size_t o = (size_t)((u8 *)addr - G); if ((u8 *)addr < G || o >= pop_mem_size || o < 4096) return 0;
  u32 p = (u32)(o >> 12); if (seen[p] & 2) return 0; // (already writable: a real fault)
  if (!(seen[p] & 1)) { orig[p] = page_buf(); memcpy(orig[p], G + ((size_t)p << 12), 4096); seen[p] |= 1; list[nlist++] = p; }
  seen[p] |= 2; mprotect(G + ((size_t)p << 12), 4096, PROT_READ | PROT_WRITE); return 1; }
static void protect_all(void) { mprotect(G + 4096, pop_mem_size - 4096, PROT_READ); for (u32 k = 0; k < nlist; k++) seen[list[k]] &= ~2; }
static void unprotect_all(void) { mprotect(G + 4096, pop_mem_size - 4096, PROT_READ | PROT_WRITE); }
static u64 nchecks, nbad; static struct { const char *name; u64 n, bad; } stat_[256]; static int nstat;
static void report(void) { static int done; if (done++) return; for (int i = 0; i < nstat; i++) fprintf(stderr, "native %s: %llu checks, %llu different\n", stat_[i].name, (unsigned long long)stat_[i].n, (unsigned long long)stat_[i].bad); }
void nc_report(void) { if (seen) report(); } // (pop_end calls this before exit: a library exit handler may end the process before atexit ones run)
static void init_(void) { if (!seen) { npages = pop_mem_size >> 12; seen = calloc(npages, 1); orig = calloc(npages, sizeof *orig); list = malloc(npages * 4); pool_cap = 16384; pool = malloc((size_t)pool_cap * 4096 * 2); atexit(report); } }
// the statistics slot of a check, or -1 when this call is not checked (all of the first 200 calls, then one in POP_CHECK_EVERY)
static int pick(const char *name) {
  init_(); int si; for (si = 0; si < nstat && stat_[si].name != name; si++); if (si == nstat && nstat < 256) { stat_[nstat].name = name; nstat++; }
  static u64 every; if (!every) every = getenv("POP_CHECK_EVERY") ? strtoull(getenv("POP_CHECK_EVERY"), 0, 10) : 1000; if (!every) every = 1;
  static u64 calls[256]; u64 k_ = calls[si]++; return k_ >= 200 && k_ % every ? -1 : si;
}
void nc_check(cpu_t *c, pop_fn nat, pop_fn tr, const char *name) {
  if (nc_mode >= 0) { (nc_mode ? nat : tr)(c); return; } // nested: as the outer run
  static const char *only; static int only_set; if (!only_set) { only = getenv("POP_CHECK_ONLY"); only_set = 1; }
  if (only && strcmp(only, name)) { nat(c); return; } // POP_CHECK_ONLY=H_name: check just that one
  int si = pick(name); if (si < 0) { nat(c); return; }
  static u8 *al0, *al1, *al2; if (!al0) { al0 = malloc(alloc_snap_size); al1 = malloc(alloc_snap_size); al2 = malloc(alloc_snap_size); }
  cpu_t c0 = *c, ct, cn; u32 esp0 = c->esp; alloc_snap(1, al0);
  nlist = 0; npool = 0; tracking = 1; protect_all();
  nc_mode = 0; tr(c); ct = *c; alloc_snap(1, al1);
  u32 nt = nlist; u8 *after = pool + (size_t)pool_cap * 4096; // the translated result of each page it touched (second half of the pool)
  for (u32 k = 0; k < nt; k++) { u32 p = list[k]; memcpy(after + (size_t)k * 4096, G + ((size_t)p << 12), 4096); }
  unprotect_all(); for (u32 k = 0; k < nt; k++) memcpy(G + ((size_t)list[k] << 12), orig[list[k]], 4096); protect_all();
  *c = c0; alloc_snap(0, al0);
  nc_live = 7; nc_mm = 0xff; nc_mode = 1; nat(c); cn = *c; alloc_snap(1, al2); nc_mode = -1; tracking = 0; unprotect_all();
  // compare: pages of the first run against their translated result, pages only the native run touched against their originals
  int bad = 0; u32 at = 0; u32 lo = esp0 >= 0x10000 ? esp0 - 0x10000 : 0, hi = ct.esp > esp0 ? ct.esp : esp0; /* (the stack below the esp it returns with is dead) */
  for (u32 k = 0; k < nlist && !bad; k++) { u32 p = list[k]; const u8 *want = k < nt ? after + (size_t)k * 4096 : orig[p]; const u8 *got = G + ((size_t)p << 12);
    for (u32 b = 0; b < 4096; b++) { u32 a = (p << 12) + b; if (a >= lo && a < hi) continue; if (want[b] != got[b]) { bad = 1; at = a; break; } } }
  const char *what = bad ? "memory" : 0; static char wb[64];
  u32 *rt = &ct.eax, *rn = &cn.eax; static const char *rnm[8] = {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"};
  if (!what) for (int k = 0; k < 8; k++) if (rt[k] != rn[k] && (k > 2 || nc_live >> k & 1)) { snprintf(wb, sizeof wb, "%s %08x, translated %08x", rnm[k], rn[k], rt[k]); what = wb; break; }
  if (!what) for (int k = 0; k < 8; k++) if (nc_mm >> k & 1 && ct.mm[k] != cn.mm[k]) { snprintf(wb, sizeof wb, "mm%d %016llx, translated %016llx", k, (unsigned long long)cn.mm[k], (unsigned long long)ct.mm[k]); what = wb; break; }
  if (!what && ct.top != cn.top) what = "x87 stack depth";
  if (!what && ct.top != c0.top) { for (int i = 0; i < 8; i++) { int j = (ct.top + i) & 7; if (((c0.top - ct.top) & 7) > i && memcmp(&ct.st[j], &cn.st[j], 8)) { what = "x87 result"; break; } } }
  if (!what && memcmp(al1, al2, alloc_snap_size)) what = "guest allocator";
  nchecks++; stat_[si].n++; if (what) { nbad++; stat_[si].bad++; if (stat_[si].bad <= 5) fprintf(stderr, "native %s differs: %s (byte %08x; call with eax %08x ecx %08x edx %08x esp %08x)\n", name, what, at, c0.eax, c0.ecx, c0.edx, c0.esp); }
  // keep the translated result
  for (u32 k = 0; k < nlist; k++) { u32 p = list[k]; memcpy(G + ((size_t)p << 12), k < nt ? after + (size_t)k * 4096 : orig[p], 4096); seen[p] = 0; }
  *c = ct; alloc_snap(0, al1);
}

// Range hooks whose writes are spread out (hooks.c sends names starting with "H_zoom" here): the native code runs first on a copy of the
// registers with the pages tracked; its result pages are kept and the originals put back. Then the translated range runs, tracked too
// (nested replaced functions run translated), and nc_range_end compares every page either one touched (the stack below the entry esp
// left out), the registers in cmp (bit k = register k from eax), the MMX registers in mm, the x87 depth and status, and the allocator.
static cpu_t rc0; static u32 r_nn; static int r_si = -1; static u8 *ral0, *ral1, *ral2;
int nc_range_begin(cpu_t *c, pop_fn h, cpu_t *mc, const char *name) {
  if (nc_mode >= 0) return 0;
  static const char *only; static int only_set; if (!only_set) { only = getenv("POP_CHECK_ONLY"); only_set = 1; }
  if (only && strcmp(only, name)) return 0;
  int si = pick(name); if (si < 0) return 0;
  if (!ral0) { ral0 = malloc(alloc_snap_size); ral1 = malloc(alloc_snap_size); ral2 = malloc(alloc_snap_size); }
  rc0 = *c; alloc_snap(1, ral0); nlist = 0; npool = 0; tracking = 1; protect_all();
  nc_mode = 1; *mc = *c; h(mc); alloc_snap(1, ral1);
  r_nn = nlist; u8 *after = pool + (size_t)pool_cap * 4096;
  for (u32 k = 0; k < r_nn; k++) memcpy(after + (size_t)k * 4096, G + ((size_t)list[k] << 12), 4096);
  unprotect_all(); for (u32 k = 0; k < r_nn; k++) memcpy(G + ((size_t)list[k] << 12), orig[list[k]], 4096); protect_all();
  alloc_snap(0, ral0); nc_mode = 0; r_si = si; return 1;
}
void nc_range_end(cpu_t *c, cpu_t *mc, u32 cmp, u32 mm) {
  if (r_si < 0) return; int si = r_si; r_si = -1;
  nc_mode = -1; tracking = 0; unprotect_all(); alloc_snap(1, ral2);
  u8 *after = pool + (size_t)pool_cap * 4096; u32 lo = rc0.esp >= 0x10000 ? rc0.esp - 0x10000 : 0, hi = rc0.esp, at = 0; int bad = 0;
  for (u32 k = 0; k < nlist && !bad; k++) { u32 p = list[k]; const u8 *want = k < r_nn ? after + (size_t)k * 4096 : orig[p], *got = G + ((size_t)p << 12);
    for (u32 b = 0; b < 4096; b++) { u32 a = (p << 12) + b; if (a >= lo && a < hi) continue; if (want[b] != got[b]) { bad = 1; at = a; break; } } }
  for (u32 k = 0; k < nlist; k++) seen[list[k]] = 0;
  const char *what = bad ? "memory" : 0; static char wb[80]; static const char *rnm[8] = {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"};
  u32 *rt = &c->eax, *rn = &mc->eax;
  if (!what) for (int k = 0; k < 8; k++) if (cmp >> k & 1 && rt[k] != rn[k]) { snprintf(wb, sizeof wb, "%s %08x, translated %08x", rnm[k], rn[k], rt[k]); what = wb; break; }
  if (!what) for (int k = 0; k < 8; k++) if (mm >> k & 1 && c->mm[k] != mc->mm[k]) { snprintf(wb, sizeof wb, "mm%d", k); what = wb; break; }
  if (!what && c->top != mc->top) what = "x87 stack depth";
  if (!what && (c->fsw & 0x4700) != (mc->fsw & 0x4700)) what = "x87 status";
  if (!what && memcmp(ral1, ral2, alloc_snap_size)) what = "guest allocator";
  nchecks++; stat_[si].n++; if (what) { nbad++; stat_[si].bad++; if (stat_[si].bad <= 5) fprintf(stderr, "native %s differs: %s (byte %08x; esp %08x)\n", stat_[si].name, what, at, rc0.esp); }
}

// native/pizza/par.c: split row work over the three Vita cores (2026-12-23; port/SPEEDUP_GUIDE.md).
// par_rows(n, fn, arg) runs fn(arg, y0, y1) for three slices of 0..n: the calling (game) thread does the first slice, two workers
// on core 1 and core 2 the others, and it returns when all three are done. Only for pure pixel work that touches nothing but its
// own rows (no guest calls, no allocator, no globals written). PC: runs everything on the calling thread (results are the same).
// Off on the Vita: nopar.txt (all on the game thread).
#include "../common.h"
#include "host.h"
#include <stdlib.h>
typedef void (*par_fn)(void *a, int y0, int y1);
#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
static SceUID ps_go[2], ps_done; static volatile par_fn p_fn; static void *volatile p_arg; static volatile int p_y[4]; static int p_on = -1;
static int par_worker(SceSize as, void *ap) { (void)as; int id = *(int *)ap;
  for (;;) { if (sceKernelWaitSema(ps_go[id], 1, 0) < 0) return 0; __sync_synchronize(); p_fn(p_arg, p_y[id + 1], p_y[id + 2]); __sync_synchronize(); sceKernelSignalSema(ps_done, 1); } }
static int par_start(void) {
  if (host_flag("nopar.txt")) return 0;
  ps_done = sceKernelCreateSema("par_done", 0, 0, 2, 0); if (ps_done < 0) return 0;
  for (int i = 0; i < 2; i++) { static int ids[2] = { 0, 1 }; char nm[16] = "par_w0"; nm[5] = (char)('1' + i);
    ps_go[i] = sceKernelCreateSema(nm, 0, 0, 1, 0);
    SceUID t = sceKernelCreateThread(nm, par_worker, 0x10000100, 0x4000, 0, i ? 0x40000 /* core 2 */ : 0x20000 /* core 1 */, 0);
    if (ps_go[i] < 0 || t < 0 || sceKernelStartThread(t, sizeof(int), &ids[i]) < 0) return 0; }
  return 1;
}
void par_rows(int n, par_fn fn, void *a) {
  if (p_on < 0) p_on = par_start();
  if (!p_on || n < 24) { fn(a, 0, n); return; }
  p_fn = fn; p_arg = a; p_y[0] = 0; p_y[1] = n / 3; p_y[2] = n * 2 / 3; p_y[3] = n; __sync_synchronize();
  sceKernelSignalSema(ps_go[0], 1); sceKernelSignalSema(ps_go[1], 1);
  fn(a, p_y[0], p_y[1]);
  sceKernelWaitSema(ps_done, 2, 0); __sync_synchronize();
}
#else
// POP_PARSPLIT=1: the same three slices as the Vita, one after another (checks that slice edges change nothing)
void par_rows(int n, par_fn fn, void *a) { static int sp = -1; if (sp < 0) { const char *e = getenv("POP_PARSPLIT"); sp = e && *e == '1'; }
  if (!sp || n < 24) { fn(a, 0, n); return; } fn(a, 0, n / 3); fn(a, n / 3, n * 2 / 3); fn(a, n * 2 / 3, n); }
#endif

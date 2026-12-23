// Windows functions the second game (Pizza Frenzy) also calls
W(InterlockedIncrement) { RET(++M32(ARG(0)), 1); } W(InterlockedDecrement) { RET(--M32(ARG(0)), 1); }
W(InitializeCriticalSection) { RET(0, 1); } W(EnterCriticalSection) { RET(0, 1); } W(LeaveCriticalSection) { RET(0, 1); } W(DeleteCriticalSection) { RET(0, 1); }
static u32 tls_[128], ntls; W(TlsAlloc) { RET(ntls < 128 ? ntls++ : ~0u, 0); } W(TlsFree) { RET(1, 1); } W(TlsGetValue) { err_ = 0; RET(ARG(0) < 128 ? tls_[ARG(0)] : 0, 1); } W(TlsSetValue) { if (ARG(0) < 128) tls_[ARG(0)] = ARG(1); RET(1, 2); }
// ---- threads: every guest thread is a host thread, but only one runs at a time (it holds the baton); they change only at Sleep,
// WaitForSingleObject, GetMessage and PeekMessage, so the translated code never runs in parallel. A thread that waits for window messages
// of its own (a hidden window) waits for ever. Each thread has its own TLS values, last error and C++ exception chain.
#include <pthread.h>
#ifdef __vita__ // the hand-over: one semaphore per thread (native ones on the Vita)
#include <psp2/kernel/threadmgr.h>
typedef SceUID bsem; static void bsem_init(bsem *s) { *s = sceKernelCreateSema("pop86", 0, 0, 1, 0); } static void bsem_post(bsem *s) { sceKernelSignalSema(*s, 1); } static void bsem_wait(bsem *s) { sceKernelWaitSema(*s, 1, 0); }
#else
#include <semaphore.h>
typedef sem_t bsem; static void bsem_init(bsem *s) { sem_init(s, 0, 0); } static void bsem_post(bsem *s) { sem_post(s); } static void bsem_wait(bsem *s) { while (sem_wait(s)) {} }
#endif
enum { T_FREE, T_NEW, T_READY, T_WAIT, T_DONE };
typedef struct { int st, forever; u32 fn, arg, h, res, err, code, stk, teb; u64 wake; bsem sem; cpu_t cpu; u32 tls[128]; trya *tries; jmp_buf *ex; } gth;
static gth TH[16]; static int nth = 1, cur; static jmp_buf *th_exit;
static struct { int used, manual, set; } EV[64]; static int ev(u32 h) { return h >= 0xE00 && h < 0xE00 + 256 ? (int)(h - 0xE00) / 4 : -1; }
static int th_ok(int k, u64 now) { gth *t = &TH[k]; if (t->st == T_READY) return 1; if (t->st != T_WAIT) return 0; u32 h = t->h; int e = ev(h);
  if (e >= 0 && EV[e].set) { if (!EV[e].manual) EV[e].set = 0; t->res = 0; t->st = T_READY; return 1; }
  if (h >= 0xB01 && h < 0xB10 && TH[h - 0xB00].st == T_DONE) { t->res = 0; t->st = T_READY; return 1; }
  if (!t->forever && now >= t->wake) { t->res = h ? 0x102 : 0; t->st = T_READY; return 1; } return 0; }
static void th_save(void) { gth *t = &TH[cur]; t->tries = tries; t->err = err_; memcpy(t->tls, tls_, sizeof tls_); t->ex = th_exit; }
static void th_load(void) { gth *t = &TH[cur]; tries = t->tries; err_ = t->err; memcpy(tls_, t->tls, sizeof tls_); th_exit = t->ex; }
static void th_go(int k) { int me = cur; if (k == me) return; th_save(); cur = k; u64 t0 = host_us(); bsem_post(&TH[k].sem); bsem_wait(&TH[me].sem); if (me == 0) { pop_st[2]++; pop_st[3] += host_us() - t0; } th_load(); }
// the next thread that can run after the current one (the current one last); when none can, wait for the nearest timer;
// when nobody could ever run again, the main thread's wait ends (logged)
static int th_next(int self_ok) { for (;;) { u64 now = host_us(); for (int i = 1; i <= nth; i++) { int k = (cur + i) % nth; if (k == cur && !self_ok) continue; if (th_ok(k, now)) return k; }
    int timer = 0; for (int k = 0; k < nth; k++) if (TH[k].st == T_WAIT && !TH[k].forever) timer = 1;
    if (!timer) { static int n; if (n++ < 5) lg("[thread] all threads wait for ever; the main thread goes on\n"); TH[0].st = T_READY; TH[0].res = 0; return 0; } host_sleep(1); } }
static u32 th_block(u32 h, u32 ms) { if (nth == 1) { if (ms && ms != ~0u) host_sleep(ms); return ms == ~0u ? 0 : 0x102; } gth *t = &TH[cur]; t->st = T_WAIT; t->h = h; t->forever = ms == ~0u; t->wake = host_us() + (u64)ms * 1000;
  int k = th_next(1); th_go(k); return TH[cur].res; }
void threads_run(void) { if (nth == 1) return; u64 now = host_us(); for (int i = 1; i < nth; i++) { int k = (cur + i) % nth; if (th_ok(k, now)) { th_go(k); return; } } } // let another thread have a turn
static void *th_main(void *p) { int k = (int)(intptr_t)p; bsem_wait(&TH[k].sem); gth *t = &TH[k]; jmp_buf jb; tries = 0; err_ = 0; memset(tls_, 0, sizeof tls_); th_exit = &jb;
  if (g_trace) lg("[thread] %08x (%08x) runs\n", t->fn, t->arg);
#ifdef __arm__
  __asm__ volatile("" ::: "d8", "d9", "d10", "d11", "d12", "d13", "d14", "d15");
#endif
  if (!setjmp(jb)) { p_dyn(&t->cpu, t->fn); t->code = t->cpu.eax; } if (g_trace) lg("[thread] %08x done: %u\n", t->fn, t->code);
  t->st = T_DONE; th_exit = 0; int n = th_next(0); cur = n; bsem_post(&TH[n].sem); return 0; }
static void th_start(int k) { gth *t = &TH[k]; t->st = T_READY; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 2 << 20); pthread_t pt;
  if (pthread_create(&pt, &a, th_main, (void *)(intptr_t)k)) { lg("[thread] could not start a thread\n"); t->st = T_DONE; } else pthread_detach(pt); pthread_attr_destroy(&a); }
W(CreateThread) { if (nth == 16) RET(0, 6); if (nth == 1) { bsem_init(&TH[0].sem); TH[0].st = T_READY; } int k = nth++; gth *t = &TH[k]; memset(t, 0, sizeof *t); bsem_init(&t->sem);
  t->fn = ARG(2); t->arg = ARG(3); t->cpu = *g_cpu; t->stk = galloc(512 << 10); t->teb = galloc(4096); memset(G + t->teb, 0, 4096); M32(t->teb) = ~0u; M32(t->teb + 4) = t->stk + (512 << 10); M32(t->teb + 8) = t->stk; M32(t->teb + 0x18) = t->teb;
  t->cpu.fs = t->teb; t->cpu.esp = t->stk + (512 << 10) - 64; M32(t->cpu.esp + 4) = t->arg; M32(t->cpu.esp) = 0xdead0000; if (ARG(5)) M32(ARG(5)) = 7 + (u32)k; u32 fl = ARG(4); t->st = T_NEW; if (!(fl & 4)) th_start(k); RET(0xB00 + (u32)k, 6); }
W(ResumeThread) { u32 h = ARG(0); if (h >= 0xB01 && h < 0xB10 && TH[h - 0xB00].st == T_NEW) { th_start((int)(h - 0xB00)); RET(1, 1); } RET(0, 1); }
W(GetCurrentThreadId) { RET(cur ? 7 + (u32)cur : 1, 0); } W(SwitchToThread) { threads_run(); RET(1, 0); }
W(GetExitCodeThread) { u32 h = ARG(0); if (h >= 0xB01 && h < 0xB10) { M32(ARG(1)) = TH[h - 0xB00].st == T_DONE ? TH[h - 0xB00].code : 259; RET(1, 2); } RET(0, 2); }
int thread_inside(void) { return cur != 0; } void thread_stop(void) { if (g_trace) lg("[thread] %08x waits for its own window messages: for ever\n", TH[cur].fn); th_block(0, ~0u); }
W(ExitThread) { lg("[thread] ExitThread %u\n", ARG(0)); if (cur && th_exit) { TH[cur].code = ARG(0); TH[cur].cpu.eax = ARG(0); longjmp(*th_exit, 1); } pop_end("ExitThread on the main thread"); }
void th_sleep(u32 ms) { th_block(0, ms); }
W(CreateEventA) { for (int i = 0; i < 64; i++) if (!EV[i].used) { EV[i].used = 1; EV[i].manual = ARG(1) != 0; EV[i].set = ARG(2) != 0; RET(0xE00 + 4 * (u32)i, 4); } RET(0, 4); }
W(SetEvent) { int i = ev(ARG(0)); if (i >= 0) EV[i].set = 1; RET(i >= 0, 1); } W(ResetEvent) { int i = ev(ARG(0)); if (i >= 0) EV[i].set = 0; RET(i >= 0, 1); }
W(WaitForSingleObject) { u32 h = ARG(0), ms = ARG(1); int e = ev(h); if (e >= 0 && EV[e].set) { if (!EV[e].manual) EV[e].set = 0; RET(0, 2); } if (h >= 0xB01 && h < 0xB10 && TH[h - 0xB00].st == T_DONE) RET(0, 2);
  if (e < 0 && !(h >= 0xB01 && h < 0xB10)) RET(0, 2); if (!ms) RET(0x102, 2); RET(th_block(h, ms), 2); }
W(GetCurrentThread) { RET(-2, 0); }
W(SetErrorMode) { RET(0, 1); } W(SetLastError) { err_ = ARG(0); RET(0, 1); } W(GetUserDefaultLangID) { RET(0x409, 0); } W(LocalFree) { gfree(ARG(0)); RET(0, 1); } W(lstrlenA) { RET(ARG(0) ? strlen(STR(ARG(0))) : 0, 1); }
W(CharUpperA) { u32 p = ARG(0); if (p < 0x10000) RET(toupper((int)p), 1); for (char *q = STR(p); *q; q++) *q = (char)toupper((u8)*q); RET(p, 1); }
W(GetSystemTime) { time_t t = (time_t)host_wall(); struct tm *m = gmtime(&t); u32 p = ARG(0); u16 v[8] = {(u16)(m->tm_year + 1900), (u16)(m->tm_mon + 1), (u16)m->tm_wday, (u16)m->tm_mday, (u16)m->tm_hour, (u16)m->tm_min, (u16)m->tm_sec, 0}; memcpy(G + p, v, 16); RET(0, 1); }
W(GetDateFormatA) { char b[32]; u32 p = ARG(2); if (p) snprintf(b, sizeof b, "%u/%u/%u", M16(p + 2), M16(p + 6), M16(p)); else { time_t t = (time_t)host_wall(); struct tm *m = localtime(&t); snprintf(b, sizeof b, "%d/%d/%d", m->tm_mon + 1, m->tm_mday, m->tm_year + 1900); } u32 n = (u32)strlen(b) + 1; if (ARG(5)) { if (n > ARG(5)) RET(0, 6); memcpy(G + ARG(4), b, n); } RET(n, 6); }
W(GetFileVersionInfoSizeA) { RET(0, 2); } W(GetFileVersionInfoA) { RET(0, 4); } W(VerQueryValueA) { RET(0, 4); } W(LoadStringA) { // resource type 6: blocks of 16 texts, each a length and 16-bit characters
  u32 id = ARG(1), b = rsrc(), t = resdir(b, 6), n = t ? resdir(b + (t & 0x7fffffff), (id >> 4) + 1) : 0, l = n ? resdir(b + (n & 0x7fffffff), ~0u) : 0, k = 0; if (l) { u32 p = pop_base + M32(b + l); for (u32 i = 0; i < (id & 15); i++) p += 2 + 2 * M16(p); for (u32 m = M16(p); k < m && k + 1 < ARG(3); k++) M8(ARG(2) + k) = (u8)M16(p + 2 + 2 * k); } if (ARG(3)) M8(ARG(2) + k) = 0; lg("[string] %u \"%s\"\n", id, STR(ARG(2))); RET(k, 4); }
W(OpenClipboard) { RET(0, 1); } W(CloseClipboard) { RET(1, 0); } W(GetClipboardData) { RET(0, 1); } W(IsClipboardFormatAvailable) { RET(0, 1); } W(GlobalLock) { RET(ARG(0), 1); } W(GlobalUnlock) { RET(0, 1); } W(GlobalSize) { RET(0, 1); }
W(InternetOpenA) { RET(0, 5); } W(InternetOpenUrlA) { RET(0, 6); } W(InternetReadFile) { RET(0, 4); } W(InternetCloseHandle) { RET(1, 1); } // no internet
  
W(PathIsRelativeA) { const char *s = STR(ARG(0)); RET(!(*s == '\\' || *s == '/' || (*s && s[1] == ':')), 1); }
W(GetAsyncKeyState) { u32 k = ARG(0); int d = (k == 1 && mb_l) || (k == 2 && mb_r); RET(d ? 0x8000 : 0, 1); } W(GetClientRect) { rect(ARG(1), 0, 0, WW, HH); RET(1, 2); } W(IsWindowEnabled) { RET(1, 1); } W(SetWindowPos) { RET(1, 7); }
static struct { u32 id, ms, fn; u64 at; } TM[16]; static int ntm;
W(SetTimer) { int k; for (k = 0; k < ntm && TM[k].id != ARG(1); k++); if (k == ntm && ntm < 16) ntm++; if (k < 16) { TM[k].id = ARG(1); TM[k].ms = ARG(2); TM[k].fn = ARG(3); TM[k].at = host_us() + ARG(2) * 1000ull; } RET(ARG(1) ? ARG(1) : 1, 4); }
W(KillTimer) { for (int k = 0; k < ntm; k++) if (TM[k].id == ARG(1)) { TM[k] = TM[--ntm]; break; } RET(1, 2); }
void win_timers(void) { u64 t = host_us(); for (int k = 0; k < ntm; k++) if (TM[k].id && t >= TM[k].at) { TM[k].at = t + TM[k].ms * 1000ull; win_post(0x113, TM[k].id, TM[k].fn); } }
// ---- Feeding Frenzy 2
W(CharLowerA) { u32 p = ARG(0); if (p < 0x10000) RET(tolower((int)p), 1); for (char *q = STR(p); *q; q++) *q = (char)tolower((u8)*q); RET(p, 1); }
W(CreateFontA) { RET(0x700, 14); }  W(CreateMutexA) { RET(0x710, 3); }
W(EnumDisplaySettingsA) { u32 d = ARG(2); if (ARG(1) > 0 && ARG(1) != 0xffffffff) RET(0, 3); M32(d + 104) = 32; M32(d + 108) = 640; M32(d + 112) = 480; M32(d + 120) = 60; RET(1, 3); } // (DEVMODEA: bits, width, height, rate)
W(GetConsoleCP) { RET(437, 0); } W(GetConsoleOutputCP) { RET(437, 0); } W(GetConsoleMode) { RET(0, 2); } W(WriteConsoleA) { RET(0, 5); } W(WriteConsoleW) { RET(0, 5); }
W(GetDesktopWindow) { RET(0x201, 0); } W(GetProcessHeap) { RET(0x1000, 0); } W(IsDebuggerPresent) { RET(0, 0); } W(IsDialogMessageA) { RET(0, 2); }
W(GetModuleFileNameW) { const char *s = "C:\\game\\game.exe"; u32 n = ARG(2), k = 0; for (; s[k] && k + 1 < n; k++) M16(ARG(1) + 2 * k) = (u8)s[k]; if (n) M16(ARG(1) + 2 * k) = 0; RET(k, 3); }
W(LoadLibraryW) { char b[260]; u32 k = 0; for (; k < 259 && M16(ARG(0) + 2 * k); k++) b[k] = (char)M16(ARG(0) + 2 * k); b[k] = 0; lg("LoadLibraryW %s: no\n", b); RET(0, 1); }
W(mixerOpen) { RET(1, 5); } W(mixerClose) { RET(0, 1); } W(mixerGetDevCapsA) { RET(1, 3); } W(mixerGetLineInfoA) { RET(1, 3); } W(mixerGetLineControlsA) { RET(1, 3); } W(mixerGetControlDetailsA) { RET(1, 3); } W(mixerSetControlDetails) { RET(1, 3); }
W(MulDiv) { s32 a = (s32)ARG(0), b = (s32)ARG(1), d = (s32)ARG(2); RET(d ? (s32)(((s64)a * b + (((s64)a * b < 0) != (d < 0) ? -d / 2 : d / 2)) / d) : -1, 3); }
W(PostMessageA) { win_post(ARG(1), ARG(2), ARG(3)); RET(1, 4); } W(RegisterWindowMessageA) { RET(0xC100, 1); } W(SetForegroundWindow) { RET(1, 1); } W(SetThreadPriority) { RET(1, 2); } W(timeBeginPeriod) { RET(0, 1); } W(timeEndPeriod) { RET(0, 1); }

// native/pizza/sound.c: Pizza Frenzy's sound decoding replaced by pre-converted PCM (2026-12-23; port/SPEEDUP_GUIDE.md).
// The game decodes every sound with its own Vorbis code (libvorbis built into the .exe): effects whole at load time (WaveBufferSource
// 4978c0), the music in ~88 KB pieces while it plays (stream 496bd0 -> 496a50 -> source 497c10). On the Vita a music piece cost ~125 ms
// on the game thread about once a second (the "hiccup"), the effects ~0.5-0.7 s of the loading.
// Decoder class (vtable 505040; object 0x2e8 bytes, created by 48da20 (cdecl: stream) = new + open): +0 open(stream) = ov_open_callbacks,
// +4 close, +8 read(buf, len) = 4975f0 (ov_read until len), +0xc rate, +0x10 bits (16), +0x14 compressed size, +0x18 PCM bytes,
// +0x1c channels, +0x20 rewind = 4976b0 (ov_pcm_seek 0), +0x24 destructor 4976e0. Object fields after open: +0x2d8 compressed size
// (ov_raw_total), +0x2dc PCM bytes, +0x2e0 rate, +0x2e4 channels: together the key of a sound (no name is passed for the music).
// PC: POP_SNDBAKE=<dir> decodes every sound the game opens once, with the game's own decoder, into <dir>/<key>.pcm (s16 interleaved).
// Vita: ux0:data/popcap/<game>/sounds/<key>.pcm (built on the PC, copied by FTP; derived from game data: never in a repo or VPK) is
// served instead of decoding: read / rewind of such a decoder do not run the Vorbis code. Small sounds are read whole at open; big ones
// (the music) are read by a worker thread on core 2 while they play. Missing file = the game's decoder as before. Off: nosndpcm.txt
// (Vita); PC: POP_SNDDIR=<dir> to serve, POP_SNDPCM=0 off. POP_SNDLOG=1: log opens, reads, the ov_read callers.
#include "../common.h"
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#define SND_DIR GAME_DIR "/sounds"
#endif
u32 galloc(u32 n); void gfree(u32 a);
static int lg_on = -1; static const char *cur_name;
static int logon(void) { if (lg_on < 0) { const char *e = getenv("POP_SNDLOG"); lg_on = e && *e == '1'; } return lg_on; }
extern void T_0048ece0(cpu_t *c) __attribute__((weak)); extern void T_004975f0(cpu_t *c) __attribute__((weak)); extern void T_0048da20(cpu_t *c) __attribute__((weak));
extern void T_004976b0(cpu_t *c) __attribute__((weak)); extern void T_004976e0(cpu_t *c) __attribute__((weak)); extern void T_0049b0e0(cpu_t *c) __attribute__((weak));

static void key_of(u32 o, char *k, size_t n) { snprintf(k, n, "%08x_%08x_%u_%u", M32(o + 0x2d8), M32(o + 0x2dc), M32(o + 0x2e0), M32(o + 0x2e4)); }
static const char *pcm_dir(void) {
#ifdef __vita__
  static int on = -1; if (on < 0) on = !host_flag("nosndpcm.txt"); return on ? SND_DIR : 0;
#else
  const char *e = getenv("POP_SNDPCM"); if (e && *e == '0') return 0; return getenv("POP_SNDDIR");
#endif
}

// ---- served decoders: PCM in host memory, filled at open (small) or by the worker (big) ----
#define NSV 64
#define BIG (512u * 1024u)
typedef struct { u32 obj, size, pos; u8 *pcm; volatile u32 avail; FILE *volatile f; u8 shared; } served; // (shared: pcm belongs to the preload cache)
static served SV[NSV]; static u32 n_served, n_fallback, n_waits; static u64 b_served;
static served *sv_find(u32 o) { if (!o) return 0; for (int i = 0; i < NSV; i++) if (SV[i].obj == o) return &SV[i]; return 0; }
static served *sv_new(u32 o) { for (int i = 0; i < NSV; i++) if (!SV[i].obj && !SV[i].f) { memset(&SV[i], 0, sizeof SV[i]); SV[i].obj = o; return &SV[i]; } return 0; }
// the worker: reads the big ones in 64 KB steps (core 2 on the Vita; on the PC on the spot)
static volatile int wk_started;
static void wk_step(served *only) { for (int i = 0; i < NSV; i++) { served *s = &SV[i]; if (!s->f || (only && s != only)) continue; u32 a = s->avail;
    if (a < s->size) { u32 m = s->size - a > 65536 ? 65536 : s->size - a; size_t r = fread(s->pcm + a, 1, m, s->f); __sync_synchronize(); s->avail = a + (u32)r; if (r == m && s->avail < s->size) continue; }
    FILE *f = s->f; s->f = 0; __sync_synchronize(); fclose(f); } }
#ifdef __vita__
static int wk_thread(SceSize as, void *ap) { (void)as; (void)ap; for (;;) { int busy = 0; for (int i = 0; i < NSV; i++) busy |= SV[i].f != 0; if (busy) wk_step(0); else sceKernelDelayThread(2000); } return 0; }
static void wk_start(void) { if (wk_started) return; wk_started = 1; SceUID t = sceKernelCreateThread("snd_pcm", wk_thread, 0x10000100 + 10, 0x4000, 0, 0x40000 /* core 2 */, 0); if (t < 0 || sceKernelStartThread(t, 0, 0) < 0) wk_started = -1; }
#else
static void wk_start(void) { wk_started = -1; }
#endif
static void sv_free(served *s) { while (s->f) { if (wk_started < 0) wk_step(s); else host_sleep(1); } if (!s->shared) free(s->pcm); memset(s, 0, sizeof *s); }
// Vita: every .pcm of the folder read into memory once, in the background on core 2, right after the first sound opens (23 MB for
// Pizza; the host heap is 80 MB): later opens take the copy in memory, no memory card read on the game thread (it cost 90 ms per open,
// and 0.5 s when the game read a big one whole before the reader had it). Off: nosndpre.txt.
typedef struct { char key[48]; u8 *data; u32 size; volatile int ready; } precache;
static precache *PRE; static volatile int npre = -1;
#ifdef __vita__
#include <psp2/io/dirent.h>
static int pre_thread(SceSize as, void *ap) { (void)as; (void)ap; const char *dir = pcm_dir(); SceUID d = sceIoDopen(dir); if (d < 0) { npre = 0; return 0; }
  static precache L[128]; int n = 0; SceIoDirent e; while (n < 128 && sceIoDread(d, &e) > 0) { size_t l = strlen(e.d_name); if (l < 5 || l >= sizeof L[0].key + 4 || strcmp(e.d_name + l - 4, ".pcm")) continue;
    memcpy(L[n].key, e.d_name, l - 4); L[n].key[l - 4] = 0; L[n].size = (u32)e.d_stat.st_size; n++; } sceIoDclose(d);
  // small sounds (effects) first: their opens are the ones that stalled; music is streamed anyway
  for (int i = 1; i < n; i++) { precache t = L[i]; int j = i; while (j > 0 && L[j - 1].size > t.size) { L[j] = L[j - 1]; j--; } L[j] = t; }
  PRE = L; __sync_synchronize(); npre = n; u64 t0 = host_tick(), tot = 0;
  // read in 128 KB pieces with a short pause between them, so the game's own file reads get the card in between
  for (int i = 0; i < n; i++) { char p[300]; snprintf(p, sizeof p, "%s/%s.pcm", dir, L[i].key); FILE *f = fopen(p, "rb"); if (!f) continue; u8 *m = malloc(L[i].size ? L[i].size : 1);
    if (!m) { fclose(f); break; } size_t got = 0; while (got < L[i].size) { size_t c = L[i].size - got > 131072 ? 131072 : L[i].size - got; size_t r = fread(m + got, 1, c, f); got += r; if (r != c) break; sceKernelDelayThread(3000); }
    fclose(f); if (got != L[i].size) { free(m); continue; } L[i].data = m; tot += got; __sync_synchronize(); L[i].ready = 1; }
  fprintf(stderr, "[snd] preloaded %d sounds, %.1f MB in %.0f ms\n", n, tot / 1048576.0, (host_tick() - t0) / 1000.0); return 0; }
static void pre_start(void) { static int st; if (st || !pcm_dir() || host_flag("nosndpre.txt")) return; st = 1; SceUID t = sceKernelCreateThread("snd_pre", pre_thread, 0x10000100 + 12, 0x4000, 0, 0x40000 /* core 2 */, 0); if (t >= 0) sceKernelStartThread(t, 0, 0); }
#else
static void pre_start(void) {}
#endif
static precache *pre_find(const char *k) { int n = npre; for (int i = 0; i < n; i++) if (PRE[i].ready && !strcmp(PRE[i].key, k)) return &PRE[i]; return 0; }

// ---- bake (PC): the whole sound through the game's own decoder, then back to the start ----
static void bake(cpu_t *c, u32 o, const char *dir) {
  char k[64], p[600]; key_of(o, k, sizeof k); snprintf(p, sizeof p, "%s/%s.pcm", dir, k); FILE *f = fopen(p, "rb"); if (f) { fclose(f); return; }
  u32 tot = M32(o + 0x2dc), buf = galloc(65536); if (!buf) return; f = fopen(p, "wb"); if (!f) { gfree(buf); return; }
  cpu_t c2 = *c; u32 got = 0;
  for (;;) { c2.esp = c->esp - 0x800; M32(c2.esp) = 0; M32(c2.esp + 4) = buf; M32(c2.esp + 8) = 65536; c2.ecx = o; T_004975f0(&c2); u32 n = c2.eax; if (!n || n > 65536) break; fwrite(G + buf, 1, n, f); got += n; if (n < 65536) break; }
  fclose(f); c2.esp = c->esp - 0x800; M32(c2.esp) = 0; c2.ecx = o; T_004976b0(&c2); gfree(buf);
  if (got != tot) { remove(p); fprintf(stderr, "[snd] bake %s: %u of %u bytes, dropped\n", k, got, tot); } else fprintf(stderr, "[snd] baked %s\n", k); }

// 48da20 (cdecl: stream) -> decoder object or 0
extern u32 pop_snd_size;
void H_snd_open(cpu_t *c) { T_0048da20(c); u32 o = c->eax; if (!o) return; pop_snd_size = M32(o + 0x2dc);
#ifndef __vita__
  { const char *bd = getenv("POP_SNDBAKE"); if (bd) bake(c, o, bd); }
#endif
  const char *dir = pcm_dir(); char k[64]; key_of(o, k, sizeof k); if (logon()) fprintf(stderr, "[snd] open %08x %s%s%s\n", o, k, cur_name ? " " : "", cur_name ? cur_name : "");
  served *old = sv_find(o); if (old) sv_free(old); if (!dir) return; pre_start();
  { precache *pc = pre_find(k); if (pc && pc->size == M32(o + 0x2dc)) { served *s = sv_new(o); if (s) { s->pcm = pc->data; s->size = pc->size; s->avail = pc->size; s->shared = 1; n_served++; return; } } }
  char p[300]; snprintf(p, sizeof p, "%s/%s.pcm", dir, k); FILE *f = fopen(p, "rb"); if (!f) { n_fallback++; return; }
  u32 size = M32(o + 0x2dc); fseek(f, 0, SEEK_END); long fl = ftell(f); fseek(f, 0, SEEK_SET); if (fl < 0 || (u32)fl != size) { fclose(f); n_fallback++; return; }
  served *s = sv_new(o); u8 *m = s ? malloc(size ? size : 1) : 0; if (!m) { fclose(f); if (s) s->obj = 0; n_fallback++; return; }
  s->pcm = m; s->size = size; n_served++;
  if (size > BIG) wk_start();
  if (size <= BIG || wk_started < 0) { s->avail = (u32)fread(m, 1, size, f); fclose(f); }
  else { u32 first = size < 65536 ? size : 65536; s->avail = (u32)fread(m, 1, first, f); __sync_synchronize(); s->f = f; } }
// 4975f0 (thiscall: buf, len; ret 8) -> bytes
void H_snd_read(cpu_t *c) { served *s = sv_find(c->ecx); u32 buf = M32(c->esp + 4), len = M32(c->esp + 8);
  if (!s) { u64 a = host_tick(); T_004975f0(c); if (logon()) fprintf(stderr, "[snd]   decode '%s' %u bytes -> %u (%.1f ms)\n", cur_name ? cur_name : "?", len, c->eax, (host_tick() - a) / 1000.0); return; }
  u32 n = s->size - s->pos; if (n > len) n = len;
  { static int sh = -1; if (sh < 0) { const char *e = getenv("POP_SNDSHADOW"); sh = e ? *e - '0' : 0; } // (PC test: 1 = the game's decoder still runs and its output is compared with the file; 2 = also the guest allocator put back after it)
    if (sh) { extern u32 alloc_snap_size; extern void alloc_snap(int save, void *buf); static u8 *snap; if (sh == 2 && !snap) snap = malloc(alloc_snap_size); if (sh == 2) alloc_snap(1, snap);
      extern u32 pop_galloc_n; static u32 na; u32 g0 = pop_galloc_n; cpu_t c2 = *c; T_004975f0(&c2); na += pop_galloc_n - g0; { static u32 told; if (na != told && na < 100000) { told = na; fprintf(stderr, "[snd] guest allocations inside the game's decoder so far: %u\n", na); } } if (sh == 2) alloc_snap(0, snap); if (c2.eax != n || memcmp(G + buf, s->pcm + s->pos, n)) { static u32 bad; if (bad++ < 5) fprintf(stderr, "[snd] shadow decode differs from the file (%u vs %u bytes)\n", c2.eax, n); } } }
  while (s->avail < s->pos + n) { if (wk_started < 0) wk_step(s); else { n_waits++; host_sleep(1); } }
  memcpy(G + buf, s->pcm + s->pos, n); s->pos += n; b_served += n; c->eax = n; c->esp += 12; }
// 4976b0 (thiscall, no arguments): rewind
void H_snd_rewind(cpu_t *c) { served *s = sv_find(c->ecx); const char *e = getenv("POP_SNDSHADOW"); if (!s || (e && *e != '0')) { T_004976b0(c); if (s) s->pos = 0; return; } s->pos = 0; c->esp += 4; }
// 4976e0 (thiscall: flags; ret 4): destructor
void H_snd_dtor(cpu_t *c) { served *s = sv_find(c->ecx); if (s) sv_free(s); T_004976e0(c); }
// 48ece0 (thiscall: name): load a sound effect by name (only for the log)
// PC bake of every sound in one short run: POP_SNDBAKE_LIST=<file> (one game path a line, e.g. res/sounds/x.ogg, taken from the
// game's sound list; derived from game data: kept next to the baked files, never in a repo). The first call of 461a50 (thiscall
// file system, std::string *name, std::string *path: opens the file and registers it as an effect through 48ece0) is repeated for
// every listed file under a key of its own, so each one goes through the game's own decoder once, as when it plays.
extern void T_00461a50(cpu_t *c) __attribute__((weak));
static void put_str(u32 at, const char *t) { u32 l = (u32)strlen(t); memset(G + at, 0, 0x1c); M32(at + 0x14) = l;
  if (l < 16) { memcpy(G + at + 4, t, l + 1); M32(at + 0x18) = 15; } else { memcpy(G + at + 0x40, t, l + 1); M32(at + 4) = at + 0x40; M32(at + 0x18) = l; } }
// (pop_snd_name, for game_sound_played: the effect's name - the std::string *name argument - during the whole call, because the game
// makes the effect's sound buffers after 48ece0 returns)
static void std_str(u32 at, char *out, size_t n) { u32 l = M32(at + 0x14), cap = M32(at + 0x18); if (l >= n) l = (u32)n - 1; memcpy(out, G + (cap >= 16 ? M32(at + 4) : at + 4), l); out[l] = 0; }
extern const char *pop_snd_name;
void H_snd_reg(cpu_t *c) { cpu_t keep = *c; static char nmb[96]; const char *pn = pop_snd_name; std_str(M32(c->esp + 4), nmb, sizeof nmb); pop_snd_name = nmb;
#ifndef __vita__
  if (getenv("POP_SNDPLAYLOG")) fprintf(stderr, "[play] reg %s {\n", nmb);
#endif
  T_00461a50(c); (void)pn; // (stays set: the caller makes the effect's buffers right after this returns; the next registration replaces it)
#ifndef __vita__
  if (getenv("POP_SNDPLAYLOG")) fprintf(stderr, "[play] } reg\n");
#endif

#ifndef __vita__
  static int done; const char *lf = getenv("POP_SNDBAKE_LIST"); if (done || !lf || !getenv("POP_SNDBAKE")) return; done = 1;
  FILE *f = fopen(lf, "r"); if (!f) return; char line[300]; int n = 0; u32 str = galloc(1024); if (!str) { fclose(f); return; }
  while (fgets(line, sizeof line, f)) { size_t l = strcspn(line, "\r\n"); line[l] = 0; if (!l || l > 300) continue;
    char key[32]; snprintf(key, sizeof key, "pop86_bake_%d", n++); put_str(str, key); put_str(str + 0x200, line);
    cpu_t c2 = keep; c2.esp = keep.esp - 0x800; M32(c2.esp) = 0; M32(c2.esp + 4) = str; M32(c2.esp + 8) = str + 0x200;
    const char *o = cur_name; cur_name = line; T_00461a50(&c2); cur_name = o; fprintf(stderr, "[snd] bake list: %s -> %u\n", line, c2.eax & 255); }
  fclose(f); fprintf(stderr, "[snd] bake list: %d files\n", n);
#endif
}
void H_snd_load(cpu_t *c) { u32 nm = M32(c->esp + 4); const char *o = cur_name; cur_name = (const char *)(G + nm); T_0048ece0(c); cur_name = o; }
// 49b0e0 = ov_read (cdecl): who still calls it (POP_SNDLOG=1, summary at the end)
static struct { u32 ra, n; u64 bytes, us; } OVR[16];
void H_snd_ovread(cpu_t *c) { u32 ra = M32(c->esp); u64 a = host_tick(); T_0049b0e0(c);
  if (!logon()) return; int i = 0; while (i < 16 && OVR[i].ra && OVR[i].ra != ra) i++; if (i == 16) return; OVR[i].ra = ra; OVR[i].n++; OVR[i].bytes += c->eax; OVR[i].us += host_tick() - a; }
void snd_report(void) {
  if (pcm_dir()) fprintf(stderr, "[snd] pre-converted sounds: %u served (%.1f MB read), %u decoded by the game (no file), %u waits for the reader\n", n_served, b_served / 1048576.0, n_fallback, n_waits);
  if (!logon()) return; for (int i = 0; i < 16 && OVR[i].ra; i++) fprintf(stderr, "[snd] ov_read from %08x: %u calls, %.2f MB, %.0f ms\n", OVR[i].ra, OVR[i].n, OVR[i].bytes / 1048576.0, OVR[i].us / 1000.0); }

// native/pizza/jpeg.c: JPEG pictures decoded by native libjpeg-turbo instead of the game's own libjpeg 6b (2026-12-23;
// port/SPEEDUP_GUIDE.md). On the Vita the game's decoding (4e9110 = jpeg_idct_islow, 4e34b0 / 4e5640 ...) cost 100-500 ms per picture
// at level loads and when new pictures come up while playing.
// The image loader 4bef20 (thiscall image, name, ...) opens name (".jpg": jpeg_CreateDecompress version 62, the game's source manager,
// jpeg_read_header, out_color_space = JCS_RGB, jpeg_start_decompress), allocates the image at the JPEG's size, then 4d0c00 (thiscall
// jpeg wrapper, image {w, ?, pitch, bits}) reads every scanline into the image as B, G, R, 0xff and finishes; 4d0e90 destroys the
// decoder (jpeg_destroy: fine in any state). Here 4d0c00 is skipped when the same file, read from the game's archive (PizzaFrenzy.saf:
// "FFAS", 1, table offset; table: 1, 16 bytes, count, then {offset, size, 16 bytes, name length, name}), decodes natively to the same
// size: libjpeg-turbo's default decoding (accurate integer IDCT, fancy upsampling) is meant to give libjpeg 6b's bytes; checked on
// the PC (POP_JPEGCHECK=1 compares every picture with the game's decoder). Anything else (not in the archive, other sizes, a decoding
// error): the game's code. Off: POP_JPEG=0 (PC), nojpeg.txt (Vita).
#include "../common.h"
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#include <jpeglib.h>
extern void T_004bef20(cpu_t *c) __attribute__((weak)); extern void T_004d0c00(cpu_t *c) __attribute__((weak));
FILE *pop_open_game(const char *rel);

typedef struct { char *name; u32 off, size; } safe;
static safe *S; static int ns = -1; static FILE *saf;
static void norm(const char *a, char *o, size_t n) { size_t i = 0; if (a[0] == '.' && (a[1] == '/' || a[1] == '\\')) a += 2;
  for (; *a && i + 1 < n; a++) { char ch = *a == '\\' ? '/' : *a; o[i++] = (char)(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch); } o[i] = 0; }
static int cmp_safe(const void *a, const void *b) { return strcmp(((const safe *)a)->name, ((const safe *)b)->name); }
static void saf_open(void) {
  ns = 0; saf = pop_open_game("PizzaFrenzy.saf"); if (!saf) return; u8 h[12]; if (fread(h, 1, 12, saf) != 12 || memcmp(h, "FFAS", 4)) return;
  u32 toc = h[8] | h[9] << 8 | h[10] << 16 | (u32)h[11] << 24; fseek(saf, 0, SEEK_END); long end = ftell(saf); if (end <= (long)toc) return;
  u32 n = (u32)end - toc; u8 *t = malloc(n); fseek(saf, toc, SEEK_SET); if (!t || fread(t, 1, n, saf) != n) { free(t); return; }
  u32 cnt = t[20] | t[21] << 8 | t[22] << 16 | (u32)t[23] << 24, p = 24; S = calloc(cnt ? cnt : 1, sizeof *S); if (!S) { free(t); return; }
  for (u32 i = 0; i < cnt && p + 26 <= n; i++) { u32 off = t[p] | t[p + 1] << 8 | t[p + 2] << 16 | (u32)t[p + 3] << 24, sz = t[p + 4] | t[p + 5] << 8 | t[p + 6] << 16 | (u32)t[p + 7] << 24;
    u32 ln = t[p + 24] | t[p + 25] << 8; if (p + 26 + ln > n || !ln) break; char nm[512]; norm((const char *)t + p + 26, nm, sizeof nm);
    S[ns].name = strdup(nm); S[ns].off = off; S[ns].size = sz; ns++; p += 26 + ln; }
  free(t); qsort(S, (size_t)ns, sizeof *S, cmp_safe); }
static u8 *saf_read(const char *name, u32 *size) { if (ns < 0) saf_open(); if (!ns) return 0; char k[512]; norm(name, k, sizeof k); safe key = { k, 0, 0 };
  safe *e = bsearch(&key, S, (size_t)ns, sizeof *S, cmp_safe); if (!e) return 0; u8 *b = malloc(e->size ? e->size : 1); if (!b) return 0;
  fseek(saf, e->off, SEEK_SET); if (fread(b, 1, e->size, saf) != e->size) { free(b); return 0; } *size = e->size; return b; }

typedef struct { struct jpeg_error_mgr m; jmp_buf jb; } jerr;
static void j_exit(j_common_ptr ci) { longjmp(((jerr *)ci->err)->jb, 1); }
static void j_msg(j_common_ptr ci) { (void)ci; }
// decodes into out (w * h * 4, rows of B, G, R, 0xff), 0 on any problem. Big pictures are decoded in three bands on cores 0/1/2
// (par.c): each band has its own decoder that skips the rows above it (jpeg_skip_scanlines: entropy decoding only) and decodes its own.
typedef void (*par_fn)(void *a, int y0, int y1); void par_rows(int n, par_fn fn, void *a);
typedef struct { const u8 *b; u32 n; int w, h; u8 *out; volatile int bad; } jjob;
static void band(void *a, int y0, int y1) { jjob *j = a; struct jpeg_decompress_struct ci; jerr e; u8 *volatile row = 0;
  ci.err = jpeg_std_error(&e.m); e.m.error_exit = j_exit; e.m.output_message = j_msg;
  if (setjmp(e.jb)) { jpeg_destroy_decompress(&ci); free(row); j->bad = 1; return; }
  jpeg_create_decompress(&ci); jpeg_mem_src(&ci, (unsigned char *)j->b, j->n); jpeg_read_header(&ci, TRUE); ci.out_color_space = JCS_RGB; jpeg_start_decompress(&ci);
  if (ci.output_components != 3 || (int)ci.output_width != j->w || (int)ci.output_height != j->h) { jpeg_destroy_decompress(&ci); j->bad = 1; return; }
  row = malloc((size_t)j->w * 3); if (!row) { jpeg_destroy_decompress(&ci); j->bad = 1; return; }
  if (y0 > 0 && jpeg_skip_scanlines(&ci, (JDIMENSION)y0) != (JDIMENSION)y0) { jpeg_destroy_decompress(&ci); free(row); j->bad = 1; return; }
  while ((int)ci.output_scanline < y1) { u8 *rp = row; JSAMPROW r[1] = { rp }; u32 y = ci.output_scanline; if (jpeg_read_scanlines(&ci, r, 1) != 1) { j->bad = 1; break; }
    u8 *o = j->out + (size_t)y * j->w * 4; for (int x = 0; x < j->w; x++, o += 4, rp += 3) { o[0] = rp[2]; o[1] = rp[1]; o[2] = rp[0]; o[3] = 0xff; } }
  jpeg_destroy_decompress(&ci); free(row); }
static u8 *decode(const u8 *b, u32 n, int *w, int *h) {
  struct jpeg_decompress_struct ci; jerr e; ci.err = jpeg_std_error(&e.m); e.m.error_exit = j_exit; e.m.output_message = j_msg;
  if (setjmp(e.jb)) { jpeg_destroy_decompress(&ci); return 0; }
  jpeg_create_decompress(&ci); jpeg_mem_src(&ci, (unsigned char *)b, n); jpeg_read_header(&ci, TRUE); *w = (int)ci.image_width; *h = (int)ci.image_height; jpeg_destroy_decompress(&ci);
  if (*w <= 0 || *h <= 0) return 0;
  jjob j = { b, n, *w, *h, malloc((size_t)*w * *h * 4), 0 }; if (!j.out) return 0;
  static int par = -1; if (par < 0) { const char *ev = getenv("POP_JPEGBANDS"); par = ev ? *ev == '1' : 1; }
  if (par && (s64)*w * *h >= 120000) par_rows(*h, band, &j); else band(&j, 0, *h);
  if (j.bad) { free(j.out); return 0; } return j.out;
}
// decoded pictures kept by name (the game loads some again and again: a stage background 11 times in a row), 16 MB, oldest out first
typedef struct { char name[160]; int w, h; u8 *px; u64 used; } jcache;
static jcache JC[48]; static size_t jc_bytes; static u64 jc_tick;
static jcache *jc_find(const char *nm) { char k[512]; norm(nm, k, sizeof k); for (int i = 0; i < 48; i++) if (JC[i].px && !strcmp(JC[i].name, k)) { JC[i].used = ++jc_tick; return &JC[i]; } return 0; }
static void jc_put(const char *nm, int w, int h, const u8 *px) { size_t sz = (size_t)w * h * 4; char k[512]; norm(nm, k, sizeof k); if (sz > 4u << 20 || strlen(k) >= sizeof JC[0].name) return;
  for (;;) { int free_i = -1, old = -1; for (int i = 0; i < 48; i++) { if (!JC[i].px) { if (free_i < 0) free_i = i; } else if (old < 0 || JC[i].used < JC[old].used) old = i; }
    if (free_i >= 0 && jc_bytes + sz <= (16u << 20)) { u8 *m = malloc(sz); if (!m) return; memcpy(m, px, sz); snprintf(JC[free_i].name, sizeof JC[0].name, "%s", k); JC[free_i].w = w; JC[free_i].h = h; JC[free_i].px = m; JC[free_i].used = ++jc_tick; jc_bytes += sz; return; }
    if (old < 0) return; free(JC[old].px); JC[old].px = 0; jc_bytes -= (size_t)JC[old].w * JC[old].h * 4; } }

static int on = -1, chk; static char cur[512]; static u32 n_nat, n_game, n_bad, n_hit; static u64 us_nat;
void H_img_load(cpu_t *c) { u32 nm = M32(c->esp + 4); char o[512]; memcpy(o, cur, sizeof o); snprintf(cur, sizeof cur, "%s", nm ? (const char *)(G + nm) : ""); T_004bef20(c); memcpy(cur, o, sizeof o); }
void H_jpeg_read(cpu_t *c) {
  if (on < 0) {
#ifdef __vita__
    on = !host_flag("nojpeg.txt"); chk = 0;
#else
    const char *ev = getenv("POP_JPEG"); on = !(ev && *ev == '0'); ev = getenv("POP_JPEGCHECK"); chk = ev && *ev == '1';
#endif
  }
  u32 ci = c->ecx, img = M32(c->esp + 4); int iw = (int)M32(img), pitch = (int)M32(img + 8); u32 bits = M32(img + 12);
  int ow = (int)M32(ci + 0x5c), oh = (int)M32(ci + 0x60), sl = (int)M32(ci + 0x78);
  if (!on || !cur[0] || sl != 0 || ow != iw || ow <= 0 || oh <= 0 || pitch < iw) { n_game++; T_004d0c00(c); return; }
  if (!chk) { jcache *hit = jc_find(cur); if (hit && hit->w == ow && hit->h == oh) { u64 t0 = host_tick();
      for (int y = 0; y < oh; y++) memcpy(G + bits + (size_t)pitch * y * 4, hit->px + (size_t)y * ow * 4, (size_t)ow * 4); us_nat += host_tick() - t0; n_nat++; n_hit++; c->esp += 8; return; } }
  u64 t0 = host_tick(); u32 n = 0; u8 *f = saf_read(cur, &n); u64 t1 = host_tick(); int w = 0, h = 0; u8 *px = f ? decode(f, n, &w, &h) : 0; free(f);
  { u64 t2 = host_tick(); if (t2 - t0 > 15000) fprintf(stderr, "[jpeg] %s %dx%d: read %.1f ms, decode %.1f ms\n", cur, w, h, (t1 - t0) / 1000.0, (t2 - t1) / 1000.0); }
  if (getenv("POP_ZOOMLOG")) fprintf(stderr, "[jpeg] %s %dx%d %u bytes\n", cur, w, h, n);
  if (!px || w != ow || h != oh) { free(px); n_game++; T_004d0c00(c); return; }
  if (chk) { cpu_t c2 = *c; T_004d0c00(&c2); u32 bad = 0; int fx = -1, fy = -1;
    for (int y = 0; y < h; y++) { const u8 *g = G + bits + (size_t)pitch * y * 4, *m = px + (size_t)y * w * 4; for (int i = 0; i < w * 4; i++) if (g[i] != m[i]) { if (!bad) { fx = i / 4; fy = y; } bad++; } }
    if (bad) { n_bad++; fprintf(stderr, "[jpeg] %s %dx%d: %u bytes differ, first at %d,%d\n", cur, w, h, bad, fx, fy); }
    free(px); us_nat += host_tick() - t0; n_nat++; c->esp += 8; return; }
  for (int y = 0; y < h; y++) memcpy(G + bits + (size_t)pitch * y * 4, px + (size_t)y * w * 4, (size_t)w * 4);
  jc_put(cur, w, h, px); free(px); us_nat += host_tick() - t0; n_nat++; c->esp += 8;
}
void jpeg_report(void) { if (n_nat || n_game) { fprintf(stderr, "[jpeg] pictures decoded natively: %u (%u from memory; %.1f ms), by the game's code: %u", n_nat, n_hit, us_nat / 1000.0, n_game);
  if (chk) fprintf(stderr, "; checked against the game: %u differ", n_bad); fprintf(stderr, "\n"); } }

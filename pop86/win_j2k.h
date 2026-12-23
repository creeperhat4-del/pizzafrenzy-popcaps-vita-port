// win_j2k.h: j2k-codec.dll (the JPEG 2000 decoder Peggle and other SexyApp games load at run time) on top of OpenJPEG.
// API (stdcall): getVersion, Unlock(key), OpenCustom(source, {seek, read, close}), OpenFile(name), Close(img), GetInfo(img, &w, &h, &comp),
// GetResolutionDimensions(img, level, &w, &h), Decode(img, &buffer, &size, options, &pitch) -> 32-bit pixels (B, G, R, A in memory),
// getLastError, getErrorStr(code). The whole stream is read at Open and decoded there.
#include <openjpeg.h>
#ifdef __vita__
#include <malloc.h>
#endif
typedef struct { int used, w, h, comp; u32 *px; } j2img; static j2img J2[8]; static int j2err;
static const char *J2N[] = {"_J2K_getVersion@0", "_J2K_Unlock@4", "_J2K_OpenCustom@8", "_J2K_OpenFile@4", "_J2K_Close@4", "_J2K_GetInfo@16", "_J2K_GetResolutionDimensions@16", "_J2K_Decode@20", "_J2K_getLastError@0", "_J2K_getErrorStr@4", 0};
static u32 j2k_addr(const char *s) { for (u32 k = 0; J2N[k]; k++) if (!strcmp(J2N[k], s)) return 0xF4000000u + 4 * k; lg("[j2k] unknown function %s\n", s); return 0; }
typedef struct { const u8 *d; size_t n, p; } j2mem;
static OPJ_SIZE_T j2_read(void *b, OPJ_SIZE_T n, void *u) { j2mem *m = u; if (m->p >= m->n) return (OPJ_SIZE_T)-1; if (n > m->n - m->p) n = m->n - m->p; memcpy(b, m->d + m->p, n); m->p += n; return n; }
static OPJ_OFF_T j2_skip(OPJ_OFF_T n, void *u) { j2mem *m = u; if (n < 0 && (size_t)-n > m->p) n = -(OPJ_OFF_T)m->p; if (n > 0 && (size_t)n > m->n - m->p) n = (OPJ_OFF_T)(m->n - m->p); m->p += (size_t)n; return n; }
static OPJ_BOOL j2_seek(OPJ_OFF_T n, void *u) { j2mem *m = u; if (n < 0 || (size_t)n > m->n) return OPJ_FALSE; m->p = (size_t)n; return OPJ_TRUE; }
static void j2_msg(const char *m, void *u) { (void)u; lg("[j2k] openjpeg: %s", m); }
static int j2_decode(const u8 *d, size_t n, j2img *o) { // JP2 box or raw codestream
  OPJ_CODEC_FORMAT f = n > 4 && d[0] == 0xff && d[1] == 0x4f ? OPJ_CODEC_J2K : OPJ_CODEC_JP2; opj_codec_t *cd = opj_create_decompress(f); opj_dparameters_t pr; opj_set_default_decoder_parameters(&pr); opj_set_error_handler(cd, j2_msg, 0);
  opj_image_t *im = 0; int ok = 0; j2mem m = {d, n, 0}; opj_stream_t *st = opj_stream_default_create(OPJ_TRUE); opj_stream_set_user_data(st, &m, 0); opj_stream_set_user_data_length(st, n);
  opj_stream_set_read_function(st, j2_read); opj_stream_set_skip_function(st, j2_skip); opj_stream_set_seek_function(st, j2_seek);
  if (opj_setup_decoder(cd, &pr) && opj_read_header(st, cd, &im) && opj_decode(cd, st, im) && opj_end_decompress(cd, st) && im->numcomps >= 1) {
    int w = (int)im->comps[0].w, h = (int)im->comps[0].h, nc = (int)im->numcomps; o->w = w; o->h = h; o->comp = nc; o->px = malloc((size_t)w * h * 4);
    for (int i = 0; i < w * h; i++) { int r = im->comps[0].data[i], g = nc >= 3 ? im->comps[1].data[i] : r, b = nc >= 3 ? im->comps[2].data[i] : r, a = nc == 4 ? im->comps[3].data[i] : nc == 2 ? im->comps[1].data[i] : 255;
      o->px[i] = (u32)(a & 255) << 24 | (u32)(r & 255) << 16 | (u32)(g & 255) << 8 | (u32)(b & 255); }
    ok = 1; }
  if (im) opj_image_destroy(im); opj_stream_destroy(st); opj_destroy_codec(cd); return ok; }
static u32 j2_open(u8 *d, size_t n) { int i = 0; while (i < 8 && J2[i].used) i++; if (i == 8) { j2err = 2; free(d); return 0; } memset(&J2[i], 0, sizeof J2[i]);
  if (!j2_decode(d, n, &J2[i])) { free(d); j2err = 3; lg("[j2k] could not decode (%u bytes)\n", (unsigned)n);
#ifdef __vita__
  { struct mallinfo mi = mallinfo(); lg("[j2k] host heap: %u KB taken of %u KB, largest free piece? free total %u KB\n", (unsigned)mi.uordblks >> 10, (unsigned)mi.arena >> 10, (unsigned)mi.fordblks >> 10); }
#endif
  return 0; } free(d); J2[i].used = 1; if (g_trace) lg("[j2k] image %dx%d, %d parts (%u bytes), host heap %u KB\n", J2[i].w, J2[i].h, J2[i].comp, (unsigned)n, heap_kb()); return 0x7600 + 4 * (u32)i; }
static j2img *j2h(u32 h) { return h >= 0x7600 && h < 0x7620 && J2[(h - 0x7600) / 4].used ? &J2[(h - 0x7600) / 4] : 0; }
static void j2k_call(cpu_t *c, u32 k) {
  j2img *im; if (g_trace > 1) lg("[j2k] %s\n", J2N[k < 10 ? k : 0]);
  switch (k) {
  case 0: RET(0x150000, 0); case 1: RET(0, 1);
  case 2: { u32 src = ARG(0), cb = ARG(1), rd = M32(cb + 4); size_t n = 0, cap = 1 << 16; u8 *d = malloc(cap); u32 tmp = galloc(65536); // read the whole stream through the game's callback
    for (;;) { s32 got = (s32)guest(c, rd, 3, tmp, 65536u, src); if (got <= 0) break; if (n + (size_t)got > cap) { cap = (n + (size_t)got) * 2; d = realloc(d, cap); } memcpy(d + n, G + tmp, (size_t)got); n += (size_t)got; if (got < 65536) break; }
    gfree(tmp); RET(j2_open(d, n), 2); }
  case 3: { FILE *f = openw(STR(ARG(0)), 0, 0); if (!f) { j2err = 7; RET(0, 1); } fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); fseek(f, 0, SEEK_SET); u8 *d = malloc(n ? n : 1); n = fread(d, 1, n, f); fclose(f); RET(j2_open(d, n), 1); }
  case 4: if ((im = j2h(ARG(0)))) { free(im->px); im->used = 0; } RET(0, 1);
  case 5: if (!(im = j2h(ARG(0)))) RET(5, 4); if (ARG(1)) M32(ARG(1)) = (u32)im->w; if (ARG(2)) M32(ARG(2)) = (u32)im->h; if (ARG(3)) M32(ARG(3)) = (u32)im->comp; RET(0, 4);
  case 6: if (!(im = j2h(ARG(0)))) RET(5, 4); { int l = (int)ARG(1); if (ARG(2)) M32(ARG(2)) = (u32)((im->w + (1 << l) - 1) >> l); if (ARG(3)) M32(ARG(3)) = (u32)((im->h + (1 << l) - 1) >> l); } RET(0, 4);
  case 7: { if (!(im = j2h(ARG(0)))) RET(5, 5); u32 pb = ARG(1), ps = ARG(2), pp = ARG(4), pitch = pp && M32(pp) ? M32(pp) : (u32)im->w * 4, need = pitch * (u32)im->h;
    if (!M32(pb)) { M32(pb) = galloc(need); } else if (ps && M32(ps) < need) RET(12, 5); if (ps) M32(ps) = need; u32 dst = M32(pb);
    for (int y = 0; y < im->h; y++) memcpy(G + dst + (u32)y * pitch, im->px + (size_t)y * im->w, (size_t)im->w * 4); RET(0, 5); }
  case 8: RET((u32)j2err, 0);
  case 9: { static u32 s; if (!s) { s = galloc(32); strcpy(STR(s), "J2K error"); } RET(s, 1); }
  }
  die(c, "j2k function %u", k);
}

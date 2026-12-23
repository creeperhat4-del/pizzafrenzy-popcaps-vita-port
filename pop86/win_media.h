// Windows' sound files (mmio), codecs (acm: Microsoft ADPCM, IMA ADPCM, MP3) and DirectSound with an own mixer
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_NO_SIMD_
#include "minimp3.h"
// ---- mmio: the whole file is read into guest memory, every buffer pointer points into it
typedef struct { u32 d, n, p; int used; } mmf; static mmf MM[64];
W(mmioOpenA) {
  int k = 1; while (k < 64 && MM[k].used) k++; u32 in = ARG(1); if (k == 64) RET(0, 3);
  if (!ARG(0)) { if (!in || M32(in + 4) != 0x204d454d) RET(0, 3); MM[k] = (mmf){M32(in + 24), M32(in + 20), 0, 2}; RET(0x900 + k, 3); }
  FILE *f = wopen(STR(ARG(0)), "rb"); if (!f) { lg("[mmio] no %s\n", STR(ARG(0))); RET(0, 3); }
  fseek(f, 0, SEEK_END); u32 n = (u32)ftell(f); rewind(f); u32 d = galloc(n + 4); n = (u32)fread(G + d, 1, n, f); fclose(f); MM[k] = (mmf){d, n, 0, 1}; RET(0x900 + k, 3);
}
static mmf *mf_(u32 h) { return h > 0x900 && h < 0x940 && MM[h - 0x900].used ? &MM[h - 0x900] : 0; }
W(mmioClose) { mmf *m = mf_(ARG(0)); if (m) { if (m->used == 1) gfree(m->d); m->used = 0; } RET(0, 2); }
W(mmioRead) { mmf *m = mf_(ARG(0)); if (!m) RET(-1, 3); u32 n = ARG(2); if (n > m->n - m->p) n = m->n - m->p; memcpy(G + ARG(1), G + m->d + m->p, n); m->p += n; RET(n, 3); }
W(mmioSeek) { mmf *m = mf_(ARG(0)); if (!m) RET(-1, 3); s32 b = ARG(2) == 0 ? 0 : ARG(2) == 1 ? (s32)m->p : (s32)m->n, p = b + (s32)ARG(1); if (p < 0 || p > (s32)m->n) RET(-1, 3); m->p = (u32)p; RET(p, 3); }
W(mmioDescend) { // MMCKINFO: ckid, cksize, fccType, dwDataOffset, dwFlags
  mmf *m = mf_(ARG(0)); u32 ck = ARG(1), par = ARG(2), fl = ARG(3), want = M32(ck), form = M32(ck + 8), end; if (!m) RET(11, 4); end = par ? M32(par + 12) + M32(par + 4) : m->n; if (end > m->n) end = m->n;
  if (fl & 0x20) want = 0x46464952; if (fl & 0x40) want = 0x5453494c;
  for (;;) { if (m->p + 8 > end) RET(265, 4); u32 id = M32(m->d + m->p), z = M32(m->d + m->p + 4), list = id == 0x46464952 || id == 0x5453494c, ty = list ? M32(m->d + m->p + 8) : 0;
    if (!(fl & 0x70) || (id == want && (!(fl & 0x60) || ty == form))) { M32(ck) = id; M32(ck + 4) = z; M32(ck + 8) = ty; M32(ck + 12) = m->p + 8; M32(ck + 16) = 0; m->p += list ? 12 : 8; RET(0, 4); }
    m->p += 8 + ((z + 1) & ~1u); }
}
W(mmioAscend) { mmf *m = mf_(ARG(0)); u32 ck = ARG(1); if (!m) RET(11, 3); m->p = M32(ck + 12) + ((M32(ck + 4) + 1) & ~1u); if (m->p > m->n) m->p = m->n; RET(0, 3); }
W(mmioGetInfo) { mmf *m = mf_(ARG(0)); u32 i = ARG(1); if (!m) RET(11, 3); memset(G + i, 0, 72); M32(i + 20) = m->n; M32(i + 24) = m->d; M32(i + 28) = m->d + m->p; M32(i + 32) = M32(i + 36) = m->d + m->n; M32(i + 68) = ARG(0); RET(0, 3); }
W(mmioSetInfo) { mmf *m = mf_(ARG(0)); if (!m) RET(11, 3); m->p = M32(ARG(1) + 28) - m->d; RET(0, 3); }
W(mmioAdvance) { mmf *m = mf_(ARG(0)); u32 i = ARG(1); if (!m) RET(11, 3); if (i) { m->p = M32(i + 28) - m->d; M32(i + 32) = m->d + m->n; } RET(0, 3); } // (at the end nothing more comes: the game sees next == end)
// ---- codecs
typedef struct { int used, tag, ch, align, spb, och, obits; mp3dec_t mp3; u8 *in; u32 nin; s16 *pcm; u32 npcm, ppcm; } codec; static codec *AC[64];
static int cl16(int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }
static const s16 ms_ad[16] = {230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230}, ms_c1[7] = {256, 512, 0, 192, 240, 460, 392}, ms_c2[7] = {0, -256, 0, 64, 0, -208, -232};
static const s16 ima_st[89] = {7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
static const s8 ima_ix[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
static u32 ms_block(const u8 *s, u32 n, int ch, s16 *o) { // one block; returns the samples per channel
  if (n < (u32)(7 * ch)) return 0; int c1[2], c2[2], d[2], a[2], b[2]; const u8 *e = s + n; s16 *o0 = o;
  for (int k = 0; k < ch; k++) { int p = *s++; if (p > 6) p = 0; c1[k] = ms_c1[p]; c2[k] = ms_c2[p]; } for (int k = 0; k < ch; k++, s += 2) d[k] = (s16)(s[0] | s[1] << 8); for (int k = 0; k < ch; k++, s += 2) a[k] = (s16)(s[0] | s[1] << 8); for (int k = 0; k < ch; k++, s += 2) b[k] = (s16)(s[0] | s[1] << 8);
  for (int k = 0; k < ch; k++) *o++ = (s16)b[k]; for (int k = 0; k < ch; k++) *o++ = (s16)a[k];
  for (int k = 0; s < e; s++) for (int h = 4; h >= 0; h -= 4) { int q = *s >> h & 15, v = (a[k] * c1[k] + b[k] * c2[k]) >> 8; v = cl16(v + (q & 8 ? q - 16 : q) * d[k]); b[k] = a[k]; a[k] = v; *o++ = (s16)v; d[k] = ms_ad[q] * d[k] >> 8; if (d[k] < 16) d[k] = 16; if (++k == ch) k = 0; }
  return (u32)(o - o0) / (u32)ch;
}
static u32 ima_block(const u8 *s, u32 n, int ch, s16 *o) {
  if (n < (u32)(4 * ch)) return 0; int v[2], x[2]; for (int k = 0; k < ch; k++, s += 4) { v[k] = (s16)(s[0] | s[1] << 8); x[k] = s[2] > 88 ? 88 : s[2]; o[k] = (s16)v[k]; } n -= (u32)(4 * ch); u32 m = 1;
  for (; n >= (u32)(4 * ch); n -= (u32)(4 * ch), m += 8) for (int k = 0; k < ch; k++, s += 4) for (int j = 0; j < 8; j++) { int q = s[j >> 1] >> (j & 1 ? 4 : 0) & 15, st = ima_st[x[k]], df = st >> 3; if (q & 4) df += st; if (q & 2) df += st >> 1; if (q & 1) df += st >> 2; v[k] = cl16(q & 8 ? v[k] - df : v[k] + df); x[k] += ima_ix[q & 7]; if (x[k] < 0) x[k] = 0; if (x[k] > 88) x[k] = 88; o[(m + (u32)j) * (u32)ch + (u32)k] = (s16)v[k]; }
  return m;
}
static u32 blk_samples(codec *a, u32 n) { int ch = a->ch; return a->tag == 2 ? (n < (u32)(7 * ch) ? 0 : (n - 7 * (u32)ch) * 2 / (u32)ch + 2) : n < (u32)(4 * ch) ? 0 : (n - 4 * (u32)ch) * 2 / (u32)ch + 1; }
W(acmStreamOpen) {
  u32 s = ARG(2), d = ARG(3); int tag = M16(s), k = 1; if ((tag != 2 && tag != 0x11 && tag != 0x55) || M16(d) != 1 || M16(d + 14) != 16 || M32(d + 4) != M32(s + 4)) { lg("[acm] format %x -> %x %u Hz %u bits: no\n", tag, M16(d), M32(d + 4), M16(d + 14)); RET(512, 8); }
  if (ARG(7) & 1) RET(0, 8); while (k < 64 && AC[k]) k++; if (k == 64) RET(512, 8);
  codec *a = AC[k] = calloc(1, sizeof *a); a->tag = tag; a->ch = M16(s + 2); a->align = M16(s + 12); a->och = M16(d + 2); if (tag == 0x55) { mp3dec_init(&a->mp3); a->in = malloc(65536); a->pcm = malloc(MINIMP3_MAX_SAMPLES_PER_FRAME * 2); } else a->pcm = malloc((size_t)a->align * 4 + 64); M32(ARG(0)) = 0xA00 + (u32)k; RET(0, 8);
}
static codec *ac(u32 h) { return h > 0xA00 && h < 0xA40 ? AC[h - 0xA00] : 0; }
W(acmStreamClose) { codec *a = ac(ARG(0)); if (a) { free(a->in); free(a->pcm); free(a); AC[ARG(0) - 0xA00] = 0; } RET(0, 2); }
W(acmStreamSize) { // (bytes of one side for the bytes of the other)
  codec *a = ac(ARG(0)); if (!a) RET(5, 4); u32 n = ARG(1), r, o = 2 * (u32)a->och; if (a->tag == 0x55) r = ARG(3) & 1 ? n / 8 + 512 : n * 24 + 4608; else { u32 b = (u32)a->align, s = blk_samples(a, b) * o; r = ARG(3) & 1 ? (n / s ? n / s : 1) * b : (n + b - 1) / b * s; } M32(ARG(2)) = r; RET(0, 4);
}
W(acmStreamPrepareHeader) { M32(ARG(1) + 4) |= 0x20000; RET(0, 3); } W(acmStreamUnprepareHeader) { M32(ARG(1) + 4) &= ~0x20000u; RET(0, 3); }
static void put_pcm(codec *a, s16_ **o, const s16 *p, u32 n) { if (a->och == a->ch) { memcpy(*o, p, n * 2 * (u32)a->ch); *o += n * (u32)a->ch; } else if (a->och == 1) for (; n--; p += 2) *(*o)++ = (s16)((p[0] + p[1]) >> 1); else for (; n--; p++) { *(*o)++ = *p; *(*o)++ = *p; } }
W(acmStreamConvert) {
  codec *a = ac(ARG(0)); u32 h = ARG(1); if (!a) RET(5, 3); const u8 *s = G + M32(h + 12); u32 n = M32(h + 16), used = 0, room = M32(h + 32) / (2 * (u32)a->och); s16_ *o = (s16_ *)(G + M32(h + 28)), *o0 = o;
  if (a->tag != 0x55) { while (used < n) { u32 b = n - used < (u32)a->align ? n - used : (u32)a->align, m = blk_samples(a, b); if ((b < (u32)a->align && (ARG(2) & 4)) || m > room) break; m = a->tag == 2 ? ms_block(s + used, b, a->ch, a->pcm) : ima_block(s + used, b, a->ch, a->pcm); put_pcm(a, &o, a->pcm, m); room -= m; used += b; } }
  else for (;;) {
    if (a->npcm > a->ppcm) { u32 m = a->npcm - a->ppcm; if (m > room) m = room; put_pcm(a, &o, a->pcm + a->ppcm * (u32)a->ch, m); a->ppcm += m; room -= m; if (a->npcm > a->ppcm) break; }
    u32 t = 65536 - a->nin; if (t > n - used) t = n - used; if (a->nin < 8192 && t) { memcpy(a->in + a->nin, s + used, t); a->nin += t; used += t; }
    if (!a->nin || (a->nin < 1500 && used == n && n > 0)) break; // (wait for a whole frame; a last call with nothing empties it)
    mp3dec_frame_info_t fi; int m = mp3dec_decode_frame(&a->mp3, a->in, (int)a->nin, a->pcm, &fi); if (!fi.frame_bytes) { a->nin = 0; break; } a->nin -= (u32)fi.frame_bytes; memmove(a->in, a->in + fi.frame_bytes, a->nin); a->npcm = (u32)m; a->ppcm = 0;
  }
  M32(h + 20) = used; M32(h + 36) = (u32)((u8 *)o - (u8 *)o0); M32(h + 4) |= 1; RET(0, 3);
}
// ---- DirectSound: buffers in guest memory, mixed by the host's sound thread (snd_mix)
typedef struct { u32 used, d, n, rate, freq, ch, bits; s32 vol, pan; volatile int play, loop; volatile u32 pos, frac; volatile int gl, gr; u32 *ref; const char *nm; } sbuf; static sbuf SB[2048]; static int nsb = 1; // (nsb: the highest used + 1)
static void sgain(sbuf *b) { double v = b->vol <= -10000 ? 0 : __builtin_pow(10, b->vol / 2000.0), l = b->pan > 0 ? __builtin_pow(10, -b->pan / 2000.0) : 1, r = b->pan < 0 ? __builtin_pow(10, b->pan / 2000.0) : 1; b->gl = (int)(v * l * 4096); b->gr = (int)(v * r * 4096); }
void snd_mix(s16 *out, u32 n, u32 rate) {
  static int mx_[4096 * 2]; if (n > 4096) n = 4096; memset(mx_, 0, n * 8);
  for (int k = 1; k < nsb; k++) { sbuf *b = &SB[k]; if (!b->used || !b->play || !b->d) continue; u32 fb = b->ch * b->bits / 8, cnt = b->n / fb, p = b->pos / fb, fr = b->frac, st = (u32)((u64)b->freq * 65536 / rate); int gl = b->gl, gr = b->gr; if (p >= cnt) p = 0; const u8 *d = G + b->d;
    for (u32 i = 0; i < n; i++) { u32 q = p + 1 < cnt ? p + 1 : b->loop ? 0 : p; int l, r;
      #define SMP(x, c_) (b->bits == 16 ? ((const s16 *)d)[(x) * b->ch + (c_)] : (d[(x) * b->ch + (c_)] - 128) * 256)
      int l0 = SMP(p, 0), l1 = SMP(q, 0); l = l0 + ((l1 - l0) * (int)(fr >> 2) >> 14); if (b->ch == 2) { int r0 = SMP(p, 1), r1 = SMP(q, 1); r = r0 + ((r1 - r0) * (int)(fr >> 2) >> 14); } else r = l;
      mx_[2 * i] += l * gl >> 12; mx_[2 * i + 1] += r * gr >> 12; fr += st; p += fr >> 16; fr &= 65535; if (p >= cnt) { if (b->loop) p %= cnt; else { p = 0; b->play = 0; break; } } }
    b->frac = fr; b->pos = p * fb; }
  { extern void bass_mix(int *, u32, u32); bass_mix(mx_, n, rate); }
  for (u32 i = 0; i < 2 * n; i++) out[i] = (s16)cl16(mx_[i]);
}
// Sound names for game events (trophies): the game's native code sets pop_snd_name while it loads a named effect; the buffer made
// then (and its duplicates) keeps the name, and Play reports it to game_sound_played (weak; native/<game>/). POP_SNDPLAYLOG=1 (PC) logs plays.
// (set by the game's sound code: effect name, and the decoded size of the sound being registered)
const char *pop_snd_name; u32 pop_snd_size; void game_sound_played(const char *name) __attribute__((weak));
static void snd_played(const sbuf *b) { if (!b->nm) return;
#ifndef __vita__
  static int lg_ = -1; if (lg_ < 0) lg_ = getenv("POP_SNDPLAYLOG") != 0; if (lg_) fprintf(stderr, "[play] %.2f %s\n", host_us() / 1e6, b->nm);
#endif
  if (game_sound_played) game_sound_played(b->nm); }
static u32 newsbuf(sbuf *from) { int k = 1; while (k < 2048 && SB[k].used) k++; if (k == 2048) return 0; u32 o = comobj(5); M32(o + 8) = (u32)k; SB[k] = *from; SB[k].used = 1; if (k >= nsb) nsb = k + 1; return o; }
static void setfmt(sbuf *b, u32 f) { b->ch = M16(f + 2); b->freq = b->rate = M32(f + 4); b->bits = M16(f + 14); }
static void snd_call(cpu_t *c, u32 kind, u32 f) {
  u32 me = ARG(0); if (g_trace > 1) lg("[ds] %u.%u (%x %x %x %x)\n", kind, f, ARG(1), ARG(2), ARG(3), ARG(4)); if (kind == 4) switch (f) { // IDirectSound
    case 0: M32(ARG(2)) = me; M32(me + 4)++; RET(0, 3);
    case 3: { u32 d = ARG(1); sbuf b = {0}; b.n = M32(d + 8); if (M32(d + 16)) setfmt(&b, M32(d + 16)); else b.ch = 2, b.freq = b.rate = 44100, b.bits = 16; if (M32(d + 4) & 1) b.n = 0; b.nm = pop_snd_name && b.n == pop_snd_size ? strdup(pop_snd_name) : 0; // (only the buffers of the sound just decoded)
#ifndef __vita__
      if (getenv("POP_SNDPLAYLOG")) fprintf(stderr, "[play] create %u bytes, name %s\n", b.n, b.nm ? b.nm : "-");
#endif
      if (b.n) { b.d = galloc(b.n + 16); memset(G + b.d, b.bits == 8 ? 128 : 0, b.n + 16); b.ref = malloc(4); *b.ref = 1; } sgain(&b); u32 o = newsbuf(&b); M32(ARG(2)) = o; RET(o ? 0 : 0x8878000a, 4); }
    case 4: { u32 p = ARG(1), z = M32(p); memset(G + p + 4, 0, z > 4 && z <= 96 ? z - 4 : 0); if (z >= 96) { M32(p + 4) = 0xf5f; M32(p + 8) = 100; M32(p + 12) = 100000; M32(p + 16) = 1; M32(p + 20) = M32(p + 24) = M32(p + 28) = M32(p + 32) = M32(p + 36) = M32(p + 40) = 64; } RET(0, 2); }
    case 5: { sbuf b = SB[M32(ARG(1) + 8)]; b.play = 0; b.pos = b.frac = 0; if (b.ref) ++*b.ref; u32 o = newsbuf(&b); M32(ARG(2)) = o; RET(o ? 0 : 0x8878000a, 3); }
    case 6: RET(0, 3); case 7: RET(0, 1); case 8: M32(ARG(1)) = 4; RET(0, 2); case 9: case 10: RET(0, 2); }
  if (kind == 6) RET(0, f == 3 ? 3 : 3); // IDirectSoundNotify
  sbuf *b = &SB[M32(me + 8)]; switch (f) { // IDirectSoundBuffer
    case 0: { u32 v = M32(ARG(1)); if (v == 0xb0210783) { M32(ARG(2)) = comobj(6); RET(0, 3); } if (v == 0x279afa83 || v == 0x6825a449 || v == 0) { M32(ARG(2)) = me; M32(me + 4)++; RET(0, 3); } M32(ARG(2)) = 0; RET(0x80004002, 3); }
    case 3: { u32 p = ARG(1); M32(p + 4) = 0xe0 | 8; M32(p + 8) = b->n; M32(p + 12) = 0; M32(p + 16) = 0; RET(0, 2); }
    case 4: { u32 p = b->pos, w = b->play && b->n ? (p + b->freq * b->ch * b->bits / 8 / 66 / 4 * 4) % b->n : p; if (ARG(1)) M32(ARG(1)) = p; if (ARG(2)) M32(ARG(2)) = w; RET(0, 3); }
    case 5: { u32 p = ARG(1); if (p && ARG(2) >= 16) { memset(G + p, 0, ARG(2) < 18 ? ARG(2) : 18); M16(p) = 1; M16(p + 2) = b->ch; M32(p + 4) = b->rate; M32(p + 8) = b->rate * b->ch * b->bits / 8; M16(p + 12) = b->ch * b->bits / 8; M16(p + 14) = b->bits; } if (ARG(3)) M32(ARG(3)) = 18; RET(0, 4); }
    case 6: M32(ARG(1)) = (u32)b->vol; RET(0, 2); case 7: M32(ARG(1)) = (u32)b->pan; RET(0, 2); case 8: M32(ARG(1)) = b->freq; RET(0, 2); case 9: M32(ARG(1)) = b->play ? (b->loop ? 5 : 1) : 0; RET(0, 2); case 10: RET(0, 3);
    case 11: { u32 o = ARG(1), n = ARG(2), fl = ARG(7); if (fl & 1) o = b->pos; if (fl & 2) n = b->n; if (!b->d || o >= b->n || n > b->n) RET(0x80070057, 8); u32 n1 = n < b->n - o ? n : b->n - o; M32(ARG(3)) = b->d + o; M32(ARG(4)) = n1; if (ARG(5)) M32(ARG(5)) = n > n1 ? b->d : 0; if (ARG(6)) M32(ARG(6)) = n - n1; RET(0, 8); }
    case 12: b->loop = ARG(3) & 1; b->play = b->d != 0; snd_played(b); RET(0, 4); case 13: b->pos = b->n ? ARG(1) % b->n : 0; b->frac = 0; RET(0, 2); case 14: if (!b->d) setfmt(b, ARG(1)); RET(0, 2);
    case 15: b->vol = (s32)ARG(1); sgain(b); RET(0, 2); case 16: b->pan = (s32)ARG(1); sgain(b); RET(0, 2); case 17: b->freq = ARG(1) ? ARG(1) : b->rate; RET(0, 2); case 18: b->play = 0; RET(0, 1); case 19: RET(0, 5); case 20: RET(0, 1); }
  die(c, "DirectSound object %u, function %u", kind, f);
}
static void snd_release(u32 kind, u32 me) { if (kind == 5) { sbuf *b = &SB[M32(me + 8)]; b->play = 0; if (b->ref && !--*b->ref) { gfree(b->d); free(b->ref); } b->used = 0; b->d = 0; } }
W(DSOUND_ord1) { M32(ARG(1)) = comobj(4); host_sound(); RET(0, 3); }

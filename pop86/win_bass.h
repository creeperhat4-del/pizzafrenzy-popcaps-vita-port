// win_bass.h: the BASS sound library (2.0-2.3 calls, stdcall) on top of libopenmpt (music modules such as MO3) and libvorbisfile (OGG streams).
// Every BASS 2.x function name gets an address (SexyApp's loader refuses to start when one is missing). Functions no game has been seen
// calling log once and return 0. The music is mixed into the same output as DirectSound (snd_mix calls bass_mix). A lock keeps the sound
// thread and the game apart. Argument counts are the BASS 2.2/2.3 ones (offsets/positions: QWORD only where BASS 2.3 has QWORD).
#include <libopenmpt/libopenmpt.h>
#include <vorbis/vorbisfile.h>
#include <math.h>
typedef struct { openmpt_module *m; OggVorbis_File *ov; void *data; int used, play, paused, loop; float vol, pan, v0, v1; u64 t0, t1; int stop_at_end; float gv; u32 peak; } bchan;
static bchan BC[16]; static volatile int block_; static float gvol_ = 1, gmus_ = 1, gstr_ = 1, gsam_ = 1, maxvol_ = 100; static u32 berr_;
static void lk(void) { while (__atomic_test_and_set(&block_, __ATOMIC_ACQUIRE)) {} } static void ulk(void) { __atomic_clear(&block_, __ATOMIC_RELEASE); }
void bass_mix(int *mix, u32 n, u32 rate) { static s16 b[4096 * 2], t[4096 * 2]; if (n > 4096) n = 4096; lk(); u64 now = host_us();
  for (int k = 1; k < 16; k++) { bchan *h = &BC[k]; if (!h->used || !h->play || h->paused || (!h->m && !h->ov)) continue;
    if (h->t1) { if (now >= h->t1) { h->vol = h->v1; h->t1 = 0; if (h->stop_at_end) { h->play = 0; continue; } } else h->vol = h->v0 + (h->v1 - h->v0) * (float)(now - h->t0) / (float)(h->t1 - h->t0); }
    size_t got = 0;
    if (h->m) got = openmpt_module_read_interleaved_stereo(h->m, (s32)rate, n, b);
    else { // OGG: native rate assumed 44100 (all PopCap streams seen so far); mono is doubled
      vorbis_info *vi = ov_info(h->ov, -1); int ch = vi && vi->channels == 1 ? 1 : 2; size_t want = n * (size_t)ch * 2, have = 0; int bs;
      while (have < want) { long r = ov_read(h->ov, (char *)t + have, (int)(want - have), 0, 2, 1, &bs); if (r == 0 && h->loop && ov_raw_seek(h->ov, 0) == 0) continue; if (r <= 0) break; have += (size_t)r; }
      got = have / (2 * (size_t)ch); if (ch == 1) for (size_t i = 0; i < got; i++) b[2 * i] = b[2 * i + 1] = t[i]; else memcpy(b, t, got * 4); }
    float g = h->vol * gvol_ * (h->m ? gmus_ : gstr_); int gl = (int)(g * (h->pan > 0 ? 1 - h->pan : 1) * 4096), gr = (int)(g * (h->pan < 0 ? 1 + h->pan : 1) * 4096); u32 pk = 0;
    for (size_t i = 0; i < got; i++) { int l = b[2 * i] * gl >> 12, r = b[2 * i + 1] * gr >> 12; mix[2 * i] += l; mix[2 * i + 1] += r; u32 a = (u32)(l < 0 ? -l : l); if (a > pk) pk = a; }
    h->peak = pk; if (got < n && !h->loop) h->play = 0; }
  ulk(); }
static bchan *bh(u32 x) { return x > 0x400 && x < 0x410 && BC[x - 0x400].used ? &BC[x - 0x400] : 0; }
static int bnew(void) { int k = 1; while (k < 16 && BC[k].used) k++; return k < 16 ? k : 0; }
typedef struct { u8 *d; size_t n, p; } omem;
static void bfree(bchan *h) { lk(); if (h->m) openmpt_module_destroy(h->m); if (h->ov) { ov_clear(h->ov); free(h->ov); } if (h->data) { free(((omem *)h->data)->d); free(h->data); } memset(h, 0, sizeof *h); ulk(); }
// (name, stdcall argument count)
#define BASS_FN X(Init, 5) X(Free, 0) X(Start, 0) X(Stop, 0) X(Pause, 0) X(SetVolume, 1) X(GetVolume, 0) X(SetConfig, 2) X(GetConfig, 1) X(SetGlobalVolumes, 3) \
  X(GetGlobalVolumes, 3) X(GetInfo, 1) X(GetVersion, 0) X(ErrorGetCode, 0) X(Update, 0) X(GetCPU, 0) X(GetDevice, 0) X(SetDevice, 1) X(GetDeviceDescription, 1) \
  X(GetDSoundObject, 1) X(PluginLoad, 1) X(PluginFree, 1) X(MusicLoad, 6) X(MusicFree, 1) X(MusicGetAttribute, 2) X(MusicSetAttribute, 3) X(MusicGetOrders, 1) \
  X(MusicGetOrderPosition, 1) X(MusicGetName, 1) X(MusicGetLength, 2) X(MusicPlay, 1) X(MusicPlayEx, 4) X(MusicSetAmplify, 2) X(MusicSetPositionScaler, 2) \
  X(StreamCreateFile, 5) X(StreamFree, 1) X(StreamGetLength, 1) X(StreamPlay, 3) X(StreamCreate, 5) X(StreamCreateURL, 5) X(StreamCreateFileUser, 4) \
  X(SampleLoad, 6) X(SampleFree, 1) X(SampleGetInfo, 2) X(SampleSetInfo, 2) X(SampleGetChannel, 2) X(SampleStop, 1) X(SampleCreate, 5) X(SampleCreateDone, 0) X(SamplePlay, 1) \
  X(ChannelPlay, 2) X(ChannelStop, 1) X(ChannelPause, 1) X(ChannelResume, 1) X(ChannelIsActive, 1) X(ChannelSetAttributes, 4) X(ChannelGetAttributes, 4) \
  X(ChannelSlideAttributes, 5) X(ChannelIsSliding, 1) X(ChannelSetFlags, 2) X(ChannelSetPosition, 3) X(ChannelGetPosition, 1) X(ChannelGetLength, 1) \
  X(ChannelGetLevel, 1) X(ChannelGetData, 3) X(ChannelSetSync, 6) X(ChannelRemoveSync, 2) X(ChannelSetFX, 3) X(ChannelRemoveFX, 2) X(ChannelSetDSP, 4) \
  X(ChannelRemoveDSP, 2) X(ChannelPreBuf, 1) X(ChannelGetInfo, 2) X(ChannelBytes2Seconds, 3) X(ChannelSeconds2Bytes, 2) X(ChannelGetDevice, 1) \
  X(ChannelSetLink, 2) X(ChannelRemoveLink, 2) X(ChannelGetEAXMix, 2) X(ChannelSetEAXMix, 2) X(FXSetParameters, 2) X(FXGetParameters, 2) X(FXReset, 1) \
  X(Set3DFactors, 3) X(Get3DFactors, 3) X(Set3DPosition, 4) X(Get3DPosition, 4) X(Apply3D, 0) X(SetEAXParameters, 4) X(GetEAXParameters, 4) \
  X(ChannelSet3DAttributes, 7) X(ChannelGet3DAttributes, 7) X(ChannelSet3DPosition, 4) X(ChannelGet3DPosition, 4) X(RecordInit, 1) X(RecordFree, 0) X(RecordStart, 4)
#define X(n, a) B_##n,
enum { BASS_FN B_count };
#undef X
#define X(n, a) {"BASS_" #n, a},
static const struct { const char *n; int a; } BF[] = {BASS_FN};
#undef X
static void bass_call(cpu_t *c, u32 k);
#define X(n, a) void I_BASS_##n(cpu_t *c) { bass_call(c, B_##n); } // games that import bass.dll directly (Chuzzle)
BASS_FN
#undef X
static u32 bass_addr(const char *s) { for (u32 k = 0; k < B_count; k++) if (!strcmp(BF[k].n, s)) return 0xF2000000u + 4 * k; lg("[bass] unknown function %s\n", s); return 0; }
static u32 bass_version(void) { // MAKELONG(major, minor) from the game's own bass.dll (the format BASS used before 2.4)
  static u32 v; if (v) return v; v = 0x00030002; FILE *f = wopen("bass.dll", "rb"); if (!f) return v; static u8 d[256 * 1024]; size_t n = fread(d, 1, sizeof d, f); fclose(f);
  for (size_t i = 0; i + 16 < n; i += 4) if (d[i] == 0xbd && d[i + 1] == 4 && d[i + 2] == 0xef && d[i + 3] == 0xfe) { u32 ms; memcpy(&ms, d + i + 8, 4); v = (ms >> 16) | (ms & 0xffff) << 16; break; }
  lg("[bass] bass.dll version %u.%u\n", v & 0xffff, v >> 16); return v; }
static void *bload(u32 mem, u32 f, u32 off, u32 len, size_t *n) { // file or guest memory → malloc'd copy
  if (mem && !len) { // (length 0 = "all of it": BASS reads the size from the module; we take the size of the game's memory block)
    if (f >= 16 && M32(f - 8) == 0x706f70 && gsize(f) > off) len = gsize(f) - off; else { lg("[bass] module in memory of unknown size\n"); return 0; } }
  if (mem) { void *d = malloc(len ? len : 1); memcpy(d, G + f + off, len); *n = len; return d; }
  FILE *fp = wopen(STR(f), "rb"); if (!fp) { lg("[bass] no %s\n", STR(f)); return 0; } fseek(fp, 0, SEEK_END); size_t sz = (size_t)ftell(fp); if (off > sz) off = (u32)sz; sz -= off; if (len && len < sz) sz = len;
  fseek(fp, off, SEEK_SET); void *d = malloc(sz ? sz : 1); *n = fread(d, 1, sz, fp); fclose(fp); return d; }
static size_t om_read(void *p, size_t s, size_t k, void *u) { omem *m = u; size_t w = s * k; if (w > m->n - m->p) w = m->n - m->p; memcpy(p, m->d + m->p, w); m->p += w; return s ? w / s : 0; }
static int om_seek(void *u, ogg_int64_t o, int wh) { omem *m = u; s64 p = wh == 0 ? o : wh == 1 ? (s64)m->p + o : (s64)m->n + o; if (p < 0 || p > (s64)m->n) return -1; m->p = (size_t)p; return 0; }
static long om_tell(void *u) { return (long)((omem *)u)->p; }
static void bass_call(cpu_t *c, u32 k) {
  if (k >= B_count) die(c, "BASS function %u", k);
  static u8 seen[B_count]; if (g_trace || !seen[k]) lg("[bass] %s (%x %x %x %x %x %x) from %x\n", BF[k].n, ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), M32(c->esp)); seen[k] = 1;
  int na = BF[k].a; bchan *h = 0; u32 a0 = ARG(0); berr_ = 0;
  switch (k) {
  case B_Init: host_sound(); RET(1, na);
  case B_Free: for (int i = 1; i < 16; i++) if (BC[i].used) bfree(&BC[i]); RET(1, na);
  case B_Start: case B_Stop: case B_Pause: case B_Update: RET(1, na);
  case B_SetVolume: gvol_ = (float)a0 / 100; RET(1, na); case B_GetVolume: RET((u32)(gvol_ * 100 + .5f), na);
  case B_SetConfig: case B_GetConfig: { u32 o = a0; float *p = o == 4 ? &gsam_ : o == 5 ? &gstr_ : o == 6 ? &gmus_ : 0; u32 old = p ? (u32)(*p * 100 + .5f) : o == 3 ? (u32)maxvol_ : 0;
    if (k == B_SetConfig) { if (p) *p = (float)ARG(1) / 100; else if (o == 3 && ARG(1)) maxvol_ = (float)ARG(1); } RET(old, na); }
  case B_SetGlobalVolumes: if ((s32)a0 >= 0) gmus_ = (float)a0 / 100; if ((s32)ARG(1) >= 0) gsam_ = (float)ARG(1) / 100; if ((s32)ARG(2) >= 0) gstr_ = (float)ARG(2) / 100; RET(1, na);
  case B_GetGlobalVolumes: if (a0) M32(a0) = (u32)(gmus_ * 100); if (ARG(1)) M32(ARG(1)) = (u32)(gsam_ * 100); if (ARG(2)) M32(ARG(2)) = (u32)(gstr_ * 100); RET(1, na);
  case B_GetInfo: memset(G + a0, 0, 14 * 4); M32(a0 + 20) = 100; M32(a0 + 24) = 100000; M32(a0 + 36) = 9; M32(a0 + 48) = 2; RET(1, na);
  case B_GetVersion: RET(bass_version(), na); case B_ErrorGetCode: RET(berr_, na);
  case B_GetDevice: case B_SetDevice: RET(1, na);
  case B_PluginLoad: RET(0, na); // no plugins: MO3 and OGG are built in
  case B_MusicLoad: case B_StreamCreateFile: { // MusicLoad (mem, file, offset, length, flags, freq); StreamCreateFile (mem, file, offset, length, flags)
    size_t n; void *d = bload(a0, ARG(1), ARG(2), ARG(3), &n); u32 fl = ARG(4); if (!d) { berr_ = 2; RET(0, na); }
    int i = bnew(); if (!i) { free(d); berr_ = 1; RET(0, na); } bchan nb = {0}; nb.used = 1; nb.vol = 1; nb.gv = 64; nb.loop = (fl & 4) != 0;
    if (k == B_MusicLoad) { nb.m = openmpt_module_create_from_memory2(d, n, 0, 0, 0, 0, 0, 0, 0); free(d); if (!nb.m) { lg("[bass] module not readable\n"); berr_ = 41; RET(0, na); }
      openmpt_module_set_repeat_count(nb.m, nb.loop ? -1 : 0);
      lg("[bass] music %s: %d orders, %.0f s; host heap now %u KB\n", a0 ? "(memory)" : STR(ARG(1)), openmpt_module_get_num_orders(nb.m), openmpt_module_get_duration_seconds(nb.m), heap_kb()); }
    else { omem *m = malloc(sizeof *m); *m = (omem){d, n, 0}; nb.ov = malloc(sizeof(OggVorbis_File)); ov_callbacks cb = {om_read, om_seek, 0, om_tell};
      if (ov_open_callbacks(m, nb.ov, 0, 0, cb)) { free(nb.ov); free(d); free(m); lg("[bass] stream %s: not OGG\n", a0 ? "(memory)" : STR(ARG(1))); berr_ = 41; RET(0, na); }
      lg("[bass] stream %s; host heap now %u KB\n", a0 ? "(memory)" : STR(ARG(1)), heap_kb()); nb.data = m; }
    lk(); BC[i] = nb; ulk(); RET(0x400 + (u32)i, na); }
  case B_MusicFree: case B_StreamFree: if ((h = bh(a0))) bfree(h); RET(1, na);
  case B_MusicGetOrders: if (!(h = bh(a0)) || !h->m) { berr_ = 5; RET((u32)-1, na); } RET((u32)openmpt_module_get_num_orders(h->m), na);
  case B_MusicGetOrderPosition: case B_ChannelGetPosition: if (!(h = bh(a0))) { berr_ = 5; c->edx = (u32)-1; RET((u32)-1, na); } c->edx = 0;
    if (h->m) { lk(); u32 p = (u32)openmpt_module_get_current_order(h->m) | (u32)openmpt_module_get_current_row(h->m) << 16; ulk(); RET(p, na); }
    { lk(); s64 p = ov_pcm_tell(h->ov) * 4; ulk(); c->edx = (u32)(p >> 32); RET((u32)p, na); }
  case B_ChannelGetLength: case B_StreamGetLength: if (!(h = bh(a0))) { berr_ = 5; c->edx = (u32)-1; RET((u32)-1, na); } c->edx = 0;
    if (h->m) RET((u32)openmpt_module_get_num_orders(h->m), na); { s64 p = ov_pcm_total(h->ov, -1) * 4; c->edx = (u32)(p >> 32); RET((u32)p, na); }
  case B_MusicGetLength: if (!(h = bh(a0)) || !h->m) RET((u32)-1, na); RET(ARG(1) ? (u32)(openmpt_module_get_duration_seconds(h->m) * 176400) : (u32)openmpt_module_get_num_orders(h->m), na);
  case B_MusicGetAttribute: if (!(h = bh(a0))) RET((u32)-1, na); RET(ARG(1) == 5 ? (u32)h->gv : 0, na);
  case B_MusicSetAttribute: if (!(h = bh(a0))) RET(0, na); if (ARG(1) == 5 && h->m) { lk(); h->gv = (float)ARG(2); openmpt_module_set_render_param(h->m, OPENMPT_MODULE_RENDER_MASTERGAIN_MILLIBEL, h->gv >= 64 ? 0 : h->gv <= 0 ? -10000 : (int32_t)(2000 * log10f(h->gv / 64))); ulk(); } RET(1, na);
  case B_ChannelPlay: case B_MusicPlay: case B_MusicPlayEx: case B_StreamPlay: { if (!(h = bh(a0))) { berr_ = 5; RET(0, na); } lk();
    int restart = k == B_ChannelPlay ? ARG(1) != 0 : k == B_StreamPlay ? ARG(1) != 0 : 1;
    if (k == B_MusicPlayEx) { h->loop = (ARG(2) & 4) != 0; if (h->m) { openmpt_module_set_repeat_count(h->m, h->loop ? -1 : 0); if ((s32)ARG(1) >= 0) openmpt_module_set_position_order_row(h->m, (s32)(ARG(1) & 0xffff), (s32)(ARG(1) >> 16)); } restart = 0; }
    if (k == B_StreamPlay) h->loop = (ARG(2) & 4) != 0;
    if (restart) { if (h->m) openmpt_module_set_position_order_row(h->m, 0, 0); else ov_raw_seek(h->ov, 0); }
    h->play = 1; h->paused = 0; ulk(); RET(1, na); }
  case B_ChannelStop: if ((h = bh(a0))) { h->play = 0; h->paused = 0; h->t1 = 0; } RET(h != 0, na);
  case B_ChannelPause: if ((h = bh(a0)) && h->play) h->paused = 1; RET(h != 0, na);
  case B_ChannelResume: if ((h = bh(a0)) && h->play) h->paused = 0; RET(h != 0, na);
  case B_ChannelIsActive: h = bh(a0); RET(!h || !h->play ? 0 : h->paused ? 3 : 1, na);
  case B_ChannelSetAttributes: if ((h = bh(a0))) { lk(); if ((s32)ARG(2) >= 0) { h->vol = (float)ARG(2) / maxvol_; h->t1 = 0; } if ((s32)ARG(3) >= -100 && (s32)ARG(3) <= 100) h->pan = (float)(s32)ARG(3) / 100; ulk(); } RET(h != 0, na);
  case B_ChannelGetAttributes: if (!(h = bh(a0))) RET(0, na); if (ARG(1)) M32(ARG(1)) = 44100; if (ARG(2)) M32(ARG(2)) = (u32)(h->vol * maxvol_ + .5f); if (ARG(3)) M32(ARG(3)) = (u32)(s32)(h->pan * 100); RET(1, na);
  case B_ChannelSlideAttributes: { s32 v = (s32)ARG(2); if ((h = bh(a0)) && v != -1) { lk(); h->v0 = h->vol; h->v1 = v < 0 ? 0 : (float)v / maxvol_; h->stop_at_end = v < -1; h->t0 = host_us(); h->t1 = h->t0 + (u64)ARG(4) * 1000 + 1; ulk(); } RET(h != 0, na); }
  case B_ChannelIsSliding: h = bh(a0); RET(h && h->t1 ? 1 : 0, na);
  case B_ChannelSetFlags: if ((h = bh(a0))) { lk(); h->loop = (ARG(1) & 4) != 0; if (h->m) openmpt_module_set_repeat_count(h->m, h->loop ? -1 : 0); ulk(); } RET(h != 0, na);
  case B_ChannelSetPosition: { u32 p = ARG(1); if ((h = bh(a0))) { lk(); if (h->m) openmpt_module_set_position_order_row(h->m, (s32)(p & 0xffff), (s32)(p >> 16 & 0x7fff)); else ov_pcm_seek(h->ov, (s64)((u64)ARG(2) << 32 | p) / 4); ulk(); } RET(h != 0, na); }
  case B_ChannelGetLevel: h = bh(a0); if (!h || !h->play) RET(0, na); { u32 p = h->peak > 32768 ? 32768 : h->peak; RET(p | p << 16, na); }
  case B_ChannelGetData: if (ARG(1) && ARG(2) < 0x100000) memset(G + ARG(1), 0, ARG(2)); RET((ARG(2) & 0x80000000) ? 0 : ARG(2), na);
  case B_ChannelSetSync: case B_ChannelSetFX: case B_ChannelSetDSP: { static u32 nx = 0x100; RET(bh(a0) ? ++nx : 0, na); }
  case B_ChannelRemoveSync: case B_ChannelRemoveFX: case B_ChannelRemoveDSP: case B_ChannelPreBuf: case B_FXSetParameters: RET(1, na);
  case B_ChannelGetInfo: { u32 p = ARG(1); memset(G + p, 0, 20); M32(p) = 44100; M32(p + 4) = 2; M32(p + 12) = (h = bh(a0)) && h->m ? 0x20000 : 0x10000; RET(1, na); }
  case B_SampleLoad: lg("[bass] sample %s: not supported\n", a0 ? "(memory)" : STR(ARG(1))); berr_ = 41; RET(0, na);
  }
  static u8 warned[B_count]; if (!warned[k]) { warned[k] = 1; lg("[bass] %s: not implemented, returns 0\n", BF[k].n); } berr_ = 37; c->edx = 0; RET(0, na);
}

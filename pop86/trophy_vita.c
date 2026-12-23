// trophy_vita.c: PS Vita trophies for a translated game (2026-12-23; Pizza Frenzy first; the recipe of Bejeweled 3's
// trophies_vita.cpp, see bejeweled3-vita/port/PORTING_PLAYBOOK.md section 10).
//
// Built only when the game's art folder has trophy/commid.txt (CMakeLists.txt defines TROPHY_COMMID); the pack
// art_<game>/trophy/TROPHY.TRP goes into the VPK as sce_sys/trophy/<COMMID>_00/TROPHY.TRP (made on the PC by
// tools/trophy_pack.py from the game's own art; never in a repository). The system accepts the unsigned pack only with
// the NoTrpDrm plugin; without it CreateContext fails and the game runs without trophies.
//
// The game's side (native/<game>/trophy.c) calls trophy_unlock(id) from the game thread; a worker thread (core 2, low
// priority) does the system calls (file I/O, the pop-up). A set this Vita has not seen yet answers 0x80551612 until the
// system's setup dialog has run once: it is opened by trophy_dialog_frame (render thread, before
// vita2d_common_dialog_update) when the game says it sits on a quiet menu (game_menu_quiet, weak: else at once). The game
// keeps its pads and touch while it shows (it has no buttons; trophy_dialog_busy only reports it).
#ifdef TROPHY_COMMID
#include <psp2/apputil.h>
#include <psp2/common_dialog.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/sysmodule.h>
#include <stdio.h>
#include <string.h>

typedef struct { char data[9]; char term; unsigned char num; char dummy; } np_comm_id;
typedef struct { unsigned char data[160]; } np_comm_sig;
int sceNpTrophyInit(void *opt);
int sceNpTrophyCreateContext(int *context, const np_comm_id *id, const np_comm_sig *sig, unsigned long long options);
int sceNpTrophyCreateHandle(int *handle);
int sceNpTrophyUnlockTrophy(int context, int handle, int trophy_id, int *platinum_id);
typedef struct { SceUInt32 sdkVersion; SceCommonDialogParam commonParam; int context; SceUInt32 options; SceUInt8 reserved[128]; } np_setup_param;
typedef struct { SceInt32 result; SceUInt8 reserved[128]; } np_setup_result;
int sceNpTrophySetupDialogInit(const np_setup_param *param);
int sceNpTrophySetupDialogGetStatus(void);
int sceNpTrophySetupDialogGetResult(np_setup_result *result);
int sceNpTrophySetupDialogTerm(void);
int game_menu_quiet(void) __attribute__((weak));

#define TQ 64
static volatile int q_[TQ]; static volatile unsigned q_w, q_r; // (one writer: the game thread; one reader: the worker)
static unsigned long long done_[4]; // (asked for this session: each trophy goes to the worker once)
static SceUID sema_ = -1;
enum { D_NONE, D_WANTED, D_OPEN, D_DONE, D_FAILED };
static volatile int dlg_ = D_NONE; static int dlg_ctx_ = -1;

void trophy_unlock(int id) {
  if (id < 0 || id >= 256 || (done_[id >> 6] >> (id & 63) & 1)) return;
  if (q_w - q_r >= TQ) return; // (full: asked again next time the game sends it)
  done_[id >> 6] |= 1ull << (id & 63); q_[q_w % TQ] = id; __sync_synchronize(); q_w++;
  if (sema_ >= 0) sceKernelSignalSema(sema_, 1); }

int trophy_dialog_busy(void) { return dlg_ == D_OPEN; }

// render thread, each presented frame, before vita2d_common_dialog_update
void trophy_dialog_frame(void) {
  if (dlg_ == D_WANTED) { if (game_menu_quiet && !game_menu_quiet()) return;
    SceCommonDialogConfigParam cf; sceCommonDialogConfigParamInit(&cf); int v = 0;
    cf.language = sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &v) < 0 ? SCE_SYSTEM_PARAM_LANG_ENGLISH_US : v;
    cf.enterButtonAssign = sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_ENTER_BUTTON, &v) < 0 ? SCE_SYSTEM_PARAM_ENTER_BUTTON_CROSS : v;
    sceCommonDialogSetConfigParam(&cf);
    static np_setup_param p; memset(&p, 0, sizeof p); p.sdkVersion = PSP2_SDK_VERSION; _sceCommonDialogSetMagicNumber(&p.commonParam); p.context = dlg_ctx_;
    int r = sceNpTrophySetupDialogInit(&p); fprintf(stderr, "[trophy] setup dialog 0x%08x\n", (unsigned)r); dlg_ = r < 0 ? D_FAILED : D_OPEN; return; }
  if (dlg_ != D_OPEN || sceNpTrophySetupDialogGetStatus() != SCE_COMMON_DIALOG_STATUS_FINISHED) return;
  np_setup_result res; memset(&res, 0, sizeof res); sceNpTrophySetupDialogGetResult(&res); sceNpTrophySetupDialogTerm();
  fprintf(stderr, "[trophy] set installed: 0x%08x\n", (unsigned)res.result); dlg_ = res.result < 0 ? D_FAILED : D_DONE; }

static int worker(SceSize as, void *ap) {
  sceKernelDelayThread(5 * 1000 * 1000); // (not while the game starts)
  if (sceSysmoduleLoadModule(SCE_SYSMODULE_NP_TROPHY) < 0) { fprintf(stderr, "[trophy] no NpTrophy module\n"); return 0; }
  int r = sceNpTrophyInit(0); if (r < 0) { fprintf(stderr, "[trophy] init 0x%08x\n", (unsigned)r); return 0; }
  np_comm_id cid; memset(&cid, 0, sizeof cid); memcpy(cid.data, TROPHY_COMMID, 9);
  np_comm_sig sig; memset(&sig, 0, sizeof sig); sig.data[0] = 0xB9; sig.data[1] = 0xDD; sig.data[2] = 0xE1; sig.data[3] = 0x3B; sig.data[4] = 0x01; // (the signature's own header, the rest empty)
  int ctx = -1, h = -1; r = sceNpTrophyCreateContext(&ctx, &cid, &sig, 0);
  if (r < 0) { fprintf(stderr, "[trophy] CreateContext 0x%08x (NoTrpDrm under *main in ur0:tai/config.txt? the pack in sce_sys/trophy?)\n", (unsigned)r); return 0; }
  r = sceNpTrophyCreateHandle(&h); if (r < 0) { fprintf(stderr, "[trophy] CreateHandle 0x%08x\n", (unsigned)r); return 0; }
  fprintf(stderr, "[trophy] ready (%s)\n", TROPHY_COMMID);
  for (;;) { while (q_r == q_w) sceKernelWaitSema(sema_, 1, 0);
    int id = q_[q_r % TQ], pl = -1; r = sceNpTrophyUnlockTrophy(ctx, h, id, &pl);
    if ((unsigned)r == 0x80551612u && dlg_ == D_NONE) { // (a set new to this Vita: the system's dialog installs it first)
      SceAppUtilInitParam ip; SceAppUtilBootParam bp; memset(&ip, 0, sizeof ip); memset(&bp, 0, sizeof bp); sceAppUtilInit(&ip, &bp);
      dlg_ctx_ = ctx; dlg_ = D_WANTED; fprintf(stderr, "[trophy] set not installed yet: dialog on the next quiet menu\n");
      while (dlg_ != D_DONE && dlg_ != D_FAILED) sceKernelDelayThread(200 * 1000);
      r = sceNpTrophyUnlockTrophy(ctx, h, id, &pl); }
    if (r >= 0) fprintf(stderr, "[trophy] %d unlocked%s\n", id, pl >= 0 ? " (and the platinum)" : "");
    else if ((unsigned)r != 0x8055160Fu) fprintf(stderr, "[trophy] unlock %d: 0x%08x\n", id, (unsigned)r); // (0x8055160F: had it already)
    __sync_synchronize(); q_r++; }
  return 0; }

void trophy_start(void) {
  sema_ = sceKernelCreateSema("trophy_q", 0, 0, 1 << 20, 0);
  // (priority: user threads may use 64..191; the default is 160, so default + 40 = 200 failed on 2026-12-23. +20 = 180, lower than the game)
  SceUID t = sceKernelCreateThread("trophy", worker, 0x10000100 + 20, 0x8000, 0, 0x40000 /* core 2 */, 0);
  int st = t < 0 ? t : sceKernelStartThread(t, 0, 0);
  if (sema_ < 0 || st < 0) fprintf(stderr, "[trophy] worker did not start: sema 0x%08x thread 0x%08x\n", (unsigned)sema_, (unsigned)st); }
#else
void trophy_unlock(int id) { (void)id; }
int trophy_dialog_busy(void) { return 0; }
void trophy_dialog_frame(void) {}
void trophy_start(void) {}
#endif

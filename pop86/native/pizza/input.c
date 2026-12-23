// native/pizza/input.c: what the Vita's touch and controller code needs to know about Pizza Frenzy (2026-12-23; port/INPUT_PLAN.md).
// 436440 (thiscall game screen, 2 args; ret 8) builds the level screen's layers: +0x1dc .. +0x1f4 groups, +0x1f4 = "OrderCursor"
// (the carried orders), +0x20c the HUD layout (gameScreen.xml).
// Research probes (PC, POP_INPROBE=1; not hooked in normal builds): add to hooks/pizza.txt to use them again:
//   436440 func H_scr_init / 435320 func H_ev_a8 / 435340 func H_ev_c0 / 4680c0 func H_disp_a0 / 468100 func H_disp_b0 / 468140 func H_disp_c0
//   467c90 func H_dl_a8 / 467ca0 func H_dl_b4 / 467cb0 func H_dl_c0 / 4bd210 func H_frame_probe (POP_WATCH=<addr>, POP_SNAP=<times>,
//   POP_DECO=1: the bonus manager's changed words + its targets once a second, POP_MENUDUMP=<times>: targets and widget tree
//   (POP_MENUROOT=1: from the root widget, buttons only; POP_MENUALL=1: every widget)). touch.h: POP_TOUCHLOG=1 logs presses / releases.
#include "../common.h"
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
extern void T_00436440(cpu_t *c) __attribute__((weak));
u32 pz_screen; // the level screen object while a level is built (0 before)
// The level manager L = [[0x532900] + 0x110] (vtable 0x500e68; 45adb0 = "an entity was clicked": pick up / stack / deliver / coupon):
// carried orders = vector at L+0xa0 (begin) / +0xa4 (end); a carried coupon or tip at L+0xb0. Clicks reach entities through the
// level screen's mouse focus (screen +0x1fc = the entity under the pointer, updated on the frame after the pointer moves), so a
// press must come at least one frame after the pointer arrived. Clicking empty ground while carrying does nothing (nothing lost);
// another order of the same kind = stacked (up to the topping level), another kind = "invalid click" (still carried); a kitchen of
// the right kind = delivered, the wrong kind = orders go back to their houses ("wrongPizza").
extern u32 pop_mem_size; // (guest memory size: pointers read from game objects are checked against it before use)
#define PZ_TOP (pop_mem_size - 0x1000u)
// (the level manager's class differs by level: 0x500e68 on day 1, 0x500d38 on Riverdale's days ...: it is a level manager when the
// object at +0x1c is a city, vtable 0x4fa66c)
static u32 pz_level(void) { u32 g = M32(0x532900u); if (!g) return 0; u32 L = M32(g + 0x110); if (L < 0x1000000 || L >= PZ_TOP || M32(L) == 0x5010b8u) return 0;
  u32 c = M32(L + 0x1c); if (c < 0x1000000 || c >= PZ_TOP || M32(c) != 0x4fa66cu) return 0; return L; }
// Controller targets in a level: the city = L+0x1c (vtable 0x4fa66c; 28 x 24 cells of 25 pixels); kitchens = vector at city+0x3c
// (logic objects, vtable 0x4fafb8, position floats +0x2c / +0x30 = the kitchen's top middle: the click spot is 8 right, 20 down),
// customers = vector at city+0x4c (vtable 0x4fac18; +0x1b0 = the order bubble while one is waiting, vtable 0x5003b8, screen
// position floats +0x34 / +0x38; the police station's bubble, vtable 0x500928, is a destination: take a thief's, graffiti artist's or
// crank caller's order there), tips = vector at city+0x6c (vtable 0x4fc558, centre +0x2c / +0x30; a click takes one, ~2 s after it
// appears it turns into a fading coin star). out: x, y, kind (0 order, 1 kitchen / police, 4 tip / coupon) per target.
// A bubble takes clicks (454c60, the customer's vfunc 0x17c) when its state machine (bubble + 0x134; current state = [+0x134 + 0xc])
// says so through the state's vfunc 0x14: 451610 = yes (waiting), 4529d0 = no (delivered: the van is on its way), 451620 = the state's
// byte +0x14. Unknown functions count as yes.
static int pz_clickable(u32 w) { u32 st = M32(w + 0x134 + 0xc); if (st < 0x1000000 || st >= PZ_TOP) return 0; u32 vt = M32(st); if (vt < 0x4f0000u || vt >= 0x510000u) return 0;
  u32 fn = M32(vt + 0x14); return fn == 0x4529d0u ? 0 : fn == 0x451620u ? G[st + 0x14] != 0 : 1; }
static float pz_f(u32 a) { u32 v = M32(a); float f; memcpy(&f, &v, 4); return f; }
// The bonus round ("decorate pizza", level type="bonus") has its own manager at the same place, B = [[0x532900] + 0x110] with
// vtable 0x5010b8 (setup 45e140). Widgets there: +0xc parent, +0x2c / +0x30 position in the parent, +0x34 / +0x38 on screen,
// +0x78..+0x84 box (left, top, right, bottom) in the parent's coordinates, children = vector at +0x10c / +0x110. B+0x12c / +0x130 = your
// pizza's centre (205, 280), B+0x150 / +0x154 = the target's (605, 280); B+0x13c / +0x140 = the target pizza's topping widgets,
// B+0x11c / +0x120 = the toppings placed on your pizza so far, B+0x16c = the topping button group (layout x 50, y 470),
// B+0x170 = the selected topping (0 = none): while one is selected every click on your pizza puts one there, where you click.
static u32 pz_bonus(void) { u32 g = M32(0x532900u); if (!g) return 0; u32 B = M32(g + 0x110); if (!B || M32(B) != 0x5010b8u) return 0; return B; }
static int put(int *out, int n, int max, float x, float y, int k) { if (n >= max || x < 0 || y < 0 || x > 800 || y > 600) return n; out[3 * n] = (int)(x + 0.5f); out[3 * n + 1] = (int)(y + 0.5f); out[3 * n + 2] = k; return n + 1; }
// bonus round targets: kind 0 = an empty spot on your pizza for the selected topping (a target topping moved onto it, skipped once
// something lies within 12 pixels; every empty spot while none is selected), kind 2 = an empty spot for another topping (d-pad only),
// kind 1 = a topping button (its box centre, from the group's screen position). Target topping widgets: +0x184 = their topping
// (the same object as the button's +0x130 and B+0x170).
static int bonus_targets(u32 B, int *out, int max) { int n = 0; float dx = pz_f(B + 0x150) - pz_f(B + 0x12c), dy = pz_f(B + 0x154) - pz_f(B + 0x130);
  for (u32 q = M32(B + 0x13c), e = M32(B + 0x140); q && q < e && q < M32(B + 0x13c) + 400; q += 4) { u32 t = M32(q); if (!t) continue; float x = pz_f(t + 0x34) - dx, y = pz_f(t + 0x38) - dy; int taken = 0;
    for (u32 r = M32(B + 0x11c), f = M32(B + 0x120); r && r < f && r < M32(B + 0x11c) + 400; r += 4) { u32 u = M32(r); if (!u) continue; float ax = pz_f(u + 0x34) - x, ay = pz_f(u + 0x38) - y; if (ax * ax + ay * ay < 144) { taken = 1; break; } }
    u32 sel = M32(B + 0x170), ty = M32(t + 0x184); if (!taken) n = put(out, n, max, x, y, !sel || !ty || ty == sel ? 0 : 2); }
  u32 gr = M32(B + 0x16c); if (gr) for (u32 q = M32(gr + 0x10c), e = M32(gr + 0x110); q && q < e && q < M32(gr + 0x10c) + 160; q += 4) { u32 w = M32(q); if (!w) continue;
    n = put(out, n, max, pz_f(gr + 0x34) + (pz_f(w + 0x78) + pz_f(w + 0x80)) / 2, pz_f(gr + 0x38) + (pz_f(w + 0x7c) + pz_f(w + 0x84)) / 2, 1); }
  return n; }
// Menus and dialogs: the screen manager SM = [[0x532900] + 0x40] (vtable 0x501d18; SM+0x128 = the current screen) hangs under the
// root widget R = SM+0xc (vtable 0x502428); R's children are layers: SM itself (the screens) and, while a dialog is open, a dialog
// layer after it (vtable 0x501d18 too: "continue your saved game?", the pause menu ...). Buttons (layout imageButton) = vtable
// 0x502bb0, +0x34 / +0x38 = their centre on screen; widgets with bit 0x2 of +0x70 clear are hidden (with what is under them).
// menu_targets: the visible buttons of the topmost layer that has any, kind 3; *dlg = 1 when that layer is a dialog; dialogs_only:
// look at dialog layers only (in levels the screen layer is large and its buttons are not wanted).
static u32 mt_w[64], mt_layer; // (the widgets of the targets menu_targets found last, and their layer)
static int menu_targets(int *out, int max, int *dlg, int dialogs_only) { *dlg = 0; u32 g = M32(0x532900u); if (!g) return 0; u32 SM = M32(g + 0x40); if (SM < 0x1000000 || SM >= PZ_TOP) return 0;
  u32 R = M32(SM + 0xc); if (R < 0x1000000 || R >= PZ_TOP || M32(R) != 0x502428u) return 0;
  u32 cb = M32(R + 0x10c), ce = M32(R + 0x110); if (cb < 0x1000000 || ce >= PZ_TOP || ce < cb || ce - cb > 256) return 0;
  for (u32 lq = ce; lq > cb; ) { lq -= 4; u32 L = M32(lq); if (L < 0x1000000 || L >= PZ_TOP || !(M32(L + 0x70) & 2) || (dialogs_only && L == SM)) continue;
    u32 st[256]; int sp = 0, n = 0, seen = 0; st[sp++] = L;
    while (sp && seen < 2000) { u32 w = st[--sp]; seen++; u32 vt = M32(w); if (vt < 0x4f0000u || vt >= 0x510000u || !(M32(w + 0x70) & 2)) continue;
      if (vt == 0x502bb0u) { if (n < max) { if (n < 64) mt_w[n] = w; n = put(out, n, max, pz_f(w + 0x34), pz_f(w + 0x38), 3); } continue; }
      u32 b = M32(w + 0x10c), e = M32(w + 0x110); if (b < 0x1000000 || e >= PZ_TOP || e < b || e - b > 1024 || ((e - b) & 3)) continue;
      for (u32 q = e; q > b && sp < 256; ) { q -= 4; u32 k = M32(q); if (k >= 0x1000000 && k < PZ_TOP) st[sp++] = k; } }
    if (n) { *dlg = L != SM; mt_layer = L; return n; } }
  return 0; }
// The level's coupon buttons (HUD, top right: change an order's topping for $200): widgets of vtable 0x4ffc88 in the screen layer,
// clickable while bit 0x2 of +0x70 is set (enough money). Found once per level manager (the walk visits ~200 widgets).
static int coupons(u32 L, u32 *cp) { static u32 lastL, c4[4]; static int n4; int ok = L == lastL; for (int i = 0; i < n4 && ok; i++) ok = M32(c4[i]) == 0x4ffc88u; if (ok) { for (int i = 0; i < n4; i++) cp[i] = c4[i]; return n4; }
  lastL = L; n4 = 0; u32 g = M32(0x532900u), SM = M32(g + 0x40); if (SM < 0x1000000 || SM >= PZ_TOP) return 0; u32 st[256]; int sp = 0, seen = 0; st[sp++] = SM;
  while (sp && seen < 3000) { u32 w = st[--sp]; seen++; u32 vt = M32(w); if (vt < 0x4f0000u || vt >= 0x510000u) continue; if (vt == 0x4ffc88u) { if (n4 < 4) c4[n4++] = w; continue; }
    u32 b = M32(w + 0x10c), e = M32(w + 0x110); if (b < 0x1000000 || e >= PZ_TOP || e < b || e - b > 2048 || ((e - b) & 3)) continue;
    for (u32 q = e; q > b && sp < 256; ) { q -= 4; u32 k = M32(q); if (k >= 0x1000000 && k < PZ_TOP) st[sp++] = k; } }
  if (!n4) lastL = 0; // (not built yet: look again next time)
  for (int i = 0; i < n4; i++) cp[i] = c4[i]; return n4; }
// x, y, kind per target: a dialog's buttons above everything (kind 3), else the bonus round's or the level's targets, else the
// current screen's buttons (kind 3)
// a widget's name (std::string at +0x10: +0x14 data or the text itself while capacity +0x28 < 16, length +0x24)
static void pz_wname(u32 w, char *o, int n) { u32 l = M32(w + 0x24), cap = M32(w + 0x28); if (l >= (u32)n) l = n - 1; u32 d = cap >= 16 ? M32(w + 0x14) : w + 0x14; if (d < 0x1000 || d >= PZ_TOP) l = 0; memcpy(o, G + d, l); o[l] = 0; }
// the edit box (vtable 0x5025a0: the name of a new player or of a designed pizza) in the topmost visible layer, 0 if none; *len = its
// length (strLen of the layout, at +0x154: 8 for a player's name, 15 for a pizza's) (profile.c)
u32 pz_edit_box(int *len) { u32 g = M32(0x532900u); if (!g) return 0; u32 SM = M32(g + 0x40); if (SM < 0x1000000 || SM >= PZ_TOP) return 0; u32 R = M32(SM + 0xc); if (R < 0x1000000 || R >= PZ_TOP || M32(R) != 0x502428u) return 0;
  u32 cb = M32(R + 0x10c), ce = M32(R + 0x110); if (cb < 0x1000000 || ce >= PZ_TOP || ce < cb || ce - cb > 256) return 0;
  for (u32 lq = ce; lq > cb; ) { lq -= 4; u32 L = M32(lq); if (L < 0x1000000 || L >= PZ_TOP || !(M32(L + 0x70) & 2)) continue;
    u32 st[256]; int sp = 0, seen = 0; st[sp++] = L;
    while (sp && seen < 2000) { u32 w = st[--sp]; seen++; u32 vt = M32(w); if (vt < 0x4f0000u || vt >= 0x510000u) continue; if (vt == 0x5025a0u) { *len = (int)M32(w + 0x154); return w; }
      u32 b = M32(w + 0x10c), e = M32(w + 0x110); if (b < 0x1000000 || e >= PZ_TOP || e < b || e - b > 1024 || ((e - b) & 3)) continue;
      for (u32 q = e; q > b && sp < 256; ) { q -= 4; u32 k = M32(q); if (k >= 0x1000000 && k < PZ_TOP) st[sp++] = k; } }
    return 0; } // (only the topmost visible layer)
  return 0; }
// trophy_vita.c: 1 while the main menu shows with nothing over it (the system's trophy setup dialog opens only then)
int game_menu_quiet(void) { int dlg, T[3 * 24]; if (pz_level() || pz_bonus()) return 0; int n = menu_targets(T, 24, &dlg, 0); if (!n || dlg) return 0; char nm[48];
  for (int i = 0; i < n && i < 24; i++) { pz_wname(mt_w[i], nm, sizeof nm); if (!strcmp(nm, "SpeedGame")) return 1; } return 0; }
// native/pizza/trophy.c: 1 while a level is being played (its screen is the current one: not the Daily Report over it)
int pz_level_playing(void) { u32 g = M32(0x532900u); if (!g || !pz_level()) return 0; u32 SM = M32(g + 0x40); if (SM < 0x1000000 || SM >= PZ_TOP) return 0; u32 cur = M32(SM + 0x128);
  { static u32 told; if (getenv("POP_TROPHYLOG") && told != cur) { told = cur; fprintf(stderr, "[trophy] screen %08x (level screen %08x)\n", cur, M32(g + 0x114)); } }
  if (!cur || cur != M32(g + 0x114)) return 0; int dlg, T[3 * 8]; return !menu_targets(T, 8, &dlg, 1); } // (the Daily Report is a layer with buttons over the level screen)
// native/pizza/trophy.c: 1 once a bonus round's last pizza is made before its time is up (bonus manager: +0x198 = "Pizzas Left",
// counts down as each pizza is put up; +0x18 = 3 after the last one is made; +0x194 = the time left, float seconds)
int pz_bonus_all_made(void) { u32 B = pz_bonus(); return B && M32(B + 0x198) == 0 && M32(B + 0x18) == 3 && pz_f(B + 0x194) > 0.5f; }
// native/pizza/trophy.c: the orders carried now; the level manager (0 outside a level and in bonus rounds)
int pz_carried(void) { u32 L = pz_level(); if (!L) return 0; u32 b = M32(L + 0xa0), e = M32(L + 0xa4); return b && e > b && e - b < 64 ? (int)((e - b) / 4) : 0; }
u32 pz_level_id(void) { return pz_level(); }
int game_targets(int *out, int max) { int dlg, nm = menu_targets(out, max, &dlg, 1); if (nm) return nm; { u32 B = pz_bonus(); if (B) return bonus_targets(B, out, max); } u32 L = pz_level(); u32 c = L ? M32(L + 0x1c) : 0; if (!c || M32(c) != 0x4fa66cu) return menu_targets(out, max, &dlg, 0); int n = 0;
  for (u32 q = M32(c + 0x4c), e = M32(c + 0x50); q && q < e && n < max; q += 4) { u32 o = M32(q); if (!o || M32(o) != 0x4fac18u) continue; u32 w = M32(o + 0x1b0);
    if (w < 0x1000000 || w >= PZ_TOP || M32(w) < 0x4f0000u || M32(w) >= 0x510000u || !pz_clickable(w)) continue; // (a bubble: an order, or the police station's)
    n = put(out, n, max, pz_f(w + 0x34), pz_f(w + 0x38), M32(w) == 0x500928u ? 1 : 0); }
  for (u32 q = M32(c + 0x3c), e = M32(c + 0x40); q && q < e && n < max; q += 4) { u32 o = M32(q); if (!o || M32(o) != 0x4fafb8u) continue;
    n = put(out, n, max, pz_f(o + 0x2c) + 8, pz_f(o + 0x30) + 20, 1); }
  for (u32 q = M32(c + 0x6c), e = M32(c + 0x70); q && q < e && q < M32(c + 0x6c) + 256 && n < max; q += 4) { u32 o = M32(q); if (o < 0x1000000 || o >= PZ_TOP || M32(o) != 0x4fc558u) continue;
    n = put(out, n, max, pz_f(o + 0x2c), pz_f(o + 0x30), 4); }
  { u32 cp[4]; int nc = coupons(L, cp); for (int i = 0; i < nc && n < max; i++) if (M32(cp[i] + 0x170)) n = put(out, n, max, pz_f(cp[i] + 0x34), pz_f(cp[i] + 0x38), 4); }
  return n; }
// touch.h: 1 = (x, y) is on a topping button of the bonus round (they select on release over them: a drag starting there must let go
// of the button before it leaves)
int game_pick_at(int x, int y) { u32 B = pz_bonus(); if (!B) return 0; u32 gr = M32(B + 0x16c); if (!gr) return 0; float gx = pz_f(gr + 0x34), gy = pz_f(gr + 0x38);
  for (u32 q = M32(gr + 0x10c), e = M32(gr + 0x110); q && q < e && q < M32(gr + 0x10c) + 160; q += 4) { u32 w = M32(q); if (!w) continue;
    if (x >= gx + pz_f(w + 0x78) && x <= gx + pz_f(w + 0x80) && y >= gy + pz_f(w + 0x7c) && y <= gy + pz_f(w + 0x84)) return 1; }
  return 0; }
// touch.h: a spot near (x, y) where a right click (put back) reaches nothing: at least 75 pixels (the house too) from every order bubble (also the
// police station's and the ones not taking clicks), kitchen and tip, inside the map (28 x 24 cells of 25 pixels); searched in rings
// With orders carried the spot is the first one's own bubble (hidden while carried): the right click goes to "the thing under the
// pointer", which the game does not clear when the pointer leaves an order for bare ground, so after a drag over another order a right
// click on bare ground reached that order and did nothing (2026-12-23); on the carried order's own place it puts them back.
int game_safe_spot(int x, int y, int *ox, int *oy) { u32 L = pz_level(); if (!L || pz_bonus()) return 0; u32 c = M32(L + 0x1c); float P[2 * 96]; int n = 0;
  { u32 b = M32(L + 0xa0), e = M32(L + 0xa4); if (b && e > b && e - b < 64) { u32 o = M32(b); u32 w = o >= 0x1000000 && o < PZ_TOP ? M32(o + 0x1b0) : 0; if (w >= 0x1000000 && w < PZ_TOP) { *ox = (int)pz_f(w + 0x34); *oy = (int)pz_f(w + 0x38); return 1; } } }
  for (u32 q = M32(c + 0x4c), e = M32(c + 0x50); q && q < e && n < 96; q += 4) { u32 o = M32(q); if (!o || M32(o) != 0x4fac18u) continue; u32 w = M32(o + 0x1b0); if (w < 0x1000000 || w >= PZ_TOP) continue; P[2 * n] = pz_f(w + 0x34); P[2 * n + 1] = pz_f(w + 0x38); n++;
    if (n < 96) { P[2 * n] = pz_f(o + 0x2c) + 8; P[2 * n + 1] = pz_f(o + 0x30) + 20; n++; } // (the house: a right click on a house with an order makes its customer give up)
    if (getenv("POP_TOUCHLOG")) { static u32 told[32]; int k = 0; while (k < 32 && told[k] && told[k] != o) k++; if (k < 32 && !told[k]) { told[k] = o; fprintf(stderr, "[touch] customer %08x house %.0f,%.0f bubble %.0f,%.0f\n", o, pz_f(o + 0x2c), pz_f(o + 0x30), pz_f(w + 0x34), pz_f(w + 0x38)); } } }
  for (u32 q = M32(c + 0x3c), e = M32(c + 0x40); q && q < e && n < 96; q += 4) { u32 o = M32(q); if (!o || M32(o) != 0x4fafb8u) continue; P[2 * n] = pz_f(o + 0x2c) + 8; P[2 * n + 1] = pz_f(o + 0x30) + 20; n++; }
  for (u32 q = M32(c + 0x6c), e = M32(c + 0x70); q && q < e && q < M32(c + 0x6c) + 256 && n < 96; q += 4) { u32 o = M32(q); if (o < 0x1000000 || o >= PZ_TOP || M32(o) != 0x4fc558u) continue; P[2 * n] = pz_f(o + 0x2c); P[2 * n + 1] = pz_f(o + 0x30); n++; }
  float mw = (float)M32(c + 0x10) * 25, mh = (float)M32(c + 0xc) * 25; if (mw < 100 || mw > 800) mw = 700; if (mh < 100 || mh > 600) mh = 600;
  for (int r = 0; r <= 400; r += 20) for (int a = 0; a < (r ? 24 : 1); a++) { float px_ = (float)x + r * __builtin_cosf(a * 0.2618f), py_ = (float)y + r * __builtin_sinf(a * 0.2618f); if (px_ < 12 || py_ < 12 || px_ > mw - 12 || py_ > mh - 12) continue;
    int ok = 1; for (int i = 0; i < n && ok; i++) { float dx = P[2 * i] - px_, dy = P[2 * i + 1] - py_; if (dx * dx + dy * dy < 75 * 75) ok = 0; }
    if (ok) { *ox = (int)px_; *oy = (int)py_; return 1; } }
  return 0; }
// touch.h: how many things are carried (orders + a coupon or tip; the bonus round: 1 while a topping is picked)
int game_holding(void) { { u32 B = pz_bonus(); if (B) return M32(B + 0x170) != 0; } u32 L = pz_level(); if (!L) return 0; u32 b = M32(L + 0xa0), e = M32(L + 0xa4); return (b && e > b && e - b < 64 ? (int)((e - b) / 4) : 0) + (M32(L + 0xb0) != 0); }
// touch.h: in levels carried orders and coupons must be dragged (a miss puts them back); not in the bonus round
int game_touch_drag(void) { return pz_level() != 0 && !pz_bonus(); }
void H_scr_init(cpu_t *c) {
  pz_screen = c->ecx;
#ifndef __vita__
  if (getenv("POP_INPROBE")) { u32 vt = M32(pz_screen); fprintf(stderr, "[input] level screen %08x vtable %08x:", pz_screen, vt); for (int i = 0; i < 90; i++) fprintf(stderr, " %x", M32(vt + 4 * i)); fprintf(stderr, "\n"); }
#endif
  T_00436440(c);
}
// PC probe (POP_INPROBE=1): the level screen's two overridden event handlers (vtable +0xa8 = 435320, +0xc0 = 435340) forward the
// event to the object at screen +0x1fc (its vtable +0xa8 / +0xc0)
extern void T_00435320(cpu_t *c) __attribute__((weak)); extern void T_00435340(cpu_t *c) __attribute__((weak));
static void ev_log(cpu_t *c, int k) {
#ifndef __vita__
  static int on = -1; if (on < 0) on = getenv("POP_INPROBE") != 0; if (!on) return; u32 o = M32(c->ecx + 0x1fc), e = M32(c->esp + 4);
  fprintf(stderr, "[input] t=%.2f event %s obj %08x vt %08x -> %08x, arg %08x:", host_us() / 1e6, k ? "c0" : "a8", o, o ? M32(o) : 0, o ? M32(M32(o) + (k ? 0xc0 : 0xa8)) : 0, e);
  for (int i = 0; i < 8; i++) fprintf(stderr, " %08x", M32(e + 4 * i)); fprintf(stderr, "\n");
#endif
}
void H_ev_a8(cpu_t *c) { ev_log(c, 0); T_00435320(c); }
void H_ev_c0(cpu_t *c) { ev_log(c, 1); T_00435340(c); }
// PC probe: the base event dispatchers (event lists at +0xa0, +0xb0, +0xc0 ...: circular lists {next, prev, listener}; each listener's
// vtable +4 gets the event) for the level screen only
extern void T_004680c0(cpu_t *c) __attribute__((weak)); extern void T_00468100(cpu_t *c) __attribute__((weak)); extern void T_00468140(cpu_t *c) __attribute__((weak));
static void disp_log(cpu_t *c, int lst) {
#ifndef __vita__
  static int on = -1; if (on < 0) on = getenv("POP_INPROBE") != 0; if (!on || !pz_screen) return; u32 e = M32(c->esp + 4), h = M32(c->ecx + lst), p = M32(h); int k = 0;
  fprintf(stderr, "[input] t=%.2f widget %08x (vt %08x, handler %08x) list +%x event %08x (src %08x):", host_us() / 1e6, c->ecx, M32(c->ecx), M32(M32(c->ecx) + lst + 8), lst, e, M32(e)); for (int i = 1; i < 8; i++) fprintf(stderr, " %08x", M32(e + 4 * i));
  fprintf(stderr, "\n   listeners:"); while (p != h && k++ < 40) { u32 o = M32(p + 8); fprintf(stderr, " %08x(vt %08x f %08x)", o, M32(o), M32(M32(o) + 4)); p = M32(p); } fprintf(stderr, "\n");
#endif
}
void H_disp_a0(cpu_t *c) { disp_log(c, 0xa0); T_004680c0(c); }
void H_disp_b0(cpu_t *c) { disp_log(c, 0xb0); T_00468100(c); }
void H_disp_c0(cpu_t *c) { disp_log(c, 0xc0); T_00468140(c); }
// PC probe: base "deliver" methods (+0xa4 -> +0xa8, +0xb0 -> +0xb4, +0xbc -> +0xc0) for every widget
extern void T_00467c90(cpu_t *c) __attribute__((weak)); extern void T_00467ca0(cpu_t *c) __attribute__((weak)); extern void T_00467cb0(cpu_t *c) __attribute__((weak));
static void dl_log(cpu_t *c, int h) {
#ifndef __vita__
  static int on = -1; if (on < 0) on = getenv("POP_INPROBE") != 0; if (!on || !pz_screen) return; u32 e = M32(c->esp + 4);
  fprintf(stderr, "[input] t=%.2f deliver +%x widget %08x (vt %08x -> %08x) event:", host_us() / 1e6, h, c->ecx, M32(c->ecx), M32(M32(c->ecx) + h), e); for (int i = 0; i < 5; i++) fprintf(stderr, " %08x", M32(e + 4 * i)); fprintf(stderr, "\n");
#endif
}
void H_dl_a8(cpu_t *c) { dl_log(c, 0xa8); T_00467c90(c); }
void H_dl_b4(cpu_t *c) { dl_log(c, 0xb4); T_00467ca0(c); }
void H_dl_c0(cpu_t *c) { dl_log(c, 0xc0); T_00467cb0(c); }
// PC probe: per frame (4bd210), words of the OrderCursor layer (screen +0x1f4) that changed
extern void T_004bd210(cpu_t *c) __attribute__((weak));
void H_frame_probe(cpu_t *c) {
#ifndef __vita__
  static int on = -1; static u32 last[0x4c]; if (on < 0) on = getenv("POP_INPROBE") != 0;
  { static u32 lm[64]; static u32 M; const char *e = getenv("POP_WATCH"); if (on && e && !M) M = (u32)strtoul(e, 0, 16);
    if (M) { int any = 0; for (int i = 0; i < 64; i++) { u32 v = M32(M + 4 * i); if (v != lm[i]) { if (!any) fprintf(stderr, "[input] t=%.2f watch %08x:", host_us() / 1e6, M); any = 1; fprintf(stderr, " +%x=%08x", 4 * i, v); lm[i] = v; } } if (any) fprintf(stderr, "\n"); } }
  { static const char *sn; static int si; if (on && !sn) sn = getenv("POP_SNAP"); // "35.9,36.3,37.5": guest memory 0x521000..0x533000 and 0x1000000..0x5000000 to ~/popcap_vita/snap/s<i>.bin
    if (sn && *sn) { double at = atof(sn); if (host_us() / 1e6 >= at) { char f[300]; snprintf(f, sizeof f, "%s/popcap_vita/snap/s%d.bin", getenv("HOME"), si++); FILE *o = fopen(f, "wb");
        if (o) { fwrite(G + 0x521000, 1, 0x12000, o); fwrite(G + 0x1000000, 1, 0x4000000, o); fclose(o); fprintf(stderr, "[input] t=%.2f snapshot %s\n", host_us() / 1e6, f); }
        while (*sn && *sn != ',') sn++; if (*sn) sn++; } } }
  if (on && pz_screen) { static int once; u32 L = M32(M32(0x532900u) + 0x110); if (L && !once) { once = 1; u32 vt = M32(L); fprintf(stderr, "[input] level manager %08x vt %08x:", L, vt); for (int i = 0; i < 40; i++) fprintf(stderr, " %x:%x", 4 * i, M32(vt + 4 * i)); fprintf(stderr, "\n"); } }
  if (on) { static int lc = -1; static u32 lb; u32 L = M32(M32(0x532900u) + 0x110); int n = L && M32(L + 0xa0) ? (int)((M32(L + 0xa4) - M32(L + 0xa0)) >> 2) : 0; u32 b = L ? M32(L + 0xb0) : 0;
    if (n != lc || b != lb) { fprintf(stderr, "[input] t=%.2f held orders %d, held +b0 %08x\n", host_us() / 1e6, n, b); lc = n; lb = b; } }
  if (on && getenv("POP_DECO")) { static u32 dl[0x140]; static int first = 1; u32 D = M32(M32(0x532900u) + 0x110); if (D && M32(D) == 0x500e68u) D = 0; // decorate screen: full dump once, then changed words
    if (D) { int any = 0; for (int i = 0; i < 0x140; i++) { u32 v = M32(D + 4 * i); if (first || v != dl[i]) { if (!any) fprintf(stderr, "[input] t=%.2f deco %08x:", host_us() / 1e6, D); any = 1;
          fprintf(stderr, " +%x=%x", 4 * i, v); if (first && v >= 0x1000000 && v < PZ_TOP) fprintf(stderr, "(vt %x)", M32(v)); dl[i] = v; } } if (any) fprintf(stderr, "\n"); first = 0; } }
  if (on && getenv("POP_DECO")) { static int ls; int sec = (int)(host_us() / 1000000); if (sec != ls && pz_bonus()) { ls = sec; int T[96], n = game_targets(T, 32); fprintf(stderr, "[input] t=%.2f bonus state %d sel %x holding %d targets %d:", host_us() / 1e6, M32(pz_bonus() + 0x18), M32(pz_bonus() + 0x170), game_holding(), n);
      for (int i = 0; i < n; i++) fprintf(stderr, " %d,%d(%d)", T[3 * i], T[3 * i + 1], T[3 * i + 2]); fprintf(stderr, "\n"); } }
  { static const char *ms; static int mi; if (on && !ms) ms = getenv("POP_MENUDUMP"); // "6,8.5": the screen manager and the widget trees under it
    if (ms && *ms && host_us() / 1e6 >= atof(ms)) { u32 g = M32(0x532900u), S = M32(g + 0x40); fprintf(stderr, "[input] t=%.2f dump %d manager %08x:", host_us() / 1e6, mi++, S);
      for (int i = 0; i < 0x20; i++) { u32 v = M32(S + 4 * i); fprintf(stderr, " +%x=%x", 4 * i, v); if (v >= 0x1000000 && v < PZ_TOP) fprintf(stderr, "(vt %x)", M32(v)); } fprintf(stderr, "\n");
      for (int i = 0; i < 0x60; i++) { u32 v = M32(S + 4 * i); if (v < 0x1000000 || v >= PZ_TOP) continue; u32 vt = M32(v); fprintf(stderr, "[input]   M+%x = %08x vt %x", 4 * i, v, vt);
        if (vt == 0x4fd430u) fprintf(stderr, " SCREEN %.20s", M32(v + 0x28) >= 16 ? (char *)(G + M32(v + 0x14)) : (char *)(G + v + 0x14));
        else if (vt >= 0x1000000 && vt < PZ_TOP) { fprintf(stderr, " ->"); for (int j = 0; j < 6; j++) { u32 x = M32(v + 4 * j); fprintf(stderr, " %x", x); if (x >= 0x1000000 && x < PZ_TOP && M32(x) == 0x4fd430u) fprintf(stderr, "(SCREEN %.16s)", M32(x + 0x28) >= 16 ? (char *)(G + M32(x + 0x14)) : (char *)(G + x + 0x14)); } }
        fprintf(stderr, "\n"); }
      { int T[192], n = game_targets(T, 64); fprintf(stderr, "[input] menu targets %d:", n); for (int i = 0; i < n; i++) fprintf(stderr, " %d,%d(%d)", T[3 * i], T[3 * i + 1], T[3 * i + 2]); fprintf(stderr, "\n"); }
      u32 P = getenv("POP_MENUROOT") ? M32(S + 0xc) : M32(S + 0x128); if (0) for (u32 o = 0xa0; o < 0x140; o += 4) { u32 w = M32(g + o); if (w < 0x1000000 || w >= PZ_TOP) continue; u32 pa = M32(w + 0xc); if (pa) { fprintf(stderr, "[input] app+%x %08x vt %x parent %08x (vt %x)\n", o, w, M32(w), pa, pa >= 0x1000000 && pa < PZ_TOP ? M32(pa) : 0); if (pa >= 0x1000000 && pa < PZ_TOP) P = pa; } }
      if (P) { struct { u32 w; int d; } st[400]; int sp = 0; st[sp].w = P; st[sp++].d = 0; int cnt = 0;
        while (sp && cnt < 300) { sp--; u32 w = st[sp].w; int d = st[sp].d; cnt++; u32 nl = M32(w + 0x24); if (!getenv("POP_MENUALL") && M32(w) != 0x502bb0u && d > 1) { } else fprintf(stderr, "[input] %*s%08x vt %x [8 %x 6c %x 70 %x 9c %x a4 %x] pos %d,%d box %d,%d-%d,%d %.24s\n", 2 * d, "", w, M32(w), M32(w + 8), M32(w + 0x6c), M32(w + 0x70), M32(w + 0x9c), M32(w + 0xa4), (int)pz_f(w + 0x34), (int)pz_f(w + 0x38), (int)pz_f(w + 0x78), (int)pz_f(w + 0x7c), (int)pz_f(w + 0x80), (int)pz_f(w + 0x84), nl > 40 ? "?" : M32(w + 0x28) >= 16 ? (M32(w + 0x14) >= 0x1000000 && M32(w + 0x14) < PZ_TOP ? (char *)(G + M32(w + 0x14)) : "?") : (char *)(G + w + 0x14));
          u32 cb = M32(w + 0x10c), ce = M32(w + 0x110); if (d < 6 && cb >= 0x1000000 && ce < PZ_TOP && ce >= cb && ce - cb < 400 && !((ce - cb) & 3)) for (u32 q = ce; q > cb && sp < 399; ) { q -= 4; u32 k = M32(q); if (k >= 0x1000000 && k < PZ_TOP && M32(k) >= 0x4f0000u && M32(k) < 0x510000u) { st[sp].w = k; st[sp++].d = d + 1; } } } }
      u32 roots[] = { 0, 0 }; for (int r = 0; r < 2; r++) { u32 w = roots[r]; if (!w) continue; fprintf(stderr, "[input] root %08x vt %x kids:", w, M32(w));
        for (u32 q = M32(w + 0x10c), e = M32(w + 0x110); q < e && q < M32(w + 0x10c) + 200; q += 4) { u32 k = M32(q); fprintf(stderr, " %08x(vt %x pos %d,%d box %d,%d-%d,%d)", k, M32(k), (int)pz_f(k + 0x34), (int)pz_f(k + 0x38), (int)pz_f(k + 0x78), (int)pz_f(k + 0x7c), (int)pz_f(k + 0x80), (int)pz_f(k + 0x84)); } fprintf(stderr, "\n"); }
      while (*ms && *ms != ',') ms++; if (*ms) ms++; } }
  { static const char *cs; static int ci; if (on && !cs) cs = getenv("POP_CITY"); // "30,40": the city's and the level manager's vectors and their items
    if (cs && *cs && host_us() / 1e6 >= atof(cs)) { u32 L = M32(M32(0x532900u) + 0x110), C = L ? M32(L + 0x1c) : 0; fprintf(stderr, "[input] t=%.2f city %d L %08x (vt %x) city %08x (vt %x)\n", host_us() / 1e6, ci++, L, L ? M32(L) : 0, C, C ? M32(C) : 0);
      u32 objs[2] = { C, L }; for (int k = 0; k < 2 && C; k++) { u32 O = objs[k]; for (u32 o = 0; o < 0x200; o += 4) { u32 b = M32(O + o), e = M32(O + o + 4); if (b < 0x1000000 || b >= PZ_TOP || e <= b || e - b > 4096 || (e - b) & 3) continue;
        fprintf(stderr, "[input]  %s+%x: %u items:", k ? "L" : "city", o, (e - b) / 4); for (u32 q = b; q < e && q < b + 64; q += 4) { u32 x = M32(q); if (x >= 0x1000000 && x < PZ_TOP) fprintf(stderr, " %x(vt %x %d,%d)", x, M32(x), (int)pz_f(x + 0x2c), (int)pz_f(x + 0x30)); else fprintf(stderr, " %x", x); } fprintf(stderr, "\n"); } }
      if (C) for (u32 q = M32(C + 0x4c), e = M32(C + 0x50); q < e; q += 4) { u32 o = M32(q), w = M32(o + 0x1b0); fprintf(stderr, "[input]  customer %08x %d,%d bubble %08x", o, (int)pz_f(o + 0x2c), (int)pz_f(o + 0x30), w);
          if (w) { fprintf(stderr, " (vt %x at %d,%d):", M32(w), (int)pz_f(w + 0x34), (int)pz_f(w + 0x38)); for (int i = 0x40; i < 0x80; i++) { u32 v = M32(o + 4 * i); if (v) fprintf(stderr, " +%x=%x", 4 * i, v); } } fprintf(stderr, "\n"); }
      if (L) { fprintf(stderr, "[input]  Lraw:"); for (int i = 0; i < 0x100; i++) fprintf(stderr, " +%x=%x", 4 * i, M32(L + 4 * i)); fprintf(stderr, "\n"); }
      if (C) for (u32 q = M32(C + 0x6c), e = M32(C + 0x70); q < e; q += 4) { u32 x = M32(q); fprintf(stderr, "[input]  tip %08x:", x); for (int i = 0; i < 0x80; i++) { u32 v = M32(x + 4 * i); if (v) fprintf(stderr, " +%x=%x", 4 * i, v); } fprintf(stderr, "\n"); }
      if (C) { u32 x = M32(M32(C + 0x8c)); fprintf(stderr, "[input]  city+8c item %08x:", x); for (int i = 0; i < 0x40; i++) { u32 v = M32(x + 4 * i); if (v) fprintf(stderr, " +%x=%x", 4 * i, v); } fprintf(stderr, "\n"); }
      while (*cs && *cs != ',') cs++; if (*cs) cs++; } }
  if (on && getenv("POP_DECO") && host_us() > 32500000ull) { static int d2; u32 B = pz_bonus(); if (B && !d2) { d2 = 1; fprintf(stderr, "[input] sel %08x\n", M32(B + 0x170));
      for (u32 q = M32(B + 0x13c), e = M32(B + 0x140); q < e; q += 4) { u32 o = M32(q); fprintf(stderr, "[input] tgt %08x %d,%d:", o, (int)pz_f(o + 0x34), (int)pz_f(o + 0x38)); for (int i = 0x30; i < 0x80; i++) { u32 v = M32(o + 4 * i); if (v) fprintf(stderr, " +%x=%x", 4 * i, v); } fprintf(stderr, "\n"); }
      u32 gr = M32(B + 0x16c); for (u32 q = M32(gr + 0x10c), e = M32(gr + 0x110); q < e; q += 4) { u32 o = M32(q); fprintf(stderr, "[input] btn %08x vt %x:", o, M32(o)); for (int i = 0; i < 0x80; i++) { u32 v = M32(o + 4 * i); if (v) fprintf(stderr, " +%x=%x", 4 * i, v); } fprintf(stderr, "\n"); } } }
  if (on && getenv("POP_DECO") && host_us() > 21500000ull) { static int dd; u32 B = M32(M32(0x532900u) + 0x110); if (B && M32(B) == 0x5010b8u && !dd) { dd = 1;
      u32 offs[] = { 0x13c, 0x11c }; for (int k = 0; k < 2; k++) { u32 b = M32(B + offs[k]), e = M32(B + offs[k] + 4); fprintf(stderr, "[input] B+%x: %u items\n", offs[k], (e - b) / 4);
        for (u32 q = b; q < e && q < b + 40; q += 4) { u32 o = M32(q); fprintf(stderr, "   item %08x:", o); for (int i = 0; i < 0x30; i++) { u32 v = M32(o + 4 * i); if (v) fprintf(stderr, " +%x=%x", 4 * i, v); } fprintf(stderr, "\n"); } }
      u32 ws[] = { M32(B + 0x170), M32(B + 0x16c), M32(B + 0x14c), M32(B + 0x134) }; for (int k = 0; k < 4; k++) { u32 o = ws[k]; if (!o) continue; fprintf(stderr, "[input] widget %08x vt %08x:", o, M32(o)); for (int i = 0; i < 0x60; i++) { u32 v = M32(o + 4 * i); if (v) fprintf(stderr, " +%x=%x", 4 * i, v); } fprintf(stderr, "\n"); } } }
  if (on && host_us() > 35000000ull) { static int dt; if (!dt) { dt = 1; int T[192], n = game_targets(T, 64); fprintf(stderr, "[input] targets %d:", n); for (int i = 0; i < n; i++) fprintf(stderr, " %d,%d(%s)", T[3 * i], T[3 * i + 1], T[3 * i + 2] ? "kitchen" : "order"); fprintf(stderr, "\n"); } }
  if (on && host_us() > 34000000ull) { static int done; u32 L = M32(M32(0x532900u) + 0x110); if (L && !done) { done = 1; // vectors {begin, end, cap} in the level manager and what they hold
      fprintf(stderr, "[input] manager %08x raw:", L); for (u32 o = 0; o < 0x200; o += 4) { u32 x = M32(L + o); fprintf(stderr, " %x:%x", o, x); if (x >= 0x1000000 && x < PZ_TOP) fprintf(stderr, "(vt %x)", M32(x)); } fprintf(stderr, "\n");
      for (u32 o = 0; o < 0x200; o += 4) { u32 b = M32(L + o), e = M32(L + o + 4); if (b < 0x1000000 || e <= b || e - b > 1024 || (e - b) & 3) continue;
        fprintf(stderr, "[input] manager +%x: %u items:", o, (e - b) / 4); for (u32 q = b; q < e && q < b + 48; q += 4) { u32 x = M32(q); fprintf(stderr, " %08x(vt %08x)", x, x >= 0x1000000 && x < PZ_TOP ? M32(x) : 0); } fprintf(stderr, "\n"); } } }
  if (on && pz_screen) { static u32 lh; u32 h = M32(pz_screen + 0x1fc); if (h != lh) { { u32 g = h ? M32(h + 0x128) : 0; fprintf(stderr, "[input] t=%.2f screen+1fc %08x (vt %08x), +128 %08x (vt %08x, a8 %08x b4 %08x c0 %08x e0 %08x)\n", host_us() / 1e6, h, h ? M32(h) : 0, g, g ? M32(g) : 0, g ? M32(M32(g) + 0xa8) : 0, g ? M32(M32(g) + 0xb4) : 0, g ? M32(M32(g) + 0xc0) : 0, g ? M32(M32(g) + 0xe0) : 0); } lh = h; } }
  if (on && pz_screen) { u32 L = M32(pz_screen + 0x1f4); if (L) { int any = 0; for (int i = 0; i < 0x4c; i++) { u32 v = M32(L + 4 * i); if (v != last[i]) { if (!any) fprintf(stderr, "[input] t=%.2f layer %08x:", host_us() / 1e6, L); any = 1; fprintf(stderr, " +%x=%08x", 4 * i, v); last[i] = v; } } if (any) fprintf(stderr, "\n"); } }
#endif
  T_004bd210(c);
}
// ---- The controller's highlight and button prompts (pad.h; port/INPUT_PLAN.md phase 3, 2026-12-23) ----
// Targets with a stable id (the widget or object), a size for the highlight and a sub-kind of our own; ids of orders = their bubble.
#include "pad_api.h"
enum { PZ_ORDER = 1, PZ_POLICE, PZ_KITCHEN, PZ_TIP, PZ_COUPON, PZ_SPOT, PZ_SPOT2, PZ_TBUTTON, PZ_MBUTTON };
static int pp_ctx; // what the targets are: 1 a screen's buttons, 2 a dialog's, 3 a level, 4 the bonus round
static u32 pp_L, pp_B; static int pp_seq[64]; static char pp_last[32]; // (orders: age order; the last menu button Cross pressed)
static int tg_put(pad_tgt *t, int n, int max, float x, float y, int w, int h, int kind, int sub, u32 id, u32 aux) { if (n >= max || x < 0 || y < 0 || x > 800 || y > 600) return n;
  pad_tgt *o = &t[n]; o->x = (int)(x + 0.5f); o->y = (int)(y + 0.5f); o->w = w; o->h = h; o->kind = kind; o->sub = sub; o->id = id; o->aux = aux; return n + 1; }
static int wbox(u32 w, int *bw, int *bh) { float l = pz_f(w + 0x78), t = pz_f(w + 0x7c), r = pz_f(w + 0x80), b = pz_f(w + 0x84); *bw = (int)(r - l); *bh = (int)(b - t); if (*bw < 8 || *bw > 800) *bw = 0; if (*bh < 8 || *bh > 600) *bh = 0; return *bw && *bh; }
static int menu_pad(pad_tgt *t, const int *T, int n, int max) { int m = 0; for (int i = 0; i < n && i < 64; i++) { int bw, bh; wbox(mt_w[i], &bw, &bh); m = tg_put(t, m, max, (float)T[3 * i], (float)T[3 * i + 1], bw, bh, 3, PZ_MBUTTON, mt_w[i], 0); } return m; }
static u32 pz_oinfo(u32 cust) { u32 w = M32(cust + 0x1b0); if (w < 0x1000000 || w >= PZ_TOP) return 0; u32 i = M32(w + 0x14c); return i >= 0x1000000 && i < PZ_TOP ? i : 0; }
static int pz_crim(u32 i) { u32 x = M32(i + 0x18); return x >= 0x1000000 && x < PZ_TOP && G[x + 0x9c] == 0; }
// orders' ages: a number given when an order (bubble, order info) is first listed; entries not listed again are dropped
static u32 ag_w[64], ag_i[64]; static int ag_s[64], ag_n, ag_next;
static int pz_age(u32 w, u32 info, u32 *nw, u32 *ni, int *ns, int *nn) { int s = -1; for (int i = 0; i < ag_n; i++) if (ag_w[i] == w && ag_i[i] == info) { s = ag_s[i]; break; } if (s < 0) s = ++ag_next;
  if (*nn < 64) { nw[*nn] = w; ni[*nn] = info; ns[*nn] = s; (*nn)++; } return s; }
void profile_tick(void); // (profile.c: once a frame)
int game_pad_targets(pad_tgt *t, int max) { profile_tick(); int T[3 * 64], dlg; int nm = menu_targets(T, 64, &dlg, 1); pp_L = pp_B = 0;
  if (nm) { pp_ctx = 2; return menu_pad(t, T, nm, max); }
  u32 B = pz_bonus(); if (B) { pp_ctx = 4; pp_B = B; int n = 0; float dx = pz_f(B + 0x150) - pz_f(B + 0x12c), dy = pz_f(B + 0x154) - pz_f(B + 0x130); u32 sel = M32(B + 0x170);
    for (u32 q = M32(B + 0x13c), e = M32(B + 0x140); q && q < e && q < M32(B + 0x13c) + 400; q += 4) { u32 w = M32(q); if (!w) continue; float x = pz_f(w + 0x34) - dx, y = pz_f(w + 0x38) - dy; int taken = 0;
      for (u32 r = M32(B + 0x11c), f = M32(B + 0x120); r && r < f && r < M32(B + 0x11c) + 400; r += 4) { u32 u = M32(r); if (!u) continue; float ax = pz_f(u + 0x34) - x, ay = pz_f(u + 0x38) - y; if (ax * ax + ay * ay < 144) { taken = 1; break; } }
      u32 ty = M32(w + 0x184); if (!taken) { int mine = !sel || !ty || ty == sel; n = tg_put(t, n, max, x, y, 34, 34, mine ? 0 : 2, mine ? PZ_SPOT : PZ_SPOT2, w, ty); } }
    u32 gr = M32(B + 0x16c); if (gr) for (u32 q = M32(gr + 0x10c), e = M32(gr + 0x110); q && q < e && q < M32(gr + 0x10c) + 160; q += 4) { u32 w = M32(q); if (!w) continue; int bw, bh; wbox(w, &bw, &bh);
      n = tg_put(t, n, max, pz_f(gr + 0x34) + (pz_f(w + 0x78) + pz_f(w + 0x80)) / 2, pz_f(gr + 0x38) + (pz_f(w + 0x7c) + pz_f(w + 0x84)) / 2, bw, bh, 1, PZ_TBUTTON, w, M32(w + 0x130)); }
    return n; }
  u32 L = pz_level(); u32 c = L ? M32(L + 0x1c) : 0;
  if (!c || M32(c) != 0x4fa66cu) { nm = menu_targets(T, 64, &dlg, 0); pp_ctx = nm ? (dlg ? 2 : 1) : 0; return menu_pad(t, T, nm, max); }
  pp_ctx = 3; pp_L = L; int n = 0; u32 nw[64], ni[64]; int ns[64], nn = 0;
  for (u32 q = M32(c + 0x4c), e = M32(c + 0x50); q && q < e && n < max; q += 4) { u32 o = M32(q); if (!o || M32(o) != 0x4fac18u) continue; u32 w = M32(o + 0x1b0);
    if (w < 0x1000000 || w >= PZ_TOP || M32(w) < 0x4f0000u || M32(w) >= 0x510000u || !pz_clickable(w)) continue; int pol = M32(w) == 0x500928u; u32 info = pz_oinfo(o);
    int k = n; n = tg_put(t, n, max, pz_f(w + 0x34), pz_f(w + 0x38), 54, 54, pol ? 1 : 0, pol ? PZ_POLICE : PZ_ORDER, w, info); if (n > k && k < 64) pp_seq[k] = pol ? 0 : pz_age(w, info, nw, ni, ns, &nn); }
  memcpy(ag_w, nw, sizeof nw); memcpy(ag_i, ni, sizeof ni); memcpy(ag_s, ns, sizeof ns); ag_n = nn;
  for (u32 q = M32(c + 0x3c), e = M32(c + 0x40); q && q < e && n < max; q += 4) { u32 o = M32(q); if (!o || M32(o) != 0x4fafb8u) continue; u32 k = M32(o + 0x1b0);
    n = tg_put(t, n, max, pz_f(o + 0x2c) + 8, pz_f(o + 0x30) + 20, 64, 64, 1, PZ_KITCHEN, o, k >= 0x1000000 && k < PZ_TOP ? M32(k + 0x14c) : 0); }
  for (u32 q = M32(c + 0x6c), e = M32(c + 0x70); q && q < e && q < M32(c + 0x6c) + 256 && n < max; q += 4) { u32 o = M32(q); if (o < 0x1000000 || o >= PZ_TOP || M32(o) != 0x4fc558u) continue;
    n = tg_put(t, n, max, pz_f(o + 0x2c), pz_f(o + 0x30), 44, 44, 4, PZ_TIP, o, 0); }
  { u32 cp[4]; int nc = coupons(L, cp); for (int i = 0; i < nc && n < max; i++) if (M32(cp[i] + 0x170)) { int bw, bh; wbox(cp[i], &bw, &bh); n = tg_put(t, n, max, pz_f(cp[i] + 0x34), pz_f(cp[i] + 0x38), bw ? bw : 60, bh ? bh : 60, 4, PZ_COUPON, cp[i], 0); } }
  return n; }
// the level: what is carried (orders: the first one's kind and whether it is a criminal's)
static int pp_carry(u32 L, u32 *kind, int *crim) { u32 b = M32(L + 0xa0), e = M32(L + 0xa4); int n = b && e > b && e - b < 64 ? (int)((e - b) / 4) : 0; *kind = 0; *crim = 0;
  if (n) { u32 i = pz_oinfo(M32(b)); if (i) { *kind = M32(i + 0x14); *crim = pz_crim(i); } } return n; }
static int pp_held(u32 L, u32 id) { for (u32 r = M32(L + 0xa0), e = M32(L + 0xa4); r && r < e && r < M32(L + 0xa0) + 64; r += 4) { u32 o = M32(r); if (o >= 0x1000000 && o < PZ_TOP && M32(o + 0x1b0) == id) return 1; } return 0; }
static int pp_find(const pad_tgt *t, int n, int sub, u32 aux, int use_aux) { for (int i = 0; i < n; i++) if (t[i].sub == sub && (!use_aux || t[i].aux == aux)) return i; return -1; }
static int pp_dest(const pad_tgt *t, int n, u32 kind, int crim) { return crim ? pp_find(t, n, PZ_POLICE, 0, 0) : pp_find(t, n, PZ_KITCHEN, kind, 1); }
static int pp_oldest(const pad_tgt *t, int n, const pad_tgt *after) { int best = -1, s0 = -1; if (after && after->sub == PZ_ORDER) for (int i = 0; i < n && i < 64; i++) if (t[i].id == after->id) s0 = pp_seq[i];
  for (int pass = 0; pass < 2 && best < 0; pass++, s0 = -1) for (int i = 0; i < n && i < 64; i++) if (t[i].sub == PZ_ORDER && pp_seq[i] > s0 && (best < 0 || pp_seq[i] < pp_seq[best])) best = i; return best; }
// the next / previous target of these sub-kinds after cur, in list order (wraps); test(i) = 0 skips one
static int pp_cycle(const pad_tgt *t, int n, const pad_tgt *cur, int sub1, int sub2, int step, int (*test)(const pad_tgt *)) { int k = -1; if (cur) for (int i = 0; i < n; i++) if (t[i].id == cur->id) { k = i; break; }
  for (int j = 1; j <= n; j++) { int i = k < 0 ? (step > 0 ? j - 1 : n - j) : ((k + step * j) % n + n) % n; if ((t[i].sub == sub1 || t[i].sub == sub2) && (!test || test(&t[i]))) return i; } return -1; }
static u32 pp_kind_; static int pz_stack_limit(u32 L, u32 kind); static int pp_stackable(const pad_tgt *x) { return x->aux && M32(x->aux + 0x14) == pp_kind_ && !pz_crim(x->aux) && !pp_held(pp_L, x->id); }
// the bonus round: the button of a topping that still has a free spot (the selected one's spots first)
static int pp_needed_button(const pad_tgt *t, int n) { for (int i = 0; i < n; i++) if ((t[i].sub == PZ_SPOT || t[i].sub == PZ_SPOT2) && t[i].aux) { int k = pp_find(t, n, PZ_TBUTTON, t[i].aux, 1); if (k >= 0) return k; } return -1; }
static int pp_near_spot(const pad_tgt *t, int n, const pad_tgt *cur, u32 sel) { int best = -1; float bd = 1e9f; int x = cur ? cur->x : 205, y = cur ? cur->y : 280;
  for (int i = 0; i < n; i++) if (t[i].sub == PZ_SPOT && (!sel || t[i].aux == sel || !t[i].aux)) { float dx = (float)(t[i].x - x), dy = (float)(t[i].y - y), d = dx * dx + dy * dy; if (d < bd) { bd = d; best = i; } } return best; }
static int pp_named(const pad_tgt *t, int n, const char *const *names) { char nm[48]; for (int k = 0; names[k]; k++) for (int i = 0; i < n; i++) if (t[i].sub == PZ_MBUTTON) { pz_wname(t[i].id, nm, sizeof nm); if (!strcmp(nm, names[k])) return i; } return -1; }
static int pp_quitting(void) { return !strcmp(pp_last, "Quit") || !strcmp(pp_last, "quit"); }
void game_pad_pressed(const pad_tgt *cur) { if (cur->sub == PZ_MBUTTON) pz_wname(cur->id, pp_last, sizeof pp_last); }
// gameplay (a level, the bonus round) uses the free pointer: the stick aims, nothing jumps (the user 2026-12-23: "there's really no skills
// when all you can do is just select the pizza and it automatically choose the right spot"). Menus keep the highlight.
int game_pad_free(void) { return pp_ctx == 3 || pp_ctx == 4; }
int game_pad_follow(const pad_tgt *cur, const pad_tgt *t, int n, pad_tgt *want) {
  static int ctx0, n0, cp0, placed0; static u32 L0, B0, sel0, st0; int k = -1;
  if (pp_ctx == 1 || pp_ctx == 2) { if (!cur && n) { static const char *const def[] = { "continueButton", "returnToGame", "Done", "DoneBtn", "ok", "SpeedGame", 0 }, *const yes[] = { "YesBtn", 0 }, *const no[] = { "noBtn", 0 };
      k = pp_named(t, n, pp_quitting() ? no : yes); if (k < 0) k = pp_named(t, n, def); if (k < 0) k = 0; } }
  else if (pp_ctx == 3) { u32 kind; int crim, c = pp_carry(pp_L, &kind, &crim), cp = M32(pp_L + 0xb0) != 0; if (pp_L != L0) { L0 = pp_L; n0 = c; cp0 = cp; }
    if (c > 0 && c != n0) k = pp_dest(t, n, kind, crim); else if (cp && !cp0) k = pp_oldest(t, n, 0);
    n0 = c; cp0 = cp; }
  else if (pp_ctx == 4) { u32 B = pp_B, sel = M32(B + 0x170), st = M32(B + 0x18); int placed = 0; for (u32 r = M32(B + 0x11c), f = M32(B + 0x120); r && r < f && r < M32(B + 0x11c) + 400; r += 4) placed++;
    if (B != B0) { B0 = B; sel0 = sel; placed0 = placed; st0 = ~0u; }
    if (sel && (sel != sel0 || placed != placed0)) { k = pp_near_spot(t, n, cur, sel); if (k < 0) k = pp_needed_button(t, n); }
    else if (!sel && st == 1 && (sel0 || st0 != 1)) k = pp_needed_button(t, n);
    sel0 = sel; placed0 = placed; st0 = st; }
  ctx0 = pp_ctx; if (k < 0) return 0; *want = t[k]; return 1; }
int game_pad_button(int btn, const pad_tgt *cur, const pad_tgt *t, int n, pad_tgt *want, u32 *key) { int k = -1;
  if (pp_ctx == 3) { u32 kind; int crim, c = pp_carry(pp_L, &kind, &crim), cp = M32(pp_L + 0xb0) != 0; (void)crim; // (free pointer: only Circle)
    if (btn == PB_CIRCLE) return c || cp ? PA_RCLICK : PA_NONE; return PA_NONE; }
  else if (pp_ctx == 4) return PA_NONE;
  else if (pp_ctx == 1 || pp_ctx == 2) { static const char *const lf[] = { "leftButton", "leftArrow", 0 }, *const rt[] = { "rightButton", "rightArrow", 0 }, *const st[] = { "continueButton", 0 },
      *const ret[] = { "returnToGame", 0 }, *const no[] = { "noBtn", 0 }, *const yes[] = { "YesBtn", 0 }, *const mm[] = { "SpeedGame", 0 };
    if (btn == PB_L || btn == PB_R) { k = pp_named(t, n, btn == PB_L ? lf : rt); if (k >= 0) { *want = t[k]; return PA_CLICK; } return PA_NONE; }
    if (btn == PB_CIRCLE) { if (pp_ctx == 1 && n == 1 && pp_named(t, n, st) >= 0) { *key = 0x1b; return PA_KEY; } // (a story: Esc skips it)
      if (pp_named(t, n, st) >= 0) return PA_NONE;
      if ((k = pp_named(t, n, ret)) >= 0) { *want = t[k]; return PA_CLICK; }
      if (pp_named(t, n, yes) >= 0) { if (pp_quitting() && (k = pp_named(t, n, no)) >= 0) { *want = t[k]; return PA_CLICK; } return PA_NONE; } // ("continue your saved game?": no = a new game; never on Circle)
      if (pp_named(t, n, mm) >= 0) return PA_NONE; *key = 0x1b; return PA_KEY; }
    if (btn == PB_TRIANGLE) return pp_ctx == 2 || pp_named(t, n, mm) < 0 ? PA_KEYBOARD : PA_NONE; }
  if (k < 0) return PA_NONE; *want = t[k]; return PA_FOCUS; }
static int pp_add(pad_prompt *p, int np, int max, int btn, const char *s) { if (np < max) { p[np].btn = btn; snprintf(p[np].label, sizeof p[np].label, "%s", s); np++; } return np; }
int game_pad_prompts(const pad_tgt *cur, const pad_tgt *t, int n, pad_prompt *p, int max, char *item, int item_n) { int np = 0; const char *it = "";
  if (pp_ctx == 3) { u32 kind; int crim, c = pp_carry(pp_L, &kind, &crim), cp = M32(pp_L + 0xb0) != 0; (void)kind; (void)crim;
    if (cur) switch (cur->sub) { // (what is under the pointer, by its kind only: whether it fits is the player's call)
      case PZ_ORDER: it = cp ? "Use coupon" : c ? "Stack" : "Pick up"; break;
      case PZ_POLICE: it = c ? "Arrest" : ""; break;
      case PZ_KITCHEN: it = c ? "Deliver" : ""; break;
      case PZ_TIP: it = c || cp ? "" : "Collect"; break;
      case PZ_COUPON: it = c || cp ? "" : "Take coupon"; break; }
    np = pp_add(p, np, max, PB_CROSS, *it ? it : "Click");
    if (c || cp) np = pp_add(p, np, max, PB_CIRCLE, "Put back");
    np = pp_add(p, np, max, PB_START, "Pause");
    np = pp_add(p, np, max, PB_STICK, "Pointer");
    np = pp_add(p, np, max, PB_DPAD, "Nudge"); }
  else if (pp_ctx == 4) { u32 sel = M32(pp_B + 0x170);
    if (cur) it = cur->sub == PZ_TBUTTON ? "Choose" : (cur->sub == PZ_SPOT || cur->sub == PZ_SPOT2) && sel ? "Place" : "";
    np = pp_add(p, np, max, PB_CROSS, *it ? it : "Click");
    np = pp_add(p, np, max, PB_START, "Pause");
    np = pp_add(p, np, max, PB_STICK, "Pointer");
    np = pp_add(p, np, max, PB_DPAD, "Nudge"); }
  else if (pp_ctx == 1 || pp_ctx == 2) { static const char *const lr[] = { "leftButton", "leftArrow", "rightButton", "rightArrow", 0 }, *const st[] = { "continueButton", 0 }, *const ret[] = { "returnToGame", 0 },
      *const yes[] = { "YesBtn", 0 }, *const mm[] = { "SpeedGame", 0 };
    int story = pp_ctx == 1 && pp_named(t, n, st) >= 0 && n == 1; // (a story screen: Esc skips it; the Daily Report's NEXT is a dialog)
    np = pp_add(p, np, max, PB_CROSS, story ? "Next" : "Select");
    if (story) np = pp_add(p, np, max, PB_CIRCLE, "Skip");
    else if (pp_named(t, n, ret) >= 0) np = pp_add(p, np, max, PB_CIRCLE, "Resume");
    else if (pp_named(t, n, yes) >= 0) { if (pp_quitting()) np = pp_add(p, np, max, PB_CIRCLE, "No"); }
    else if (pp_named(t, n, mm) < 0) np = pp_add(p, np, max, PB_CIRCLE, "Back");
    if (pp_ctx == 2 && pp_named(t, n, yes) < 0 && pp_named(t, n, ret) < 0 && pp_named(t, n, st) < 0) np = pp_add(p, np, max, PB_TRIANGLE, "Keyboard");
    if (n > 1) np = pp_add(p, np, max, PB_DPAD, "Move");
    if (pp_named(t, n, lr) >= 0) { np = pp_add(p, np, max, PB_L, "Page"); np = pp_add(p, np, max, PB_R, "Page"); }
    np = pp_add(p, np, max, PB_STICK, "Pointer"); }
  snprintf(item, (size_t)item_n, "%s", pp_ctx >= 3 ? it : ""); return np; }

// How many orders of a kind may be carried (41a670): 1 when [[0x532900]+0x58] == 2, else the topping's saved level + 1 from the map at
// [L+0x2c]+0x14 (MSVC std::map: head = [map+4], root = [head+4]; node +0 left, +8 right, +0xc key, +0x10 value, byte +0x15 = nil)
static int pz_stack_limit(u32 L, u32 kind) { u32 g = M32(0x532900u); if (g && M32(g + 0x58) == 2) return 1; u32 o = M32(L + 0x2c); if (o < 0x1000000 || o >= PZ_TOP) return 1;
  u32 head = M32(o + 0x14 + 4); if (head < 0x1000000 || head >= PZ_TOP) return 1; u32 best = head, n = M32(head + 4); int guard = 0;
  while (n >= 0x1000000 && n < PZ_TOP && !G[n + 0x15] && guard++ < 64) { if (M32(n + 0xc) < kind) n = M32(n + 8); else { best = n; n = M32(n); } }
  if (best == head || kind < M32(best + 0xc)) return 1; u32 v = M32(best + 0x10); return v < 16 ? (int)v + 1 : 1; }
// touch.h (drag mode): a let-go at (x, y) is a drop the game takes: on an order of the carried kind with room in the stack (or any
// order with a coupon), on the police station with a criminal's order, on any kitchen (a wrong one sends the orders home: the game's rule)
int game_drop_ok(int x, int y) { u32 L = pz_level(); if (!L || pz_bonus()) return 1; pad_tgt T[64]; int n = game_pad_targets(T, 64), best = -1; float bd = 1e9f;
  for (int i = 0; i < n; i++) { float dx = (float)(T[i].x - x), dy = (float)(T[i].y - y), d = dx * dx + dy * dy, r = T[i].sub == PZ_KITCHEN ? 40.0f : 32.0f; if (d < r * r && d < bd) { bd = d; best = i; } }
  if (best < 0) return 0; const pad_tgt *t = &T[best]; u32 kind; int crim, c = pp_carry(L, &kind, &crim), cp = M32(L + 0xb0) != 0;
  if (t->sub == PZ_ORDER) return cp || (c && !crim && t->aux && M32(t->aux + 0x14) == kind && !pp_held(L, t->id) && c < pz_stack_limit(L, kind));
  if (t->sub == PZ_POLICE) return c && crim; if (t->sub == PZ_KITCHEN) return c > 0; return 0; }
#ifndef __vita__
// PC test bot (POP_AUTOPLAY=1): plays levels by itself - takes orders (stacking the same kind) to the kitchen of their kind and
// criminals' orders to the police, collects tips. For checking trophy signals and unlocking days on the PC; never in a Vita build.
// Order info = [bubble + 0x14c] (bubble = customer + 0x1b0): +0x14 = the pizza kind (a pointer), +0x18 = the special event (a criminal
// while its byte +0x9c is 0: their orders go to the police). A kitchen's kind = [[kitchen + 0x1b0] + 0x14c] (45adb0, 41c6f0).
static u32 ap_info(u32 cust) { u32 w = M32(cust + 0x1b0); if (w < 0x1000000 || w >= PZ_TOP) return 0; u32 i = M32(w + 0x14c); return i >= 0x1000000 && i < PZ_TOP ? i : 0; }
static int ap_crim(u32 i) { u32 x = M32(i + 0x18); return x >= 0x1000000 && x < PZ_TOP && G[x + 0x9c] == 0; }
#define ap_name pz_wname
static void ap_click(int x, int y, int f);
// menus between levels: press the button whose name is first in POP_AUTOPLAY_BTN (default "continueButton": a story's or the daily report's NEXT), once per
// 1.5 s while that screen shows; logs each new set of buttons
static int ap_menus(int f) { static int nf; if (f < nf) return 0; nf = f + 45; int dlg, T[3 * 24]; int n = menu_targets(T, 24, &dlg, 0); if (!n) return 0;
  char nm[24][48], all[1200] = ""; for (int i = 0; i < n && i < 24; i++) { ap_name(mt_w[i], nm[i], 48); strncat(all, nm[i], 60); if (getenv("POP_AUTOLOG")) { char b[24]; snprintf(b, sizeof b, "@%d,%d", T[3 * i], T[3 * i + 1]); strncat(all, b, 24); } strncat(all, " ", 2); }
  static char last[1200]; if (strcmp(all, last)) { strcpy(last, all); fprintf(stderr, "[auto] %.1f s buttons: %s\n", f / 30.0, all); }
  const char *pref = getenv("POP_AUTOPLAY_BTN"); if (!pref) pref = "continueButton"; char pb[256]; snprintf(pb, sizeof pb, "%s", pref);
  for (char *t = strtok(pb, ","); t; t = strtok(0, ",")) for (int i = 0; i < n && i < 24; i++) if (!strcasecmp(nm[i], t)) { fprintf(stderr, "[auto] press %s\n", nm[i]); ap_click(T[3 * i], T[3 * i + 1], f); return 1; }
  return 0; }
static int ap_cx, ap_cy, ap_cf; static u32 ap_last;
static u32 ap_sw[64]; static int ap_sf[64]; // (order bubbles and the frame each was first seen)
static int ap_seen(u32 w, int f) { int fr = -1; for (int i = 0; i < 64; i++) if (ap_sw[i] == w) { if (f - ap_sf[i] < 30 * 60) return ap_sf[i]; fr = i; break; }
  if (fr < 0) { int old = 0; for (int i = 1; i < 64; i++) if (ap_sf[i] < ap_sf[old]) old = i; fr = old; } ap_sw[fr] = w; ap_sf[fr] = f; return f; } // (the click under way: pointer moved at frame ap_cf, press 2 frames later, release 1 after that)
static int ap_log = -1; static const char *ap_why = "";
static void ap_click(int x, int y, int f) { if (ap_log < 0) ap_log = getenv("POP_AUTOLOG") != 0; if (ap_log) fprintf(stderr, "[auto] %.2f %s %d,%d\n", f / 30.0, ap_why, x, y); ap_cx = x; ap_cy = y; ap_cf = f; win_mouse(x, y); win_post(0x200, 0, (u32)(y << 16 | (x & 0xffff))); }
void game_autoplay(void) { static int f, last_n = -1, tries; f++;
  if (getenv("POP_AUTODUMP") && f % 15 == 0) { u32 L = pz_level(); u32 c = L ? M32(L + 0x1c) : 0; if (c) for (u32 q = M32(c + 0x4c), e = M32(c + 0x50); q && q < e; q += 4) { u32 o = M32(q); if (!o || M32(o) != 0x4fac18u) continue; u32 w = M32(o + 0x1b0); if (w < 0x1000000 || w >= PZ_TOP) continue;
    u32 sm = w + 0x134; fprintf(stderr, "[adump] %.1f w %08x vt %08x pos %.0f,%.0f st %08x stvt %08x f14 %08x click %d kind %08x\n", f / 30.0, w, M32(w), pz_f(w + 0x34), pz_f(w + 0x38), M32(sm + 12), M32(M32(sm + 12)), M32(M32(M32(sm + 12)) + 0x14), pz_clickable(w), ap_info(o) ? M32(ap_info(o) + 0x14) : 0); } }
  if (ap_cf) { u32 l = (u32)(ap_cy << 16 | (ap_cx & 0xffff)); if (f == ap_cf + 2) win_post(0x201, 1, l); else if (f == ap_cf + 3) win_post(0x202, 0, l); else if (f >= ap_cf + 8) ap_cf = 0; return; }
  if (getenv("POP_AUTODUMP") && f % 90 == 0) { u32 B = pz_bonus(); if (B) { fprintf(stderr, "[bdump] %.0f", f / 30.0); for (u32 o = 0; o < 0x1c0; o += 4) fprintf(stderr, " %x=%x", o, M32(B + o)); fprintf(stderr, "\n"); } }
  if (ap_menus(f)) return;
  { static double i0 = -1, i1; if (i0 < 0) { i0 = 0; const char *e = getenv("POP_AUTOIDLE"); if (e) sscanf(e, "%lf-%lf", &i0, &i1); } if (f / 30.0 >= i0 && f / 30.0 < i1) return; } // (PC test: POP_AUTOIDLE=a-b seconds of no play)
  { u32 B = pz_bonus(); if (B) { static int bi; u32 bs = M32(B + 0x18); if (bs != 1 && bs != 3) return; int T[3 * 64]; int nt = bonus_targets(B, T, 64); // (bonus round: a spot for the selected topping, else the next topping button)
      if (M32(B + 0x170)) for (int i = 0; i < nt; i++) if (T[3 * i + 2] == 0) { ap_why = "spot"; ap_click(T[3 * i], T[3 * i + 1], f); return; }
      int nb = 0; for (int i = 0; i < nt; i++) if (T[3 * i + 2] == 1) nb++; if (!nb) return; int k = bi++ % nb;
      for (int i = 0; i < nt; i++) if (T[3 * i + 2] == 1 && !k--) { ap_why = "topping"; ap_click(T[3 * i], T[3 * i + 1], f); return; } return; } }
  u32 L = pz_level(); if (!L) return; u32 c = M32(L + 0x1c);
  { int dlg, T[24]; if (menu_targets(T, 8, &dlg, 1)) return; }
  for (u32 q = M32(c + 0x6c), e = M32(c + 0x70); q && q < e && q < M32(c + 0x6c) + 256; q += 4) { u32 o = M32(q); if (o < 0x1000000 || o >= PZ_TOP || M32(o) != 0x4fc558u) continue;
    if (!(M32(L + 0xa0) && M32(L + 0xa4) > M32(L + 0xa0)) && !M32(L + 0xb0)) { ap_why = "tip"; ap_click((int)pz_f(o + 0x2c), (int)pz_f(o + 0x30), f); return; } }
  u32 cb = M32(L + 0xa0), ce = M32(L + 0xa4); int n = cb && ce > cb ? (int)((ce - cb) / 4) : 0;
  { static int cf; if (!strcmp(ap_why, "coupon") && !cf) cf = f; if (cf && f < cf + 40 && getenv("POP_AUTODUMP")) { fprintf(stderr, "[adump] f+%d L:", f - cf); for (u32 o = 0x98; o < 0xc8; o += 4) fprintf(stderr, " %x=%08x", o, M32(L + o)); fprintf(stderr, "\n"); } }
  if (getenv("POP_AUTODUMP") && f % 150 == 0) { u32 cp[4]; int nc = coupons(L, cp); for (int i = 0; i < nc; i++) { fprintf(stderr, "[adump] %.1f coupon %08x vt %08x f70 %08x pos %.0f,%.0f words:", f / 30.0, cp[i], M32(cp[i]), M32(cp[i] + 0x70), pz_f(cp[i] + 0x34), pz_f(cp[i] + 0x38)); for (u32 o = 0; o < 0x200; o += 4) fprintf(stderr, " %x=%08x", o, M32(cp[i] + o)); fprintf(stderr, "\n"); } if (!nc) fprintf(stderr, "[adump] no coupons\n"); }
  if (!n && !M32(L + 0xb0) && getenv("POP_AUTOCOUPON")) { static u32 used; if (used != L) { u32 cp[4]; int nc = coupons(L, cp); for (int i = 0; i < nc; i++) if (M32(cp[i] + 0x170)) { used = L; ap_why = "coupon"; { int x = (int)pz_f(cp[i] + 0x34), y = (int)pz_f(cp[i] + 0x38); if (getenv("POP_AUTOCOUPON")[0] == 'h') { win_mouse(x, y); win_post(0x200, 0, (u32)(y << 16 | x)); if (ap_log > 0) fprintf(stderr, "[auto] %.2f coupon hover %d,%d\n", f / 30.0, x, y); } else ap_click(x, y, f); } return; } } }
  if (M32(L + 0xb0)) { static int k; u32 pick = 0; int pa = -1; for (u32 q = M32(c + 0x4c), e = M32(c + 0x50); q && q < e; q += 4) { u32 o = M32(q); if (!o || M32(o) != 0x4fac18u) continue; u32 w = M32(o + 0x1b0); if (w < 0x1000000 || w >= PZ_TOP || M32(w) != 0x5003b8u || !pz_clickable(w)) continue; int a = f - ap_seen(w, f); if (a > pa) { pa = a; pick = w; } }
    if (pick && k++ < 8) { ap_why = "coupon-order"; ap_click((int)pz_f(pick + 0x34), (int)pz_f(pick + 0x38), f); } else if (pick) { k = 0; win_post(0x204, 2, 0); win_post(0x205, 0, 0); } return; } // (no order yet: wait) // (a coupon in hand: use it on the oldest order)
  if (!n) { last_n = -1; tries = 0; u32 pick = 0, pk = 0; int pa = -1, ka = -1; // (the oldest order; the kind delivered last if it is nearly as old: 5 in a row = a combo)
    for (u32 q = M32(c + 0x4c), e = M32(c + 0x50); q && q < e; q += 4) { u32 o = M32(q); if (!o || M32(o) != 0x4fac18u) continue; u32 w = M32(o + 0x1b0); if (w < 0x1000000 || w >= PZ_TOP || M32(w) != 0x5003b8u || !pz_clickable(w)) continue;
      int a = f - ap_seen(w, f); u32 i = ap_info(o); if (a > pa) { pa = a; pick = w; } if (i && M32(i + 0x14) == ap_last && !ap_crim(i) && a > ka) { ka = a; pk = w; } }
    if (pk && ka >= pa - 150) pick = pk;
    if (pick) { ap_why = "order"; ap_click((int)pz_f(pick + 0x34), (int)pz_f(pick + 0x38), f); last_n = 0; } return; }
  u32 i0 = ap_info(M32(cb)); if (!i0) { win_post(0x204, 2, 0); win_post(0x205, 0, 0); return; } u32 kind = M32(i0 + 0x14); int crim = ap_crim(i0);
  if (n > last_n && n < 6 && !crim) { last_n = n; // (stack another waiting order of the same kind)
    for (u32 q = M32(c + 0x4c), e = M32(c + 0x50); q && q < e; q += 4) { u32 o = M32(q); if (!o || M32(o) != 0x4fac18u) continue; u32 w = M32(o + 0x1b0); if (w < 0x1000000 || w >= PZ_TOP || M32(w) != 0x5003b8u || !pz_clickable(w)) continue;
      int held = 0; for (u32 r = cb; r < ce; r += 4) if (M32(r) == o) held = 1; if (held) continue; u32 i = ap_info(o); if (!i || M32(i + 0x14) != kind || ap_crim(i)) continue;
      ap_why = "stack"; ap_click((int)pz_f(w + 0x34), (int)pz_f(w + 0x38), f); return; } }
  last_n = n; if (++tries > 6) { tries = 0; if (ap_log > 0) fprintf(stderr, "[auto] %.2f drop %d\n", f / 30.0, n); win_post(0x204, 2, 0); win_post(0x205, 0, 0); return; } // (stuck: drop them)
  if (crim) { for (u32 q = M32(c + 0x4c), e = M32(c + 0x50); q && q < e; q += 4) { u32 o = M32(q); if (!o || M32(o) != 0x4fac18u) continue; u32 w = M32(o + 0x1b0); if (w >= 0x1000000 && w < PZ_TOP && M32(w) == 0x500928u && pz_clickable(w)) { ap_why = "police"; ap_click((int)pz_f(w + 0x34), (int)pz_f(w + 0x38), f); return; } } return; }
  for (u32 q = M32(c + 0x3c), e = M32(c + 0x40); q && q < e; q += 4) { u32 o = M32(q); if (!o || M32(o) != 0x4fafb8u) continue; u32 k = M32(o + 0x1b0); if (k < 0x1000000 || k >= PZ_TOP || M32(k + 0x14c) != kind) continue;
    ap_last = kind; ap_why = "kitchen"; ap_click((int)pz_f(o + 0x2c) + 8, (int)pz_f(o + 0x30) + 20, f); return; } }
#endif

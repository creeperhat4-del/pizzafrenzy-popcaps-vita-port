// touch.h: touch screen -> the game's mouse (2026-12-23; port/INPUT_PLAN.md). Shared by host_vita.c (front panel) and host_sdl.c
// (scripted touches, POP_TOUCH, for PC checks). Coordinates are game pixels. One rule set for every screen; the only thing it asks the
// game is game_holding() (weak; native/<game>/input.c): 1 = the player carries something that the next click puts down (Pizza
// Frenzy: orders or a coupon), 0 = no, absent = always 0 (plain mouse).
// - Not carrying at touch-down: a real press at the finger (after the pointer rested there 2 game frames: the game routes a press to
//   the object under the pointer, which it updates on the frame after the pointer moved); the finger then moves with the button held
//   (sliders, buttons that fire on release); letting go = release. If the press picked something up and the finger moved more than
//   ~20 pixels, a click follows where the finger let go: drag and drop in one gesture (also onto another order = stacking).
// - Carrying at touch-down: no press; the pointer (and what is carried) follows the finger; letting go = a click there (tap a kitchen,
//   or drag anywhere and let go on it; a click on empty ground does nothing in Pizza Frenzy, so nothing is lost).
// - Touch-down on a pick-up button (game_pick_at(x, y) = 1, weak; Pizza Frenzy: the bonus round's topping buttons, which select on
//   release over them): always the real press, even while carrying; when the finger then moves away (> ~20 pixels) the release goes
//   out at once, still on the button (so it selects), and the rest is the carrying case: letting go = a click there. Drag from a
//   topping button straight onto the pizza.
// Clicks are a press and, one frame later, a release. A new touch while a click is still being sent waits for it.
#ifndef TOUCH_H
#define TOUCH_H
int game_holding(void) __attribute__((weak)); int game_pick_at(int x, int y) __attribute__((weak));
// game_touch_drag() = 1 (weak; Pizza Frenzy: in levels, the user 2026-12-23 "make it so that you need to drag and drop to combine /
// deliver, and if you missed it the pizza went back"): what is carried must be dragged. A let-go is a click there; if the game still
// carries the same number of things after it (not stacked, not delivered) a right click puts them back. A let-go where the touch
// began (a tap) puts them back at once. After a stack the stack stays at the let-go point: a touch starting near it drags it on; a
// touch elsewhere puts it back first. game_holding() then returns how many things are carried (Pizza Frenzy: orders + coupon).
int game_touch_drag(void) __attribute__((weak));
int game_drop_ok(int x, int y) __attribute__((weak)); // (drag mode: 1 = a let-go at (x, y) is a valid drop; else no click at all, it goes back at once:
// a refused click in Pizza Frenzy leaves that customer as the "thing under the pointer", and the next right click makes them give up)
static int tc_vf, tc_vn, tc_vpend; // (drag mode: the frame to look at the result of a let-go's click, the count before it)
static int tc_st, tc_frame, tc_mvf, tc_downf, tc_moved, tc_uppend, tc_click, tc_rel, tc_crel; // tc_st: 0 idle, 1 press waiting, 2 pressed, 3 carrying
static int tc_cx = -1, tc_cy = -1, tc_sx, tc_sy, tc_fx, tc_fy, tc_qd, tc_qx, tc_qy, tc_pick, tc_pickrel, tc_pickmv;
// tc_pick: this touch began on a pick-up button; tc_pickrel: frame its early release goes out; tc_pickmv: frame the pointer may follow
// the finger again (the game checks the live pointer when it handles a release, so the pointer stays on the button for that frame)
#ifndef __vita__
#include <stdio.h>
#define TCL(m) do { if (getenv("POP_TOUCHLOG")) fprintf(stderr, "[touch] f%d st%d pick%d prel%d pmv%d %s at %d,%d hold %d\n", tc_frame, tc_st, tc_pick, tc_pickrel, tc_pickmv, m, tc_cx, tc_cy, tc_holding()); } while (0)
#else
#define TCL(m)
#endif
static u32 tc_pos(void) { return (u32)(tc_cy << 16 | (tc_cx & 0xffff)); }
static int tc_holding(void) { return game_holding ? game_holding() > 0 : 0; }
static void tc_mv(int x, int y, int btn) { if (x == tc_cx && y == tc_cy) return; tc_cx = x; tc_cy = y; win_mouse(x, y); win_post(0x200, btn ? 1 : 0, tc_pos()); tc_mvf = tc_frame; }
static int tc_drag(void) { return game_touch_drag ? game_touch_drag() > 0 : 0; }
static int tc_count(void) { return game_holding ? game_holding() : 0; }
// Put back = the game's right click. Pizza Frenzy hands every press to the thing under the pointer, and a right click on another
// order (one the drag passed over) does nothing - the game keeps that order as the thing under the pointer: game_safe_spot (weak) gives a spot near (x, y) with nothing under
// it; the pointer goes there, the right click follows 3 frames later, then the pointer comes back once the game let go.
int game_safe_spot(int x, int y, int *ox, int *oy) __attribute__((weak));
static int tc_pbf, tc_pbst, tc_pbt, tc_pbrx, tc_pbry, tc_pbn, tc_pbtry; // (check frame; 1 = waiting at the safe spot since tc_pbt, 2 = clicked; count before; tries)
// (after a refused click the game shakes the carried order for 0.3 s and ignores clicks: a put back that did not take is tried again)
static void tc_putback_(void);
static void tc_putback(void) { tc_pbtry = 0; tc_pbn = game_holding ? game_holding() : 0; tc_putback_(); }
static void tc_putback_(void) { int sx = tc_cx, sy = tc_cy; tc_pbrx = tc_cx; tc_pbry = tc_cy; if (game_safe_spot) game_safe_spot(tc_cx, tc_cy, &sx, &sy);
  if (sx != tc_cx || sy != tc_cy) { tc_mv(sx, sy, 0); tc_pbst = 1; tc_pbt = tc_frame; TCL("put back: to a safe spot"); return; }
  TCL("put back"); win_post(0x204, 2, tc_pos()); win_post(0x205, 0, tc_pos()); tc_pbf = tc_frame + 4; }
static void tc_after_release(void) { tc_st = 0; if (!tc_holding()) return;
  if (!tc_drag()) { if (tc_moved) tc_click = 1; return; }
  if (tc_moved && (!game_drop_ok || game_drop_ok(tc_cx, tc_cy))) { tc_click = 1; tc_vpend = 1; tc_vn = tc_count(); } else tc_putback(); }
static void tch_down(int x, int y) {
  if (tc_st || tc_click || tc_crel || tc_rel || tc_pbst) { tc_qd = 1; tc_qx = x; tc_qy = y; return; } // (a click still going out: this touch starts after it)
  tc_sx = tc_fx = x; tc_sy = tc_fy = y; tc_moved = 0; tc_uppend = 0;
  tc_pick = game_pick_at ? game_pick_at(x, y) > 0 : 0;
  if (tc_holding() && !tc_pick && tc_drag() && (x - tc_cx) * (x - tc_cx) + (y - tc_cy) * (y - tc_cy) > 60 * 60) { tc_putback(); tc_qd = 1; tc_qx = x; tc_qy = y; return; } // (a stack left waiting, touched elsewhere: back home, then this touch)
  if (tc_holding() && !tc_pick) { tc_st = 3; tc_mv(x, y, 0); } else { tc_st = 1; tc_mv(x, y, 0); tc_downf = tc_frame; } }
static void tch_move(int x, int y) {
  if (tc_qd) { tc_qx = x; tc_qy = y; return; }
  tc_fx = x; tc_fy = y; if ((x - tc_sx) * (x - tc_sx) + (y - tc_sy) * (y - tc_sy) > 20 * 20) tc_moved = 1;
  if (tc_pickrel || tc_pickmv) return; // (the pointer stays on the button until its release has been handled)
  if (tc_st == 2 && tc_pick && tc_moved) { tc_pick = 0; tc_pickrel = tc_frame; return; } // (release on the button: picked; then carrying)
  if (tc_st == 2) tc_mv(x, y, 1); else if (tc_st == 3) tc_mv(x, y, 0); }
static void tch_up(void) {
  if (tc_qd) { tc_qd = 2; return; }
  if (tc_st == 1 || tc_pickrel || tc_pickmv) { tc_uppend = 1; return; } // (let go before the press (or a pick-up's release) went out: it follows)
  if (tc_st == 2) { { TCL("release"); win_post(0x202, 0, tc_pos()); } tc_after_release(); }
  else if (tc_st == 3) { tc_st = 0; if (!tc_drag()) { tc_click = 1; return; } if (game_drop_ok && !game_drop_ok(tc_cx, tc_cy)) { tc_putback(); return; } tc_click = 1; tc_vpend = 1; tc_vn = tc_count(); } }
#include "pad.h"
// once per game frame (the host's picture hand-over)
extern const char *pop_snd_name; // (a sound effect's name tags only the buffers made in its own frame - see win_media.h)
void game_poll(void) __attribute__((weak)); // (native/<game>/: once a frame, e.g. trophies that watch the game's state)
static void tch_frame(void) {
  tc_frame++; pop_snd_name = 0; if (game_poll) game_poll(); pad_frame();
  if (tc_st == 1 && tc_frame - tc_downf >= 2) { { TCL("press"); win_post(0x201, 1, tc_pos()); } tc_st = 2;
    if (tc_pick && tc_moved) tc_pickrel = tc_frame + 1; // (already dragged off a pick-up button: release on it first)
    else { if (tc_fx != tc_cx || tc_fy != tc_cy) tc_mv(tc_fx, tc_fy, 1); if (tc_uppend) tc_rel = tc_frame + 1; } }
  if (tc_pickrel && tc_frame > tc_pickrel) { tc_pickrel = 0; tc_pick = 0; { TCL("release"); win_post(0x202, 0, tc_pos()); } tc_pickmv = tc_frame + 1; }
  if (tc_pickmv && tc_frame >= tc_pickmv) { tc_pickmv = 0; tc_st = 3; tc_mv(tc_fx, tc_fy, 0); if (tc_uppend) { tc_uppend = 0; tc_st = 0; tc_click = 1; } }
  if (tc_rel && tc_frame >= tc_rel) { tc_rel = 0; { TCL("release"); win_post(0x202, 0, tc_pos()); } tc_after_release(); }
  if (tc_crel && tc_frame >= tc_crel) { tc_crel = 0; { TCL("release"); win_post(0x202, 0, tc_pos()); } if (tc_vpend) { tc_vpend = 0; tc_vf = tc_frame + 4; } }
  if (tc_pbst == 1 && tc_frame - tc_pbt >= 3) { /* (3 frames: the game updates the thing under the pointer on the frame after it moves) */ TCL("put back"); win_post(0x204, 2, tc_pos()); win_post(0x205, 0, tc_pos()); tc_pbst = 2; tc_pbt = tc_frame; tc_pbf = tc_frame + 8; }
  // (the pointer stays at the spot until the game has let go: moving it back at once onto the order's house left the order carried)
  if (tc_pbf && tc_frame >= tc_pbf) { tc_pbf = 0; TCL("after put back"); int n = game_holding ? game_holding() : 0; tc_pbst = 0;
    if (n > 0 && n >= tc_pbn && ++tc_pbtry < 4) { tc_pbt = tc_frame; tc_pbst = 3; } else tc_mv(tc_pbrx, tc_pbry, 0); }
  if (tc_pbst == 3 && tc_frame - tc_pbt >= 6) { tc_pbst = 0; tc_putback_(); }
  if (tc_vf && tc_frame >= tc_vf) { tc_vf = 0; int n = tc_count(); if (n > 0 && n <= tc_vn && tc_drag()) tc_putback(); } // (missed: back home; more than before = stacked: keep it)
  if (tc_click && !tc_crel && tc_frame - tc_mvf >= 2) { tc_click = 0; { TCL("press"); win_post(0x201, 1, tc_pos()); } tc_crel = tc_frame + 1; }
  if (tc_qd && !tc_st && !tc_click && !tc_crel && !tc_rel && !tc_pickrel && !tc_pickmv && !tc_pbst) { int up = tc_qd == 2; tc_qd = 0; tch_down(tc_qx, tc_qy); if (up) tch_up(); } }
// Controller helpers (game_targets: x, y, kind per target; Pizza Frenzy: 0 = order / free topping spot, 1 = kitchen / topping
// button, 2 = spot for another topping, 3 = a menu or dialog button; absent / 0 = no targets):
// nav_dir: the target in direction (dx, dy) from (x, y): within 60 degrees of it, nearest by distance + twice the sideways offset.
// nav_kind: the next / previous target of a kind after the one nearest to (x, y), in the game's own order (wraps).
int game_targets(int *out, int max) __attribute__((weak));
static int nav_dir(int x, int y, int dx, int dy, int *ox, int *oy) { int T[3 * 64], n = game_targets ? game_targets(T, 64) : 0, best = -1; float bc = 1e9f;
  for (int i = 0; i < n; i++) { float vx = (float)(T[3 * i] - x), vy = (float)(T[3 * i + 1] - y), along = vx * dx + vy * dy, side = vx * dy - vy * dx; if (side < 0) side = -side;
    if (along < 12 || side > along * 1.73f) continue; float c = along + 2 * side; if (c < bc) { bc = c; best = i; } }
  if (best < 0) return 0; *ox = T[3 * best]; *oy = T[3 * best + 1]; return 1; }
// nav_near: the nearest target, unless one is already within `skip` pixels of (x, y) (then 0)
static int nav_near(int x, int y, int skip, int *ox, int *oy) { int T[3 * 64], n = game_targets ? game_targets(T, 64) : 0, best = -1; float bd = 1e9f;
  for (int i = 0; i < n; i++) { float vx = (float)(T[3 * i] - x), vy = (float)(T[3 * i + 1] - y), d = vx * vx + vy * vy; if (d < bd) { bd = d; best = i; } }
  if (best < 0 || bd < (float)(skip * skip)) return 0; *ox = T[3 * best]; *oy = T[3 * best + 1]; return 1; }
static int nav_kind(int x, int y, int kind, int step, int *ox, int *oy) { int T[3 * 64], n = game_targets ? game_targets(T, 64) : 0, k[64], m = 0, cur = -1; float bd = 1e9f;
  for (int i = 0; i < n; i++) if (T[3 * i + 2] == kind) k[m++] = i; if (!m) return 0;
  for (int j = 0; j < m; j++) { float vx = (float)(T[3 * k[j]] - x), vy = (float)(T[3 * k[j] + 1] - y), d = vx * vx + vy * vy; if (d < bd) { bd = d; cur = j; } }
  int j = bd < 30 * 30 ? ((cur + step) % m + m) % m : (step > 0 ? 0 : m - 1); *ox = T[3 * k[j]]; *oy = T[3 * k[j] + 1]; return 1; }
#endif

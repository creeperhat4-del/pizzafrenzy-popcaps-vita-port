// native/pizza/trophy.c: Pizza Frenzy's trophies (2026-12-23; port/TROPHY_PLAN.md; the list with names, grades and icons is
// native/pizza/trophies.txt). The game has no achievements of its own: the set is earned from what the game already tells - the
// sound effects it plays (win_media.h game_sound_played: the effect's registered name), the values it saves (win_reg.h
// game_reg_set) and a look at its level / bonus managers once a frame (game_poll). trophy_unlock (trophy_vita.c; the PC logs
// "[trophy] N unlocked") takes each id once a session; the system answers "had it" for older ones.
#include "../common.h"
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int pz_level_playing(void); int pz_bonus_all_made(void); int pz_carried(void); u32 pz_level_id(void);

static int day_lost, day_played; // (this day: a customer gave up; a level (not a bonus round) was played)

static const struct { const char *snd; int id; int in_level; } S[] = {
  { "frenzy0", 8, 0 },             // 5 of a kind delivered in a row (frenzyN = 5 (N + 1) in a row, 442412)
  { "frenzy2", 9, 0 },             // 15
  { "frenzy5", 10, 0 },            // 30
  { "tip_couponConvert", 13, 1 },  // a coupon used (the Daily Report plays it too: only while the level is played)
  { "special_police", 14, 0 },     // an arrest
  { "tip_citizenAward", 15, 0 },   // a Citizen Award (a star over a house: its order pays $500)
  { "special_movieStar", 17, 0 },  // special customers served
  { "special_monk", 18, 0 },
  { "special_gossipChatter", 19, 0 },
  { "special_clown", 20, 0 },
  { "special_banker", 21, 0 },
};
void game_sound_played(const char *n) {
  if (!strcmp(n, "order_click2")) { int c = pz_carried(); { static int lg = -1; if (lg < 0) lg = getenv("POP_TROPHYLOG") != 0; if (lg) fprintf(stderr, "[trophy] delivery of %d\n", c); } if (c >= 2) trophy_unlock(11); if (c >= 4) trophy_unlock(12); return; } // (a delivery: the carried stack is still whole when its sound plays)
  if (!strcmp(n, "popup_hangup")) { if (pz_level_playing()) day_lost = 1; return; } // (a customer gave up)
  for (unsigned i = 0; i < sizeof S / sizeof *S; i++) if (!strcmp(n, S[i].snd)) { if (S[i].in_level && !pz_level_playing()) return; trophy_unlock(S[i].id); return; } }

// saved values: the game writes them all at each save (and at start), so progress made before catches up. Modes: 0 Speed, 1 Simon
// Says, 2 Memory. maxCity = the highest unlocked city (1 Riverdale, 2 Bora Bora, 3 Tomaha Metro, 5 Arctic Outpost, 10 Moon Base
// Alpha; 12 = day 68 finished). ToppingLevels "Cheese=3,Pepperoni=0,...": the topping book's points = the sum of (level + 1), its
// titles: Topping Topper 5, Executive Chef 30, Frenzy Fanatic 104 (26 toppings at level 3; checked in the book on the PC).
void game_reg_set(const char *name, u32 type, const u8 *d, u32 len) { if (type != 1 || !len) return; const char *v = (const char *)d; int n = atoi(v);
  if (!strncmp(name, "mode", 4) && !strcmp(name + 5, "HighestDay")) { if (n >= 2) trophy_unlock(1); if (n >= 2 && name[4] == '2') trophy_unlock(26); if (n >= 2 && name[4] == '1') trophy_unlock(27); }
  else if (!strncmp(name, "mode", 4) && !strcmp(name + 5, "LastDay")) { static int last[3] = { -9, -9, -9 }; int m = name[4] - '0'; if (m < 0 || m > 2) return;
    if (last[m] >= 1 && n == last[m] + 1 && day_played && !day_lost) trophy_unlock(22); // (a day finished: the next day is saved at the Daily Report's NEXT)
    if (n != last[m]) { day_lost = 0; day_played = 0; } last[m] = n; }
  else if (!strcmp(name, "maxCity")) { if (n >= 1) trophy_unlock(2); if (n >= 2) trophy_unlock(3); if (n >= 3) trophy_unlock(4); if (n >= 5) trophy_unlock(5); if (n >= 10) trophy_unlock(6); if (n >= 12) trophy_unlock(7); }
  else if (!strcmp(name, "ToppingLevels")) { int pts = 0; for (const char *p = strchr(v, '='); p; p = strchr(p + 1, '=')) pts += atoi(p + 1) + 1;
    if (pts >= 5) trophy_unlock(23); if (pts >= 30) trophy_unlock(24); if (pts >= 104) trophy_unlock(25); } }

// once a frame (touch.h tch_frame)
void game_poll(void) { static int f; static u32 lvl; f++;
  u32 id = pz_level_id(); if (id && id != lvl) day_lost = 0; if (id) day_played = 1; lvl = id; // (a new level: a retried day starts clean)
  if (f % 15 == 0 && pz_bonus_all_made()) trophy_unlock(16); }

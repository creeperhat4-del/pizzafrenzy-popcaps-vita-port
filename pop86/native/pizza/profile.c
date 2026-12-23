// native/pizza/profile.c: the profile name is the Vita's user name, and the player can still type their own (the user, 2026-12-23:
// "make the profile name of the game the player vita's username"; then, the box taking only 8 characters: "keep the profile maker
// and make sure that the user can input name"). SWITCH PLAYERS stays as in the game.
// - When the game asks for a name (its edit box: a new player, NEW on SWITCH PLAYERS, or a designed pizza), the Vita's keyboard
//   opens by itself: for a player with the user name in it, at most 8 characters as the game's box allows; for a pizza empty, 15.
//   OK types it into the box and presses the game's OK; Back leaves the game's box as it is (Triangle opens the keyboard again).
// - A save from before with one profile of another name (e.g. PLAYER) gets the user name when it is loaded (game_reg_loaded): the
//   profile's registry key and its high score entries. With two or more profiles nothing changes.
// The name: letters, digits, space, '-', '_', '.' of the user name (the game's fonts have no others; '\' would split the registry
// key), at most 8 characters.
#include "../common.h"
#include "host.h"
#include <stdio.h>
#include <string.h>
u32 pz_edit_box(int *len);
int reg_subkeys(const char *key, char (*o)[64], int max); int reg_key_rename(const char *from, const char *to);
int reg_str_replace(const char *key, const char *suffix, const char *from, const char *to); void reg_commit(void);
#define PZ_KEY "HKCU\\Software\\GameHouse\\Pizza Frenzy"
static int pf_name(char *o) { char u[128]; o[0] = 0; if (!host_username(u, sizeof u)) return 0; int n = 0;
  for (const char *p = u; *p && n < 8; p++) { char ch = *p; if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.' || (ch == ' ' && n)) o[n++] = ch; }
  while (n && o[n - 1] == ' ') n--; o[n] = 0; return n > 0; }
void game_reg_loaded(void) { char nm[16], users[4][64]; if (!pf_name(nm)) return; int n = reg_subkeys(PZ_KEY "\\users", users, 4); if (n != 1 || !strcmp(users[0], nm)) return;
  char a[256], b[256]; snprintf(a, sizeof a, PZ_KEY "\\users\\%s", users[0]); snprintf(b, sizeof b, PZ_KEY "\\users\\%s", nm); if (!reg_key_rename(a, b)) return;
  int hs = reg_str_replace(PZ_KEY "\\scoreboards", "player", users[0], nm); reg_commit();
  fprintf(stderr, "[profile] the profile %s is now %s (the Vita's user; %d high score entries)\n", users[0], nm, hs); }
// once a frame (input.c game_pad_targets): the keyboard for the game's name box, once each time the box opens
void profile_tick(void) { static u32 box; static int wait; int len = 0; u32 w = pz_edit_box(&len);
  if (!w) { box = 0; return; } if (w != box) { box = w; wait = 15; return; } // (let the box open first)
  if (wait > 0 && --wait == 0) { char nm[16] = ""; if (len == 8) pf_name(nm); if (len < 1 || len > 30) len = 15; // (a player's name: the user name; a pizza's: empty)
    host_text_entry(nm, len, 1, 1); fprintf(stderr, "[profile] name box (%d characters): keyboard with '%s'\n", len, nm); } }

#define _GNU_SOURCE
// native/pizza/text.c: the game's own words for the mouse and keyboard, worded for the Vita's controller (the user, 2026-12-23:
// "rename text in-game to fit the controller"; port/INPUT_PLAN.md phase 3). Nothing of the game is stored: each rule names a short
// phrase to find and its replacement, which is never longer (pop86's read hook changes bytes in place; the rest is padded with spaces
// inside the same text, or NULs for the program's own strings).
// - PizzaFrenzy.saf (read through win32.c's ReadFile): its .xml entries (screen layouts, stories) are searched once when the game
//   opens the archive; game_file_read patches the bytes as they are read. The archive checks every entry: its table of contents holds
//   per entry an MD5 whose start values are seeded with 'FFAS' (49c230: A + 11s, B + 0x47s, C + 0x25s, D + 0x61s; s = 0x53414646),
//   and the table's own such MD5 (over the table after its first 20 bytes) at table + 4. Changed entries get new sums, so the
//   whole table is served from a changed copy.
// - The program's strings (the city select's hint) are changed in guest memory once, at the same moment.
// Help pictures (res/story/help*.jpg, words painted into the picture) are not covered here (the user: ignore them).
// The same rules also take FULL SCREEN out of OPTIONS: see TR_SAF.
#include "../common.h"
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
FILE *pop_open_game(const char *rel);
typedef struct { const char *find, *put; } trule;
// archive texts: Esc skips a story or the topping upgrade screen = Circle (pad.h); right click puts orders back = Circle; Cross places toppings
static const trule TR_SAF[] = {
  { "Press 'ESC' to skip", "  Circle to skip  " }, // ("(O)" read as a zero in the game's capitals)
  { "you can right-click to put it back.", "press Circle to put it back." },
  { "click to place them on the blank pizza.", "press Cross to place them on the pizza." },
  // OPTIONS without FULL SCREEN (the user, 2026-12-23: "remove unnecessary settings in the settings to prevent bugs"): the text and
  // its check box become spaces (the code that looks for the box checks first: 466882 / 466ba5); the other three move up 20 to
  // keep the box balanced. (SWITCH PLAYERS stays: the user kept the profile maker, ~16:40.)
  { "<group x=\"30\" y=\"85\">\r\n\t\t\t<text string=\"FULL SCREEN:\" font=\"res/fonts/buttonFont.xml\" color=\"0,0,0\" x=\"-5\" y=\"8\" xAlign=\"right\" yAlign=\"middle\" />\r\n"
    "\t\t\t<checkBox\r\n\t\t\t\tname=\"fullScreenOptionCheck\"\r\n\t\t\t\taction=\"toggleFullScreen\"\r\n"
    "\t\t\t\tuncheckedImg=\"res/menuAssets/checkButtonNormal.jpg\"\r\n\t\t\t\tcheckedImg=\"res/menuAssets/checkButtonCheckedNormal.jpg\"\r\n"
    "\t\t\t\tx=\"15\"\r\n\t\t\t\ty=\"0\"\r\n\t\t\t\tpivot=\"center\"\r\n\t\t\t/>", "<group x=\"30\" y=\"65\">" },
  // HIGH SCORES without the global list (the user, 2026-12-23: "fix that global high score list though as we don't connect to those"):
  // the "See Global Scores" button and its two labels become spaces. The program never looks the button or the labels up by name
  // (only the groups globalText / personalText, which stay), so the screen always shows the personal scores.
  { "\t\t<imageButton name=\"ToggleGlobal\"\r\n\t\t\tupImg=\"res/menuAssets/button_off.jpg\"\r\n\t\t\toverImg=\"res/menuAssets/button_over.jpg\"\r\n"
    "\t\t\tactiveImg=\"res/menuAssets/button_down.jpg\"\r\n\t\t\taction=\"toggleGlobalHighScore\"\r\n\t\t\tactiveSound=\"res\\sounds\\menu_clicked.ogg\"\r\n"
    "\t\t\tx=\"-200\"\r\n\t\t\ty=\"460\"\r\n\t\t\tscaleX=\"0.65\" scaleY=\"0.65\"\r\n\t\t\tpivot=\"center\"\r\n\t\t/>", "" },
  { "<text name=\"togglePersonalText\" string=\"See Personal Scores\" font=\"res/fonts/buttonFont.xml\" x=\"-200\" y=\"460\" xAlign=\"center\" yAlign=\"middle\" color=\"0,0,0\" />", "" },
  { "<text name=\"toggleGlobalText\" string=\"See Global Scores\" font=\"res/fonts/buttonFont.xml\" x=\"-200\" y=\"460\" xAlign=\"center\" yAlign=\"middle\" color=\"0,0,0\" />", "" },
};
// the program's strings
static const trule TR_EXE[] = {
  { "Click the city where you'd like to start.", "Pick the city where you'd like to start." },
  { "Version %s", "" }, // (OPTIONS' bottom line; the port has no Windows version resource, so it read "Version no version info". The
                         //  user, 2026-12-23: "remove the version no version info": the format becomes empty and the line draws nothing.)
};
// hooks/pizza.txt 4076c7.., 408416.., 40d8cc..: the end of a game never asks to post the score to GameHouse's global list (gone; the port has no
// internet). Nothing to do: the translated code goes on at 40d8ed, the game's own path for "no prompt" (as after NO).
void H_pz_no_global(cpu_t *c) { (void)c; }
typedef struct { u32 off, n; u8 *b; } tpatch; // (bytes to serve instead of the file's at off .. off + n)
static tpatch TP[64]; static int ntp;
static void exe_patch(void) { for (unsigned r = 0; r < sizeof TR_EXE / sizeof TR_EXE[0]; r++) { size_t lf = strlen(TR_EXE[r].find), lp = strlen(TR_EXE[r].put); if (lp > lf) continue;
    for (u32 a = 0x4f0000u; a + lf < 0x540000u; a++) if (G[a] == (u8)TR_EXE[r].find[0] && !memcmp(G + a, TR_EXE[r].find, lf)) { memcpy(G + a, TR_EXE[r].put, lp); memset(G + a + lp, 0, lf - lp); fprintf(stderr, "[text] program string at %08x reworded\n", a); } } }
// MD5 with seeded start values (the archive's sums)
static u32 rol_(u32 x, int c) { return x << c | x >> (32 - c); }
static void md5s(const u8 *p, u32 n, u32 seed, u8 out[16]) { static u32 K[64]; static const u8 R[64] = {7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21};
  if (!K[0]) { static const u32 k[64] = {0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,
      0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,
      0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,
      0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391}; memcpy(K, k, sizeof K); }
  u32 h[4] = {0x67452301u + 11 * seed, 0xefcdab89u + 0x47 * seed, 0x98badcfeu + 0x25 * seed, 0x10325476u + 0x61 * seed};
  u64 bits = (u64)n * 8; u32 total = ((n + 8) / 64 + 1) * 64; u8 blk[64];
  for (u32 o = 0; o < total; o += 64) { for (u32 i = 0; i < 64; i++) { u32 k = o + i; blk[i] = k < n ? p[k] : k == n ? 0x80 : 0; } if (o + 64 == total) for (int i = 0; i < 8; i++) blk[56 + i] = (u8)(bits >> (8 * i));
    u32 X[16]; for (int i = 0; i < 16; i++) X[i] = blk[4 * i] | blk[4 * i + 1] << 8 | blk[4 * i + 2] << 16 | (u32)blk[4 * i + 3] << 24; u32 A = h[0], B = h[1], C = h[2], D = h[3];
    for (int i = 0; i < 64; i++) { u32 F; int g; if (i < 16) { F = (B & C) | (~B & D); g = i; } else if (i < 32) { F = (D & B) | (~D & C); g = (5 * i + 1) % 16; } else if (i < 48) { F = B ^ C ^ D; g = (3 * i + 5) % 16; } else { F = C ^ (B | ~D); g = (7 * i) % 16; }
      F += A + K[i] + X[g]; A = D; D = C; C = B; B += rol_(F, R[i]); }
    h[0] += A; h[1] += B; h[2] += C; h[3] += D; }
  for (int i = 0; i < 16; i++) out[i] = (u8)(h[i / 4] >> (8 * (i % 4))); }
#define SAF_SEED 0x53414646u
static u32 rd32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static void saf_scan(void) {
  FILE *f = pop_open_game("PizzaFrenzy.saf"); if (!f) return; u8 h[12]; if (fread(h, 1, 12, f) != 12 || memcmp(h, "FFAS", 4)) { fclose(f); return; }
  u32 toc = rd32(h + 8); fseek(f, 0, SEEK_END); long end = ftell(f); if (end <= (long)toc + 24) { fclose(f); return; }
  u32 tn = (u32)end - toc; u8 *t = malloc(tn); fseek(f, toc, SEEK_SET); if (!t || fread(t, 1, tn, f) != tn) { free(t); fclose(f); return; }
  { u8 sum[16]; md5s(t + 20, tn - 20, SAF_SEED, sum); if (memcmp(sum, t + 4, 16)) { fprintf(stderr, "[text] archive's sums not as expected: texts left as they are\n"); free(t); fclose(f); return; } }
  u32 o = 4 + 16, cnt = rd32(t + o); o += 4; int changed = 0;
  for (u32 i = 0; i < cnt && o + 26 <= tn && ntp < 63; i++) { u32 rec = o, off = rd32(t + o), size = rd32(t + o + 4); o += 8 + 16;
    u32 nl = t[o] | t[o + 1] << 8; o += 2; if (o + nl > tn) break; const char *nm = (const char *)t + o; o += nl;
    size_t L = strnlen(nm, nl); if (L < 4 || strcasecmp(nm + L - 4, ".xml") || size > (1u << 20)) continue;
    u8 *b = malloc(size + 1); if (!b) continue; fseek(f, off, SEEK_SET); if (fread(b, 1, size, f) != size) { free(b); continue; } b[size] = 0; int hit = 0;
    for (unsigned r = 0; r < sizeof TR_SAF / sizeof TR_SAF[0]; r++) { size_t lf = strlen(TR_SAF[r].find), lp = strlen(TR_SAF[r].put); if (lp > lf) continue;
      for (u8 *q = b; (q = (u8 *)memmem(q, size - (u32)(q - b), TR_SAF[r].find, lf)) != 0; q += lf) { memcpy(q, TR_SAF[r].put, lp); memset(q + lp, ' ', lf - lp); hit = 1;
        if (getenv("POP_TEXTLOG")) fprintf(stderr, "[text] %s +%u: rule %u\n", nm, (unsigned)(q - b), r); } }
    if (!hit) { free(b); continue; }
    md5s(b, size, SAF_SEED, t + rec + 8); TP[ntp].off = off; TP[ntp].n = size; TP[ntp].b = b; ntp++; changed++; }
  fclose(f);
  if (!changed) { free(t); return; }
  md5s(t + 20, tn - 20, SAF_SEED, t + 4); TP[ntp].off = toc; TP[ntp].n = tn; TP[ntp].b = t; ntp++; // (the table with the new sums)
  fprintf(stderr, "[text] %d archive entries reworded for the controller\n", changed); }
int game_file_patch(const char *path) { size_t l = strlen(path); if (l < 15 || strcasecmp(path + l - 15, "PizzaFrenzy.saf")) return 0;
  static int done; if (!done) { done = 1; exe_patch(); saf_scan(); } return ntp ? 1 : 0; }
void game_file_read(int id, u32 off, u8 *d, u32 n) { (void)id; for (int i = 0; i < ntp; i++) { u32 a = TP[i].off, e = a + TP[i].n; if (e <= off || a >= off + n) continue;
    u32 k0 = a < off ? off : a, k1 = e < off + n ? e : off + n; memcpy(d + (k0 - off), TP[i].b + (k0 - a), k1 - k0); } }
// the controller prompts' font (pad_api.h game_pad_font): the menu buttons' font (res/fonts/buttonfontbig: finkroma), its alpha PNG and
// glyph table copied out of the archive once (the colour picture is plain white; the host tints)
static u8 *saf_entry(const char *want, u32 *n) { FILE *f = pop_open_game("PizzaFrenzy.saf"); if (!f) return 0; u8 h[12], *t = 0, *r = 0; u32 tn = 0;
  if (fread(h, 1, 12, f) != 12 || memcmp(h, "FFAS", 4)) goto out; u32 toc = rd32(h + 8); fseek(f, 0, SEEK_END); long end = ftell(f); if (end <= (long)toc + 24) goto out;
  tn = (u32)end - toc; if (!(t = malloc(tn))) goto out; fseek(f, toc, SEEK_SET); if (fread(t, 1, tn, f) != tn) goto out;
  { u32 o = 24, cnt = rd32(t + 20); for (u32 i = 0; i < cnt && o + 26 <= tn; i++) { u32 off = rd32(t + o), size = rd32(t + o + 4); o += 24; u32 nl = t[o] | t[o + 1] << 8; o += 2; if (o + nl > tn) break;
      const char *nm = (const char *)t + o; o += nl; if (strnlen(nm, nl) != strlen(want) || strncasecmp(nm, want, strlen(want)) || size > (1u << 20)) continue;
      if ((r = malloc(size ? size : 1)) && (fseek(f, off, SEEK_SET) || fread(r, 1, size, f) != size)) { free(r); r = 0; } if (r) *n = size; break; } }
out: free(t); fclose(f); return r; }
int game_pad_font(const u8 **png, u32 *npng, const char **xml, u32 *nxml) { static u8 *p, *x; static u32 np, nx; static int tried;
  if (!tried) { tried = 1; p = saf_entry("res/fonts/_buttonfontbig.png", &np); x = saf_entry("res/fonts/buttonfontbig.xml", &nx); if (!p || !x) { free(p); free(x); p = x = 0; } }
  if (!p) return 0; *png = p; *npng = np; *xml = (const char *)x; *nxml = nx; return 1; }

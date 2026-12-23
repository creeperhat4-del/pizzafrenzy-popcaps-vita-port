// host_script.h: scripted mouse clicks and keys for tests (PC: POP_CLICKS; Vita: the file clicks.txt in the game folder, removed after the test)
// POP_CLICKS="6:250,160 9:300,200": seconds and place of mouse clicks; "m" after the time only moves there
static void script(const char *src) { static const char *p; static int init, down, dx, dy; static double up; double t = (double)host_us() / 1e6; if (!init) { init = 1; p = src; }
  if (down && t > up) { down = 0; win_post(0x202, 0, (u32)(dy << 16 | dx)); } double at; int x, y, n = 0; char mv = 0, w[64]; while (p && *p == ' ') p++; if (down || !p || !*p) return;
  n = 0; if (sscanf(p, "%lf:esc%n", &at, &n) == 1 && n) { if (t < at) return; p += n; win_post(0x100, 0x1b, 1); win_post(0x101, 0x1b, 1); return; }
  if (sscanf(p, "%lf:k%60[A-Z0-9]%n", &at, w, &n) == 2) { if (t < at) return; p += n; for (char *q = w; *q; q++) { win_post(0x100, (u32)*q, 1); win_post(0x101, (u32)*q, 1); } return; }
  // "d" presses without letting go, "u" moves there and lets go (drags: "40:d194,124 40.5:m230,300 41:u274,524")
  if (sscanf(p, "%lf:r%d,%d%n", &at, &x, &y, &n) == 3) { if (t < at) return; p += n; win_mouse(x, y); win_post(0x204, 2, (u32)(y << 16 | x)); win_post(0x205, 0, (u32)(y << 16 | x)); return; } // right click
  if (sscanf(p, "%lf:d%d,%d%n", &at, &x, &y, &n) == 3) { if (t < at) return; p += n; win_mouse(x, y); win_post(0x200, 0, (u32)(y << 16 | x)); win_post(0x201, 1, (u32)(y << 16 | x)); return; }
  if (sscanf(p, "%lf:u%d,%d%n", &at, &x, &y, &n) == 3) { if (t < at) return; p += n; win_mouse(x, y); win_post(0x200, 1, (u32)(y << 16 | x)); win_post(0x202, 0, (u32)(y << 16 | x)); return; }
  if (sscanf(p, "%lf:m%d,%d%n", &at, &x, &y, &n) == 3) mv = 1; else if (sscanf(p, "%lf:%d,%d%n", &at, &x, &y, &n) != 3) { p = 0; return; } if (t < at) return; p += n; win_mouse(x, y); win_post(0x200, 0, (u32)(y << 16 | x)); if (!mv) { win_post(0x201, 1, (u32)(y << 16 | x)); down = 1; dx = x; dy = y; up = t + 0.12; } }

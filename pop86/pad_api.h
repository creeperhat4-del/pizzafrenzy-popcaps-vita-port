// pad_api.h: what a game's native code answers for pad.h (the controller's highlight and button prompts; port/INPUT_PLAN.md phase 3)
#ifndef PAD_API_H
#define PAD_API_H
enum { PB_CROSS = 1, PB_CIRCLE = 2, PB_SQUARE = 4, PB_TRIANGLE = 8, PB_L = 16, PB_R = 32, PB_START = 64, PB_SELECT = 128,
       PB_UP = 256, PB_DOWN = 512, PB_LEFT = 1024, PB_RIGHT = 2048, PB_DPAD = 0xf00, PB_STICK = 0x1000 };
typedef struct { int x, y, w, h, kind, sub; u32 id, aux; } pad_tgt; // (sub, aux: the game's own; w, h = 0: a default size)
typedef struct { int btn; char label[24]; } pad_prompt;
enum { PA_NONE, PA_FOCUS, PA_RCLICK, PA_KEY, PA_KEYBOARD, PA_CLICK }; // game_pad_button: focus *want / right click / key *key / keyboard / focus and click *want
int game_pad_targets(pad_tgt *t, int max) __attribute__((weak));
int game_pad_follow(const pad_tgt *cur, const pad_tgt *t, int n, pad_tgt *want) __attribute__((weak));
int game_pad_button(int btn, const pad_tgt *cur, const pad_tgt *t, int n, pad_tgt *want, u32 *key) __attribute__((weak));
int game_pad_prompts(const pad_tgt *cur, const pad_tgt *t, int n, pad_prompt *p, int max, char *item, int item_n) __attribute__((weak));
void game_pad_pressed(const pad_tgt *cur) __attribute__((weak)); // (Cross went down on this target)
// free pointer (gameplay, the user 2026-12-23: "no skill when it chooses the right spot"): no highlight, no jumps; the stick steers the
// pointer, the d-pad nudges it, Cross clicks. The targets still name what is under the pointer (cur of game_pad_button / _prompts).
int game_pad_free(void) __attribute__((weak));
// the prompts' font: the game's own bitmap font (PopCap fontboy: an 8-bit grey PNG of alpha and its .xml of glyph widths), copied
// out of the game's files at run time (nothing of the game is stored). 0 = the system font.
int game_pad_font(const u8 **png, u32 *npng, const char **xml, u32 *nxml) __attribute__((weak));
#endif

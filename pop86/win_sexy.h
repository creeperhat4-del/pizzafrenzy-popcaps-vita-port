// Windows functions the SexyAppFramework games (Zuma, Insaniquarium, Peggle) also call. GDI is only pretended: these games draw their own text
// with image fonts; the system fonts they ask for get fixed sizes. No network (Winsock says it is not ready), no COM objects.
static u32 w2a(u32 w) { if (!w) return 0; u32 n = 0; while (M16(w + 2 * n)) n++; u32 a = galloc(n + 1); for (u32 i = 0; i < n; i++) { u16 ch = M16(w + 2 * i); M8(a + i) = (u8)(ch < 128 ? ch : '?'); } M8(a + n) = 0; return a; }
static u32 dirpath(u32 a, char *p, size_t n) { char r[512]; relpath(STR(a), r, sizeof r); snprintf(p, n, "%s/%s", g_save, r); return 1; }
W(AdjustWindowRectEx) { RET(1, 4); } W(BeginPaint) { memset(G + ARG(1), 0, 64); M32(ARG(1)) = 0x300; RET(0x300, 2); } W(EndPaint) { RET(1, 2); }
W(ChangeDisplaySettingsA) { RET(0, 2); } W(CoInitialize) { RET(0, 1); } W(CoCreateInstance) { if (ARG(4)) M32(ARG(4)) = 0; RET(0x80040154u, 5); }
W(CreateCaret) { RET(1, 4); } W(DestroyCaret) { RET(1, 0); } W(HideCaret) { RET(1, 1); } W(ShowCaret) { RET(1, 1); } W(SetCaretPos) { RET(1, 2); }
 W(CreateCursor) { RET(0x400, 7); } W(DestroyCursor) { RET(1, 1); }
// a DIB section is plain memory the game may draw into itself (GDI text drawn into it stays empty)
W(CreateDIBSection) { u32 b = ARG(1); s32 w = (s32)M32(b + 4), h = (s32)M32(b + 8); u32 bpp = M16(b + 14); if (h < 0) h = -h; u32 n = (u32)(((w * (s32)bpp + 31) / 32) * 4 * h); u32 p = galloc(n ? n : 4); memset(G + p, 0, n); if (ARG(3)) M32(ARG(3)) = p; RET(0x800000 | (p >> 4), 6); }
W(CreateDirectoryA) { char p[1024]; dirpath(ARG(0), p, sizeof p); RET(mkdir(p, 0755) == 0 || errno == EEXIST, 2); } W(RemoveDirectoryA) { char p[1024]; dirpath(ARG(0), p, sizeof p); RET(rmdir(p) == 0, 1); }
W(DeleteFileA) { char p[1024]; dirpath(ARG(0), p, sizeof p); if (g_trace) lg("[file] delete %s\n", STR(ARG(0))); RET(remove(p) == 0, 1); }
W(FindNextFileA) { hnd *h = hd(ARG(0)); if (h && h->d && nextf(h, ARG(1))) RET(1, 2); err_ = 18; RET(0, 2); }
W(GetFileSize) { hnd *h = hd(ARG(0)); if (ARG(1)) M32(ARG(1)) = 0; if (!h || !h->f) RET(~0u, 2); long o = ftell(h->f); fseek(h->f, 0, SEEK_END); long n = ftell(h->f); fseek(h->f, o, SEEK_SET); RET((u32)n, 2); }
W(GetFileTime) { for (int k = 1; k < 4; k++) if (ARG(k)) { M32(ARG(k)) = 0xd53e8000u; M32(ARG(k) + 4) = 0x01c9b000u; } RET(1, 4); }
// file mappings: the whole file (or the asked part) read into guest memory; written views are not written back (the games only read)
static struct { u32 h, addr; } MV[64]; static struct { char name[96]; u32 mem, size; } AM[16]; // views; mappings of no file (shared memory, here only within the game)
W(CreateFileMappingA) { if (ARG(0) == ~0u) { const char *n = ARG(5) ? STR(ARG(5)) : ""; for (int i = 0; i < 16; i++) if (AM[i].mem && *n && !strcmp(AM[i].name, n)) { err_ = 183; RET(0xC00 + 4 * (u32)i, 6); }
    for (int i = 0; i < 16; i++) if (!AM[i].mem) { AM[i].size = ARG(4); AM[i].mem = galloc(AM[i].size + 1); memset(G + AM[i].mem, 0, AM[i].size); snprintf(AM[i].name, 96, "%s", n); err_ = 0; RET(0xC00 + 4 * (u32)i, 6); } RET(0, 6); }
  hnd *h = hd(ARG(0)); if (!h || !h->f) { err_ = 6; RET(0, 6); } err_ = 0; RET(ARG(0) | 0x40000000u, 6); }
W(MapViewOfFile) { if (ARG(0) >= 0xC00 && ARG(0) < 0xC40) { u32 i = (ARG(0) - 0xC00) / 4; RET(AM[i].mem ? AM[i].mem + ARG(3) : 0, 5); }
  hnd *h = hd(ARG(0) & ~0x40000000u); if (!h || !h->f) RET(0, 5); long o = ftell(h->f); fseek(h->f, 0, SEEK_END); u32 sz = (u32)ftell(h->f), off = ARG(3), n = ARG(4) ? ARG(4) : sz - off; u32 p = galloc(n + 1);
  fseek(h->f, (long)off, SEEK_SET); u32 got = (u32)fread(G + p, 1, n, h->f); fseek(h->f, o, SEEK_SET); if (got < n) memset(G + p + got, 0, n - got); for (int i = 0; i < 64; i++) if (!MV[i].addr) { MV[i].addr = p; break; } if (g_trace) lg("[map] %u bytes at %x\n", n, p); RET(p, 5); }
W(UnmapViewOfFile) { for (int i = 0; i < 64; i++) if (MV[i].addr && MV[i].addr == ARG(0)) { gfree(MV[i].addr); MV[i].addr = 0; RET(1, 1); } RET(0, 1); }
W(CreateFileW) { u32 a = w2a(ARG(0)), o = ARG(0); M32(c->esp + 4) = a; I_CreateFileA(c); gfree(a); (void)o; }
W(CreateWindowExW) { u32 cl = w2a(ARG(1)), t = w2a(ARG(2)); M32(c->esp + 8) = cl; M32(c->esp + 12) = t; I_CreateWindowExA(c); }
W(DefWindowProcW) { I_DefWindowProcA(c); }
W(CreateFontIndirectA) { RET(0x500, 1); } W(CreateSolidBrush) { RET(0x600, 1); } W(GetStockObject) { RET(0x700 + ARG(0), 1); } 
W(DialogBoxIndirectParamA) { lg("DialogBox (indirect)\n"); RET(1, 5); } W(DrawTextA) { RET(16, 5); } W(DrawTextExA) { RET(16, 6); } W(FillRect) { RET(1, 3); } W(IntersectClipRect) { RET(2, 5); }
W(TextOutA) { RET(1, 5); } W(SetBkMode) { RET(1, 2); } W(SetTextColor) { RET(0, 2); } W(GetSysColor) { RET(0xc0c0c0, 1); } W(GetSysColorBrush) { RET(0x600, 1); }
W(GetTextExtentPoint32A) { M32(ARG(3)) = 8 * ARG(2); M32(ARG(3) + 4) = 16; RET(1, 4); }
W(GetTextMetricsA) { u32 t = ARG(1); memset(G + t, 0, 56); M32(t) = 16; M32(t + 4) = 13; M32(t + 8) = 3; M32(t + 20) = 8; M32(t + 24) = 16; M32(t + 28) = 400; RET(1, 2); }
W(GetDeviceCaps) { u32 i = ARG(1); RET(i == 12 ? 32 : i == 14 ? 1 : i == 8 ? WW : i == 10 ? HH : i == 88 || i == 90 ? 96 : i == 116 ? 60 : 0, 2); }
W(EmptyClipboard) { RET(1, 0); } W(SetClipboardData) { RET(ARG(1), 2); } W(EnumSystemLocalesA) { static u32 s; if (!s) { s = galloc(16); strcpy(STR(s), "00000409"); } u32 cb = ARG(0); guest(c, cb, 1, s); RET(1, 2); } /* one locale: English (US) */ W(IsValidCodePage) { RET(1, 1); } W(IsValidLocale) { RET(1, 2); }
W(GetLocaleInfoW) { RET(0, 4); } W(GetUserDefaultLCID) { RET(0x409, 0); } W(EnumWindows) { RET(1, 2); }
W(GetActiveWindow) { RET(HWND_, 0); } W(GetFocus) { RET(HWND_, 0); } W(IsWindow) { u32 h = ARG(0); RET(h == HWND_ || (h >= 0x240 && h < 0x260 && TW[(h - 0x240) / 4]), 1); } W(WindowFromPoint) { RET(HWND_, 2); }
static u32 putstr(u32 buf, u32 n, const char *s) { u32 l = (u32)strlen(s); if (!buf || n <= l) return l + 1; memcpy(G + buf, s, l + 1); return l; }
W(GetCurrentDirectoryA) { char s[320]; snprintf(s, sizeof s, "C:\\game%s%s", *cwd_ ? "\\" : "", cwd_); for (char *q = s; *q; q++) if (*q == '/') *q = '\\'; RET(putstr(ARG(1), ARG(0), s), 2); }
W(GetFullPathNameA) { const char *w = STR(ARG(0)); char s[600]; if (w[0] && w[1] == ':') snprintf(s, sizeof s, "%s", w); else snprintf(s, sizeof s, "C:\\game\\%s%s%s", cwd_, *cwd_ ? "\\" : "", w); for (char *q = s; *q; q++) if (*q == '/') *q = '\\';
  u32 l = putstr(ARG(2), ARG(1), s); if (ARG(3) && ARG(2) && l < ARG(1)) { char *b = strrchr(STR(ARG(2)), '\\'); M32(ARG(3)) = b ? ARG(2) + (u32)(b + 1 - STR(ARG(2))) : ARG(2); } RET(l, 4); }
W(GetDriveTypeA) { RET(3, 1); } W(GetSystemDirectoryA) { RET(putstr(ARG(0), ARG(1), "C:\\WINDOWS\\system32"), 2); } W(GetWindowsDirectoryA) { RET(putstr(ARG(0), ARG(1), "C:\\WINDOWS"), 2); }
W(GetLocalTime) { time_t t = (time_t)host_wall(); struct tm *m = localtime(&t); u16 v[8] = {(u16)(m->tm_year + 1900), (u16)(m->tm_mon + 1), (u16)m->tm_wday, (u16)m->tm_mday, (u16)m->tm_hour, (u16)m->tm_min, (u16)m->tm_sec, 0}; memcpy(G + ARG(0), v, 16); RET(0, 1); }
W(GetThreadPriority) { RET(0, 1); } W(PostThreadMessageA) { RET(1, 4); } W(PlaySoundA) { RET(1, 3); }
W(GetWindowInfo) { u32 p = ARG(1); memset(G + p, 0, 60); M32(p) = 60; rect(p + 4, 0, 0, WW, HH); rect(p + 20, 0, 0, WW, HH); RET(1, 2); }
W(GetWindowPlacement) { u32 p = ARG(1); memset(G + p, 0, 44); M32(p) = 44; M32(p + 8) = 1; rect(p + 28, 0, 0, WW, HH); RET(1, 2); }
static char wtitle[128]; W(GetWindowTextA) { RET(putstr(ARG(1), ARG(2), wtitle) , 3); } W(SetWindowTextA) { snprintf(wtitle, sizeof wtitle, "%s", ARG(1) ? STR(ARG(1)) : ""); RET(1, 2); }
W(GlobalAlloc) { u32 p = galloc(ARG(1) ? ARG(1) : 1); if (ARG(0) & 0x40) memset(G + p, 0, ARG(1)); RET(p, 2); } W(GlobalFree) { if (ARG(0)) gfree(ARG(0)); RET(0, 1); }
W(MessageBoxW) { u32 t = w2a(ARG(1)), k = w2a(ARG(2)); lg("MessageBox: %s / %s\n", t ? STR(t) : "", k ? STR(k) : ""); if (t) gfree(t); if (k) gfree(k); RET((ARG(3) & 15) >= 3 ? 6 : 1, 4); }
W(OffsetRect) { u32 p = ARG(0); M32(p) += ARG(1); M32(p + 8) += ARG(1); M32(p + 4) += ARG(2); M32(p + 12) += ARG(2); RET(1, 3); }
W(OLEAUT32_ord2) { u32 w = ARG(0), n = 0; if (!w) RET(0, 1); while (M16(w + 2 * n)) n++; u32 p = galloc(2 * n + 6); M32(p) = 2 * n; memcpy(G + p + 4, G + w, 2 * n + 2); RET(p + 4, 1); } // SysAllocString
W(OLEAUT32_ord6) { if (ARG(0)) gfree(ARG(0) - 4); RET(0, 1); } W(OLEAUT32_ord9) { memset(G + ARG(0), 0, 16); RET(0, 1); } // SysFreeString, VariantClear
W(SystemParametersInfoA) { u32 a = ARG(0), p = ARG(2); if (p) { if (a == 0x30) rect(p, 0, 0, WW, HH); else M32(p) = 0; } RET(1, 4); }
// Winsock: not ready, so the games play offline
W(WSOCK32_ord115) { RET(10091, 2); } W(WSOCK32_ord116) { RET(0, 0); } W(WSOCK32_ord111) { RET(10091, 0); } W(WSOCK32_ord23) { RET(~0u, 3); } W(WSOCK32_ord3) { RET(0, 1); }
W(WSOCK32_ord4) { RET(~0u, 3); } W(WSOCK32_ord9) { u32 v = ARG(0) & 0xffff; RET((v >> 8 | v << 8) & 0xffff, 1); } W(WSOCK32_ord10) { RET(~0u, 1); } W(WSOCK32_ord12) { RET(~0u, 3); }
W(WSOCK32_ord16) { RET(~0u, 4); } W(WSOCK32_ord18) { RET(~0u, 5); } W(WSOCK32_ord19) { RET(~0u, 4); } W(WSOCK32_ord52) { RET(0, 1); } W(WSOCK32_ord151) { RET(0, 2); }
W(GetLastInputInfo) { M32(ARG(0) + 4) = (u32)(host_us() / 1000 + 100000); RET(1, 1); }
void I_DSOUND_ord1(cpu_t *c);
// functions the games look up with GetProcAddress: first their own imports, then these
static const pop_imp EXTRA[] = { {"GetFileVersionInfoSizeA", I_GetFileVersionInfoSizeA}, {"GetFileVersionInfoA", I_GetFileVersionInfoA}, {"VerQueryValueA", I_VerQueryValueA},
  {"DirectSoundCreate", I_DSOUND_ord1}, {"GetLastInputInfo", I_GetLastInputInfo} };
static u32 proc_addr(const char *s) { for (u32 k = 0; k < pop_nimports; k++) if (!strcmp(pop_imports[k].name, s)) return 0xF0000000u + 4 * k;
  for (u32 k = 0; k < sizeof EXTRA / sizeof *EXTRA; k++) if (!strcmp(EXTRA[k].name, s)) return 0xF3000000u + 4 * k; return 0; }
static void extra_call(cpu_t *c, u32 k) { if (k < sizeof EXTRA / sizeof *EXTRA) EXTRA[k].fn(c); else { lg("STOP: extra function %u\n", k); pop_end("bad call"); } }
// ---- Insaniquarium
W(CompareFileTime) { u64 a = (u64)M32(ARG(0) + 4) << 32 | M32(ARG(0)), b = (u64)M32(ARG(1) + 4) << 32 | M32(ARG(1)); RET(a < b ? ~0u : a > b, 2); }
W(SetFileTime) { RET(1, 4); } W(InvalidateRect) { RET(1, 3); }
W(CopyFileA) { char p[1024]; dirpath(ARG(1), p, sizeof p); if (ARG(2)) { FILE *t = fopen(p, "rb"); if (t) { fclose(t); err_ = 80; RET(0, 3); } } FILE *i = openw(STR(ARG(0)), 0, 0); if (!i) { err_ = 2; RET(0, 3); }
  FILE *o = fopen(p, "wb"); if (!o) { fclose(i); err_ = 5; RET(0, 3); } char b[16384]; size_t n; while ((n = fread(b, 1, sizeof b, i)) > 0) fwrite(b, 1, n, o); fclose(i); fclose(o); if (g_trace) lg("[file] copy %s -> %s\n", STR(ARG(0)), p); RET(1, 3); }
W(MoveFileExA) { char a[1024], b[1024]; dirpath(ARG(0), a, sizeof a); if (!ARG(1)) RET(remove(a) == 0, 3); dirpath(ARG(1), b, sizeof b); if (ARG(2) & 1) remove(b); if (g_trace) lg("[file] move %s -> %s\n", a, b); if (rename(a, b)) { err_ = 2; RET(0, 3); } RET(1, 3); }
W(OpenFileMappingA) { const char *n = ARG(2) ? STR(ARG(2)) : ""; for (int i = 0; i < 16; i++) if (AM[i].mem && *n && !strcmp(AM[i].name, n)) RET(0xC00 + 4 * (u32)i, 3); err_ = 2; RET(0, 3); }
W(GetShortPathNameA) { const char *s = STR(ARG(0)); u32 l = (u32)strlen(s); if (ARG(1) && ARG(2) > l) memmove(G + ARG(1), s, l + 1); RET(ARG(2) > l ? l : l + 1, 3); }
W(GetUserNameA) { const char *u = "Player"; u32 l = (u32)strlen(u) + 1; if (M32(ARG(1)) < l) { M32(ARG(1)) = l; err_ = 122; RET(0, 2); } memcpy(G + ARG(0), u, l); M32(ARG(1)) = l; RET(1, 2); }
W(InterlockedCompareExchange) { u32 v = M32(ARG(0)); if (v == ARG(2)) M32(ARG(0)) = ARG(1); RET(v, 3); }
W(GetPrivateProfileStringA) { const char *d = ARG(2) ? STR(ARG(2)) : ""; u32 n = ARG(4); if (!n) RET(0, 6); u32 l = (u32)strlen(d); if (l > n - 1) l = n - 1; memmove(G + ARG(3), d, l); M8(ARG(3) + l) = 0; RET(l, 6); }
W(WritePrivateProfileStringA) { RET(1, 4); }
// ---- Peggle (Deluxe, Nights, WoW)
W(GetKeyState) { u32 k = ARG(0); int d = (k == 1 && mb_l) || (k == 2 && mb_r); RET(d ? 0xff80 : 0, 1); }
W(GetOpenFileNameA) { RET(0, 1); } W(GetSaveFileNameA) { RET(0, 1); } W(ShellExecuteExA) { err_ = 2; RET(0, 1); }
W(MoveFileA) { char a[1024], b[1024]; dirpath(ARG(0), a, sizeof a); dirpath(ARG(1), b, sizeof b); if (g_trace) lg("[file] move %s -> %s\n", a, b); if (rename(a, b)) { err_ = 2; RET(0, 2); } RET(1, 2); }
W(SetFileAttributesA) { RET(1, 2); } W(SetActiveWindow) { RET(ARG(0), 1); }
W(OleInitialize) { RET(0, 1); } W(OleUninitialize) { RET(0, 0); } W(RegisterDragDrop) { RET(0, 2); } W(RevokeDragDrop) { RET(0, 1); } W(ReleaseStgMedium) { RET(0, 1); }
// Chuzzle (Raptisoft engine): a few window, GDI and file functions, and Windows Sockets (no network: every call fails)
W(RegisterClassExA) { RET(reg_class(M32(ARG(0) + 8), M32(ARG(0) + 40)), 1); }
W(GetCapture) { RET(0, 0); } W(GetDlgCtrlID) { RET(0, 1); } W(EnableWindow) { RET(0, 2); } W(FindWindowA) { RET(0, 2); } W(MessageBeep) { RET(1, 1); }
W(SetConsoleCtrlHandler) { RET(1, 2); } W(FatalAppExitA) { lg("FatalAppExit: %s\n", ARG(1) ? STR(ARG(1)) : ""); pop_end("FatalAppExit"); }
W(GetFileAttributesA) { char r[512], p[1024]; struct stat st; relpath(STR(ARG(0)), r, sizeof r);
  if ((find_ci(g_save, r, p, sizeof p) || find_ci(g_dir, r, p, sizeof p)) && !stat(p, &st)) RET(S_ISDIR(st.st_mode) ? 0x10 : 0x80, 1); err_ = 2; RET(~0u, 1); }
W(RegCreateKeyA) { char p[512]; if (!reg_path(ARG(0), ARG(1), p, sizeof p)) RET(6, 3); if (strchr(p, '\\')) rk_add(p); u32 h = rh_new(p); if (!h) RET(8, 3); M32(ARG(2)) = h; RET(0, 3); }
 W(SetBkColor) { RET(0, 2); }

W(WS2_32_ord115) { RET(10091, 2); } W(WS2_32_ord116) { RET(0, 0); } W(WS2_32_ord111) { RET(10091, 0); } // WSAStartup fails (system not ready), WSACleanup, WSAGetLastError
W(WS2_32_ord23) { RET(~0u, 3); } W(WS2_32_ord3) { RET(~0u, 1); } W(WS2_32_ord4) { RET(~0u, 3); } W(WS2_32_ord16) { RET(~0u, 4); } W(WS2_32_ord19) { RET(~0u, 4); } // socket, closesocket, connect, recv, send
W(WS2_32_ord10) { RET(~0u, 3); } W(WS2_32_ord11) { RET(~0u, 1); } W(WS2_32_ord12) { RET(0, 1); } W(WS2_32_ord9) { u32 v = ARG(0) & 0xffff; RET((v >> 8 | v << 8) & 0xffff, 1); } // ioctlsocket, inet_addr, inet_ntoa, htons
W(WS2_32_ord103) { RET(0, 5); } W(WS2_32_ord108) { RET(~0u, 1); } // WSAAsyncGetHostByName, WSACancelAsyncRequest

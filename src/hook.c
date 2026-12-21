/*
 * AmericasM 简体中文覆盖层
 *
 * 在 AmericasM.exe 进程内挂接：
 *   - dwrite!DWriteCreateFactory -> IDWriteFactory::CreateTextLayout（主界面）
 *   - user32!DrawTextW / DrawTextExW（安装向导、启动/更新进度窗）
 *
 * 翻译表 zh-CN.tsv 与 DLL 放在同一目录。英文原文原样保留在表外；
 * 未命中的文本会原样交给系统，并记录到 zh-missing.log 方便继续补齐。
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CP_UTF8
#define CP_UTF8 65001
#endif
int WINAPI WideCharToMultiByte(UINT, DWORD, const WCHAR *, int, char *, int, const char *, int *);
int WINAPI MultiByteToWideChar(UINT, DWORD, const char *, int, WCHAR *, int);

typedef unsigned int UINT32;
typedef long HRESULT;
typedef float FLOAT;

typedef struct { const WCHAR *text; const WCHAR *dst; int wildcard; } Entry;
static Entry *g_entries = NULL;
static int g_entry_count = 0;
static int g_entry_cap = 0;

static HMODULE g_self = NULL;
static WCHAR g_dir[MAX_PATH];
static WCHAR g_tsv[MAX_PATH];
static WCHAR g_log[MAX_PATH];
static HANDLE g_log_file = INVALID_HANDLE_VALUE;
static CRITICAL_SECTION g_lock;
static int g_lock_init = 0;
static int g_debug = 0;
static void debug_note(const WCHAR *msg);

/* ---- 日志去重（简单开放寻址表） ---- */
#define SEEN_SIZE 8192
static DWORD *g_seen_hash = NULL;
static int g_seen_count = 0;

static DWORD fnv1a(const WCHAR *s, int n) {
    DWORD h = 2166136261u;
    for (int i = 0; i < n; i++) {
        h ^= (DWORD)(unsigned short)s[i];
        h *= 16777619u;
    }
    return h ? h : 1;
}

static int seen_before(const WCHAR *s, int n) {
    if (!g_seen_hash) return 0;
    DWORD h = fnv1a(s, n);
    int idx = (int)(h & (SEEN_SIZE - 1));
    for (int k = 0; k < 64; k++) {
        int at = (idx + k) & (SEEN_SIZE - 1);
        if (g_seen_hash[at] == 0) {
            if (g_seen_count >= SEEN_SIZE - 1) return 1;
            g_seen_hash[at] = h;
            g_seen_count++;
            return 0;
        }
        if (g_seen_hash[at] == h) return 1;
    }
    return 1;
}

static void log_line(const char *tag, const WCHAR *s, int n) {
    if (g_log_file == INVALID_HANDLE_VALUE || n <= 0) return;
    if (n > 4000) n = 4000;
    EnterCriticalSection(&g_lock);
    if (!seen_before(s, n)) {
        char buf[16384];
        int used = 0;
        used += snprintf(buf + used, sizeof(buf) - used, "%s\t", tag);
        int wlen = WideCharToMultiByte(CP_UTF8, 0, s, n, buf + used, sizeof(buf) - used - 3, NULL, NULL);
        if (wlen < 0) wlen = 0;
        used += wlen;
        for (int i = used - wlen; i < used; i++) {
            if (buf[i] == '\n') buf[i] = ' ';
            else if (buf[i] == '\r') buf[i] = ' ';
            else if (buf[i] == '\t') buf[i] = ' ';
        }
        buf[used++] = '\r';
        buf[used++] = '\n';
        DWORD written = 0;
        WriteFile(g_log_file, buf, (DWORD)used, &written, NULL);
        FlushFileBuffers(g_log_file);
    }
    LeaveCriticalSection(&g_lock);
}

/* ---- 从 UTF-8 读取翻译表 ---- */
static WCHAR *dup_wide(const WCHAR *s, int n) {
    WCHAR *p = (WCHAR *)HeapAlloc(GetProcessHeap(), 0, (size_t)(n + 1) * sizeof(WCHAR));
    if (!p) return NULL;
    memcpy(p, s, (size_t)n * sizeof(WCHAR));
    p[n] = 0;
    return p;
}

static void add_entry(const WCHAR *a, int alen, const WCHAR *b, int blen) {
    if (alen <= 0) return;
    if (g_entry_count >= g_entry_cap) {
        int ncap = g_entry_cap ? g_entry_cap * 2 : 256;
        Entry *ne = (Entry *)HeapAlloc(GetProcessHeap(), 0, (size_t)ncap * sizeof(Entry));
        if (!ne) return;
        if (g_entries) {
            memcpy(ne, g_entries, (size_t)g_entry_count * sizeof(Entry));
            HeapFree(GetProcessHeap(), 0, g_entries);
        }
        g_entries = ne;
        g_entry_cap = ncap;
    }
    Entry *e = &g_entries[g_entry_count];
    e->text = dup_wide(a, alen);
    e->dst = dup_wide(b, blen);
    if (!e->text || !e->dst) return;
    e->wildcard = 0;
    for (int i = 0; i < alen; i++) if (a[i] == L'*') { e->wildcard = 1; break; }
    g_entry_count++;
}

static void load_tsv(const WCHAR *path) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) { debug_note(L"tsv open failed"); return; }
    DWORD size = GetFileSize(h, NULL);
    if (size == INVALID_FILE_SIZE || size == 0 || size > 8 * 1024 * 1024) { debug_note(L"tsv size invalid"); CloseHandle(h); return; }
    char *raw = (char *)HeapAlloc(GetProcessHeap(), 0, (size_t)size + 1);
    if (!raw) { debug_note(L"tsv alloc failed"); CloseHandle(h); return; }
    DWORD rd = 0;
    int lines = 0, tried = 0;
    ReadFile(h, raw, size, &rd, NULL);
    CloseHandle(h);
    raw[rd] = 0;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, raw, (int)rd, NULL, 0);
    WCHAR *wide = (WCHAR *)HeapAlloc(GetProcessHeap(), 0, (size_t)(wlen + 1) * sizeof(WCHAR));
    if (wide) {
        MultiByteToWideChar(CP_UTF8, 0, raw, (int)rd, wide, wlen);
        wide[wlen] = 0;
        int line_start = 0;
        for (int i = 0; i <= wlen; i++) {
            if (i == wlen || wide[i] == L'\n' || wide[i] == L'\r') {
                if (i > line_start) lines++;
                int end = i;
                while (end > line_start && (wide[end - 1] == L'\r' || wide[end - 1] == L'\n')) end--;
                int start = line_start;
                if (start == 0 && end > 0 && wide[0] == 0xFEFF) start = 1;
                int tab = -1;
                for (int j = start; j < end; j++) if (wide[j] == L'\t') { tab = j; break; }
                if (tab > start && tab + 1 <= end) {
                    int alen = tab - start;
                    int blen = end - (tab + 1);
                    if (!(alen >= 1 && wide[start] == L'#')) { tried++; add_entry(wide + start, alen, wide + tab + 1, blen); }
                } else if (tab < 0 && end > start && wide[start] != L'#') {
                    /* 只有英文没有译文：忽略 */
                }
                line_start = i + 1;
                if (i < wlen && wide[i] == L'\r' && i + 1 < wlen && wide[i + 1] == L'\n') i++;
                line_start = i + 1;
            }
        }
        HeapFree(GetProcessHeap(), 0, wide);
    }
    {
        WCHAR diag[192];
        _snwprintf(diag, 192, L"tsv bytes=%lu wide=%d lines=%d tried=%d entries=%d cap=%d ptr=%p", (unsigned long)size, wlen, lines, tried, g_entry_count, g_entry_cap, g_entries);
        debug_note(diag);
    }
    HeapFree(GetProcessHeap(), 0, raw);
}

static int ci_eq(const WCHAR *a, const WCHAR *b, int n) {
    for (int i = 0; i < n; i++) {
        WCHAR x = a[i], y = b[i];
        if (x >= L'A' && x <= L'Z') x += 32;
        if (y >= L'A' && y <= L'Z') y += 32;
        if (x != y) return 0;
    }
    return 1;
}

/* 通配符匹配：源文中 * 匹配任意片段，最多 6 个捕获。 */
static int match_wild(const WCHAR *pat, int pat_len, const WCHAR *src, int src_len, int cap_s[6], int cap_l[6]) {
    const WCHAR *seg[8];
    int seglen[8];
    int nseg = 0;
    int st = 0;
    for (int i = 0; i <= pat_len; i++) {
        if (i == pat_len || pat[i] == L'*') {
            if (nseg < 8) { seg[nseg] = pat + st; seglen[nseg] = i - st; nseg++; }
            st = i + 1;
            if (nseg == 8) break;
        }
    }
    int ncap = nseg - 1;
    if (ncap < 0) ncap = 0;
    if (ncap > 6) return 0;
    int pos = 0;
    if (seglen[0] > 0) {
        if (src_len < seglen[0] || memcmp(src, seg[0], (size_t)seglen[0] * sizeof(WCHAR)) != 0) return 0;
        pos = seglen[0];
    }
    for (int k = 1; k < nseg; k++) {
        int last = (k == nseg - 1);
        int sl = seglen[k];
        if (sl == 0) {
            if (last) {
                if (k - 1 < 6) { cap_s[k - 1] = pos; cap_l[k - 1] = src_len - pos; }
                return 1;
            }
            if (k - 1 < 6) { cap_s[k - 1] = pos; cap_l[k - 1] = 0; }
            continue;
        }
        if (last) {
            if (src_len - pos < sl) return 0;
            if (memcmp(src + src_len - sl, seg[k], (size_t)sl * sizeof(WCHAR)) != 0) return 0;
            if (k - 1 < 6) { cap_s[k - 1] = pos; cap_l[k - 1] = src_len - sl - pos; }
            return 1;
        }
        int found = -1;
        for (int j = pos; j + sl <= src_len; j++) {
            if (memcmp(src + j, seg[k], (size_t)sl * sizeof(WCHAR)) == 0) { found = j; break; }
        }
        if (found < 0) return 0;
        if (k - 1 < 6) { cap_s[k - 1] = pos; cap_l[k - 1] = found - pos; }
        pos = found + sl;
    }
    return 1;
}

static int build_translation(const WCHAR *tpl, int tn, int cap_s[6], int cap_l[6],
                             const WCHAR *src, WCHAR *out, int out_cap) {
    int o = 0;
    for (int i = 0; i < tn; i++) {
        if (tpl[i] == L'{' && i + 2 < tn && tpl[i + 1] >= L'1' && tpl[i + 1] <= L'6' && tpl[i + 2] == L'}') {
            int k = tpl[i + 1] - L'1';
            i += 2;
            if (k >= 0 && k < 6 && cap_l[k] >= 0) {
                if (o + cap_l[k] >= out_cap) return 0;
                memcpy(out + o, src + cap_s[k], (size_t)cap_l[k] * sizeof(WCHAR));
                o += cap_l[k];
            }
        } else {
            if (o + 1 >= out_cap) return 0;
            out[o++] = tpl[i];
        }
    }
    out[o] = 0;
    return o;
}

/* 成功返回 1，并把译文写入 out（以 0 结尾）。 */
static int translate_text(const WCHAR *src, int src_len, WCHAR *out, int out_cap) {
    if (src_len <= 0) return 0;
    int a = 0, b = src_len;
    while (a < b && (src[a] == L' ' || src[a] == L'\t' || src[a] == L'\r' || src[a] == L'\n')) a++;
    while (b > a && (src[b - 1] == L' ' || src[b - 1] == L'\t' || src[b - 1] == L'\r' || src[b - 1] == L'\n')) b--;
    if (a >= b) return 0;
    /* 先精确匹配。 */
    for (int i = 0; i < g_entry_count; i++) {
        Entry *e = &g_entries[i];
        if (e->wildcard) continue;
        int el = (int)wcslen(e->text);
        if (el == b - a && memcmp(e->text, src + a, (size_t)el * sizeof(WCHAR)) == 0) {
            int dl = (int)wcslen(e->dst);
            if (dl >= out_cap) dl = out_cap - 1;
            memcpy(out, e->dst, (size_t)dl * sizeof(WCHAR));
            out[dl] = 0;
            return 1;
        }
    }
    /* 再通配符匹配。优先更长模式（段数多/原文更长）。 */
    int best = -1, best_len = -1;
    int best_cs[6], best_cl[6];
    for (int i = 0; i < g_entry_count; i++) {
        Entry *e = &g_entries[i];
        if (!e->wildcard) continue;
        int el = (int)wcslen(e->text);
        int cs[6] = {0}, cl[6] = {-1, -1, -1, -1, -1, -1};
        if (match_wild(e->text, el, src + a, b - a, cs, cl)) {
            if (el > best_len) {
                best = i;
                best_len = el;
                memcpy(best_cs, cs, sizeof(cs));
                memcpy(best_cl, cl, sizeof(cl));
            }
        }
    }
    if (best >= 0) {
        Entry *e = &g_entries[best];
        if (build_translation(e->dst, (int)wcslen(e->dst), best_cs, best_cl, src + a, out, out_cap)) return 1;
    }
    return 0;
}

/* ---- DirectWrite 挂接 ---- */
typedef HRESULT (WINAPI *CtrlFn)(void *, const WCHAR *, UINT32, const WCHAR *, UINT32);
typedef HRESULT (WINAPI *CreateTextLayoutFn)(void *, const WCHAR *, UINT32, void *, FLOAT, FLOAT, void **);
typedef HRESULT (WINAPI *CreateTextFormatFn)(void *, const WCHAR *, void *, int, int, int, FLOAT, const WCHAR *, void **);
static CreateTextLayoutFn g_orig_ctl = NULL;
static CreateTextFormatFn g_orig_ctf = NULL;
static void *g_patched_factory_vt[64];
static int g_patched = 0;

static int family_is(const WCHAR *family, const WCHAR *name) {
    if (!family || !name) return 0;
    int i = 0;
    for (; name[i]; i++) {
        WCHAR a = family[i];
        if (!a) return 0;
        if (a >= L'A' && a <= L'Z') a += 32;
        WCHAR b = name[i];
        if (b >= L'A' && b <= L'Z') b += 32;
        if (a != b) return 0;
    }
    return family[i] == 0;
}

/*
 * 启动器原本全用内嵌的 Outfit（没有中文字形），中文只能回退到系统字体，
 * 和拉丁字母/数字混在一起会显得不统一。界面文本统一走系统自带的中文 UI 字体，
 * 等宽字体（服务器地址、数字等）保持原样。
 */
static HRESULT WINAPI hook_create_text_format(void *self, const WCHAR *family, void *collection,
                                              int weight, int style, int stretch, FLOAT size,
                                              const WCHAR *locale, void **format) {
    static int noted = 0;
    if (family_is(family, L"Outfit") || family_is(family, L"Segoe UI")) {
        if (!noted) {
            noted = 1;
            WCHAR note[160];
            _snwprintf(note, 160, L"font override: %ls -> Microsoft YaHei UI", family);
            debug_note(note);
        }
        family = L"Microsoft YaHei UI";
        collection = NULL;
        locale = L"zh-CN";
    }
    return g_orig_ctf(self, family, collection, weight, style, stretch, size, locale, format);
}

static HRESULT WINAPI hook_create_text_layout(void *self, const WCHAR *str, UINT32 len, void *fmt,
                                              FLOAT max_w, FLOAT max_h, void **layout) {
    WCHAR out[8192];
    const WCHAR *use = str;
    UINT32 use_len = len;
    static int first = 1;
    if (first) { first = 0; debug_note(L"CreateTextLayout hooked"); }
    if (str && len > 0) {
        if (str[len - 1] == 0) len--;
        int tl = 0;
        if (translate_text(str, (int)len, out, 8192)) {
            use = out;
            tl = (int)wcslen(out);
            use_len = (UINT32)tl;
            log_line("ZH", str, (int)len);
        } else {
            log_line("MISS", str, (int)len);
        }
    }
    return g_orig_ctl(self, use, use_len, fmt, max_w, max_h, layout);
}

typedef HRESULT (WINAPI *DWriteCreateFactoryFn)(int type, const IID *iid, void **factory);
static DWriteCreateFactoryFn g_orig_dwcreate = NULL;

static HRESULT WINAPI hook_dwrite_create_factory(int type, const IID *iid, void **factory) {
    debug_note(L"DWriteCreateFactory called");
    HRESULT hr = g_orig_dwcreate(type, iid, factory);
    if (SUCCEEDED(hr) && factory && *factory) {
        void **obj = (void **)(*factory);
        void **vt = *(void ***)obj;
        if (g_debug) {
            WCHAR note[256];
            _snwprintf(note, 256, L"factory created obj=%p vt=%p vt17=%p", obj, vt, vt ? vt[17] : 0);
            debug_note(note);
        }
        if (vt && vt[15] && vt[18]) {
            if (!g_patched) {
                g_orig_ctl = (CreateTextLayoutFn)vt[18];
                g_orig_ctf = (CreateTextFormatFn)vt[15];
                memcpy(g_patched_factory_vt, vt, sizeof(g_patched_factory_vt));
                g_patched_factory_vt[18] = (void *)hook_create_text_layout;
                g_patched_factory_vt[15] = (void *)hook_create_text_format;
                g_patched = 1;
            }
            DWORD oldp = 0;
            if (VirtualProtect(obj, sizeof(void **), PAGE_READWRITE, &oldp)) {
                *obj = (void **)g_patched_factory_vt;
                VirtualProtect(obj, sizeof(void **), oldp, &oldp);
                debug_note(L"factory vtable patched");
            }
        }
    }
    else if (g_debug) {
        debug_note(L"DWriteCreateFactory failed or returned null");
    }
    return hr;
}

/* ---- GDI DrawText 挂接 ---- */
typedef int (WINAPI *DrawTextWFn)(HDC, const WCHAR *, int, RECT *, UINT);
static DrawTextWFn g_orig_drawtextw = NULL;

static int WINAPI hook_draw_text_w(HDC hdc, const WCHAR *text, int count, RECT *rc, UINT flags) {
    WCHAR out[4096];
    const WCHAR *use = text;
    int use_count = count;
    if (text) {
        int len = count < 0 ? (int)wcslen(text) : count;
        if (len > 0) {
            if (translate_text(text, len, out, 4096)) {
                use = out;
                use_count = (int)wcslen(out);
                log_line("ZH-GDI", text, len);
            } else {
                log_line("MISS-GDI", text, len);
            }
        }
    }
    if (!g_orig_drawtextw) return 0;
    return g_orig_drawtextw(hdc, use, use_count, rc, flags);
}

/* ---- IAT 修补 ---- */
static int patch_iat_named(BYTE *base, const char *dll_name, const char *func_name, void *replacement) {
    int patched = 0;
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return 0;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return 0;
    IMAGE_IMPORT_DESCRIPTOR *desc = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir.VirtualAddress);
    for (; desc->Name; desc++) {
        const char *name = (const char *)(base + desc->Name);
        if (_stricmp(name, dll_name) != 0) continue;
        IMAGE_THUNK_DATA64 *orig = (IMAGE_THUNK_DATA64 *)(base + desc->OriginalFirstThunk);
        IMAGE_THUNK_DATA64 *iat = (IMAGE_THUNK_DATA64 *)(base + desc->FirstThunk);
        if (!orig || !iat) continue;
        if (!desc->OriginalFirstThunk) orig = iat;
        for (; orig->u1.Function; orig++, iat++) {
            if (IMAGE_SNAP_BY_ORDINAL64(orig->u1.Ordinal)) continue;
            IMAGE_IMPORT_BY_NAME *ibn = (IMAGE_IMPORT_BY_NAME *)(base + orig->u1.AddressOfData);
            if (strcmp((const char *)ibn->Name, func_name) != 0) continue;
            DWORD oldp = 0;
            if (VirtualProtect(&iat->u1.Function, sizeof(void *), PAGE_READWRITE, &oldp)) {
                iat->u1.Function = (ULONGLONG)(ULONG_PTR)replacement;
                VirtualProtect(&iat->u1.Function, sizeof(void *), oldp, &oldp);
                patched++;
            }
        }
    }
    return patched;
}

static void debug_note(const WCHAR *msg) {
    if (!g_debug || g_log_file == INVALID_HANDLE_VALUE) return;
    EnterCriticalSection(&g_lock);
    char buf[1024];
    int n = snprintf(buf, sizeof(buf), "INIT\t");
    int w = WideCharToMultiByte(CP_UTF8, 0, msg, -1, buf + n, sizeof(buf) - n - 3, NULL, NULL);
    if (w > 0) n += w - 1;
    buf[n++] = '\r';
    buf[n++] = '\n';
    DWORD wr = 0;
    WriteFile(g_log_file, buf, (DWORD)n, &wr, NULL);
    LeaveCriticalSection(&g_lock);
}

static void init_hook(void) {
    InitializeCriticalSection(&g_lock);
    g_lock_init = 1;
    WCHAR env[16];
    g_debug = GetEnvironmentVariableW(L"AMERICASM_ZH_DEBUG", env, 16) > 0;
    GetModuleFileNameW(g_self, g_dir, MAX_PATH);
    WCHAR *slash = wcsrchr(g_dir, L'\\');
    if (slash) slash[1] = 0;
    wcscpy(g_tsv, g_dir);
    wcscat(g_tsv, L"zh-CN.tsv");
    wcscpy(g_log, g_dir);
    wcscat(g_log, L"zh-missing.log");
    if (g_debug) {
        g_log_file = CreateFileW(g_log, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                                 CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    }
    load_tsv(g_tsv);
    g_seen_hash = (DWORD *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, SEEN_SIZE * sizeof(DWORD));
    BYTE *base = (BYTE *)GetModuleHandleW(NULL);
    int n_dwrite = 0, n_gdi = 0;
    HMODULE dwrite = GetModuleHandleW(L"dwrite.dll");
    if (dwrite) {
        g_orig_dwcreate = (DWriteCreateFactoryFn)GetProcAddress(dwrite, "DWriteCreateFactory");
        if (g_orig_dwcreate) n_dwrite = patch_iat_named(base, "dwrite.dll", "DWriteCreateFactory", (void *)hook_dwrite_create_factory);
    }
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        g_orig_drawtextw = (DrawTextWFn)GetProcAddress(user32, "DrawTextW");
        if (g_orig_drawtextw) n_gdi = patch_iat_named(base, "user32.dll", "DrawTextW", (void *)hook_draw_text_w);
    }
    WCHAR note[256];
    _snwprintf(note, 256, L"entries=%d dwrite_hook=%d gdi_hook=%d patch_dwrite=%d patch_gdi=%d", g_entry_count, g_orig_dwcreate != NULL, g_orig_drawtextw != NULL, n_dwrite, n_gdi);
    debug_note(note);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = inst;
        DisableThreadLibraryCalls(inst);
        init_hook();
    }
    return TRUE;
}

/* 给外部调试器/注入器预留的导出 */
__declspec(dllexport) int __cdecl AmericasMZhVersion(void) { return 1; }

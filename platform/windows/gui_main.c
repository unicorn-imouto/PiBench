/**
 * @file gui_main.c
 * @brief Modern native Win32 GUI for PiBench (x86_64 Windows).
 *
 * Uses pure Win32 + GDI (zero external frameworks, zero runtime DLLs).
 * Features:
 * - Physical core topology display (with P-Core / E-Core detection on hybrid CPUs)
 * - Single-core mode: pick any specific physical core
 * - Multi-core mode: check any subset of physical cores or select all
 * - Live score scaling toggle: ÷ 十万 (100,000) or ÷ 千万 (10,000,000)
 * - 30-second standard benchmark timer with live progress & digits/sec
 * - Built-in 100-digit Pi accuracy self-test button
 * - Recent run history comparison list + Copy Result to clipboard
 */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WINVER
#define WINVER 0x0A00
#endif
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "../../core/pi_bench.h"
#include "resource.h"

/* =========================================================================
 * Palette & Typography
 * ========================================================================= */
#define CLR_BG          RGB(243, 245, 249)
#define CLR_CARD        RGB(255, 255, 255)
#define CLR_BORDER      RGB(220, 226, 235)
#define CLR_TEXT        RGB(15, 23, 42)
#define CLR_MUTED       RGB(100, 116, 139)
#define CLR_ACCENT      RGB(37, 99, 235)
#define CLR_ACCENT_SOFT RGB(219, 234, 254)
#define CLR_SUCCESS     RGB(5, 150, 105)
#define CLR_WARN        RGB(217, 119, 6)
#define CLR_BAR_BG      RGB(226, 232, 240)

#define MAX_HISTORY 6

typedef struct HistoryEntry {
    wchar_t mode_str[48];
    uint32_t cores;
    uint64_t digits;
    double   score_100k;
    double   score_10m;
    double   speed;
    uint64_t elapsed_ms;
} HistoryEntry;

typedef struct AppState {
    HWND hWnd;
    HINSTANCE hInst;
    UINT dpi;

    /* Fonts */
    HFONT fTitle;
    HFONT fSubtitle;
    HFONT fSection;
    HFONT fBody;
    HFONT fSmall;
    HFONT fScoreHuge;
    HFONT fMetric;

    HBRUSH brBg;
    HBRUSH brCard;

    /* Controls */
    HWND hRadioSingle;
    HWND hRadioMulti;
    HWND hComboSingleCore;
    HWND hBtnSelectAll;
    HWND hBtnClearAll;
    HWND hCoreChecks[PI_MAX_CORES];
    HWND hRadio100k;
    HWND hRadio10m;
    HWND hComboDuration;
    HWND hBtnStart;
    HWND hBtnStop;
    HWND hBtnVerify;
    HWND hBtnCopy;

    /* CPU & Benchmark state */
    PiCpuTopology topo;
    int has_hybrid;
    PiBenchMode mode;
    PiScoreScale scale;
    int running;
    int finished_once;
    PiBenchCancelToken cancel;
    HANDLE worker_thread;

    /* Current display snapshot */
    uint64_t cur_elapsed_ms;
    uint64_t cur_duration_ms;
    uint64_t cur_digits;
    uint64_t cur_terms;
    uint64_t cur_blocks;
    uint32_t cur_cores_used;
    double   cur_speed;
    double   cur_score_100k;
    double   cur_score_10m;
    uint64_t cur_checksum;
    wchar_t  status_text[160];

    /* History */
    HistoryEntry history[MAX_HISTORY];
    int history_count;
} AppState;

static AppState g_app;

/* Scale helper for DPI */
static int S(int px) {
    UINT dpi = g_app.dpi ? g_app.dpi : 96;
    return MulDiv(px, (int)dpi, 96);
}

static void format_commas_u64(uint64_t v, wchar_t *out, size_t cap) {
    wchar_t raw[64];
    swprintf(raw, 64, L"%llu", (unsigned long long)v);
    size_t len = wcslen(raw);
    size_t commas = (len > 0) ? (len - 1) / 3 : 0;
    if (len + commas + 1 > cap) {
        wcsncpy(out, raw, cap - 1);
        out[cap - 1] = L'\0';
        return;
    }
    size_t pos = len + commas;
    out[pos] = L'\0';
    size_t grp = 0;
    for (size_t i = len; i > 0; i--) {
        out[--pos] = raw[i - 1];
        grp++;
        if (grp == 3 && i > 1) {
            out[--pos] = L',';
            grp = 0;
        }
    }
}

static void create_fonts(void) {
    if (g_app.fTitle) DeleteObject(g_app.fTitle);
    if (g_app.fSubtitle) DeleteObject(g_app.fSubtitle);
    if (g_app.fSection) DeleteObject(g_app.fSection);
    if (g_app.fBody) DeleteObject(g_app.fBody);
    if (g_app.fSmall) DeleteObject(g_app.fSmall);
    if (g_app.fScoreHuge) DeleteObject(g_app.fScoreHuge);
    if (g_app.fMetric) DeleteObject(g_app.fMetric);

    const wchar_t *face = L"Microsoft YaHei UI";
    g_app.fTitle     = CreateFontW(-S(20), 0, 0, 0, FW_BOLD,     0,0,0, DEFAULT_CHARSET, 0,0, CLEARTYPE_QUALITY, 0, face);
    g_app.fSubtitle  = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL,   0,0,0, DEFAULT_CHARSET, 0,0, CLEARTYPE_QUALITY, 0, face);
    g_app.fSection   = CreateFontW(-S(13), 0, 0, 0, FW_SEMIBOLD, 0,0,0, DEFAULT_CHARSET, 0,0, CLEARTYPE_QUALITY, 0, face);
    g_app.fBody      = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL,   0,0,0, DEFAULT_CHARSET, 0,0, CLEARTYPE_QUALITY, 0, face);
    g_app.fSmall     = CreateFontW(-S(11), 0, 0, 0, FW_NORMAL,   0,0,0, DEFAULT_CHARSET, 0,0, CLEARTYPE_QUALITY, 0, face);
    g_app.fScoreHuge = CreateFontW(-S(46), 0, 0, 0, FW_BOLD,     0,0,0, DEFAULT_CHARSET, 0,0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    g_app.fMetric    = CreateFontW(-S(17), 0, 0, 0, FW_SEMIBOLD, 0,0,0, DEFAULT_CHARSET, 0,0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
}

static void draw_rounded_card(HDC hdc, RECT rc) {
    HBRUSH br = CreateSolidBrush(CLR_CARD);
    HPEN pen = CreatePen(PS_SOLID, 1, CLR_BORDER);
    HGDIOBJ oldBr = SelectObject(hdc, br);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, S(12), S(12));
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPen);
    DeleteObject(br);
    DeleteObject(pen);
}

static void draw_text_line(HDC hdc, HFONT font, COLORREF color, int x, int y, int w, int h, const wchar_t *text, UINT flags) {
    HGDIOBJ oldFont = SelectObject(hdc, font);
    SetTextColor(hdc, color);
    SetBkMode(hdc, TRANSPARENT);
    RECT r = { x, y, x + w, y + h };
    DrawTextW(hdc, text, -1, &r, flags | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(hdc, oldFont);
}

/* =========================================================================
 * Worker Thread Integration
 * ========================================================================= */

typedef struct BenchThreadParams {
    PiBenchConfig cfg;
} BenchThreadParams;

static void gui_progress_cb(const PiBenchProgress *p, void *user_data) {
    (void)user_data;
    if (!p->running) return;
    PiBenchProgress *copy = (PiBenchProgress *)malloc(sizeof(PiBenchProgress));
    if (!copy) return;
    *copy = *p;
    if (!PostMessageW(g_app.hWnd, WM_APP_PROGRESS, 0, (LPARAM)copy)) {
        free(copy);
    }
}

static DWORD WINAPI bench_worker_proc(LPVOID param) {
    BenchThreadParams *tp = (BenchThreadParams *)param;
    PiBenchResult *res = (PiBenchResult *)calloc(1, sizeof(PiBenchResult));
    if (res) {
        pi_bench_run(&g_app.topo, &tp->cfg, &g_app.cancel, gui_progress_cb, NULL, res);
    }
    free(tp);
    if (!PostMessageW(g_app.hWnd, WM_APP_FINISHED, 0, (LPARAM)res)) {
        free(res);
    }
    return 0;
}

static DWORD WINAPI verify_worker_proc(LPVOID param) {
    (void)param;
    int rc = pi_bench_self_test();
    PostMessageW(g_app.hWnd, WM_APP_VERIFY_DONE, (WPARAM)rc, 0);
    return 0;
}

/* =========================================================================
 * Control State Helpers
 * ========================================================================= */

static void update_control_enablement(void) {
    BOOL is_single = (g_app.mode == PI_MODE_SINGLE_CORE);
    BOOL idle = !g_app.running;

    EnableWindow(g_app.hRadioSingle, idle);
    EnableWindow(g_app.hRadioMulti, idle);
    EnableWindow(g_app.hComboDuration, idle);
    EnableWindow(g_app.hBtnStart, idle);
    EnableWindow(g_app.hBtnStop, !idle);
    EnableWindow(g_app.hBtnVerify, idle);
    EnableWindow(g_app.hBtnCopy, idle && g_app.finished_once);

    EnableWindow(g_app.hComboSingleCore, idle && is_single);
    EnableWindow(g_app.hBtnSelectAll, idle && !is_single);
    EnableWindow(g_app.hBtnClearAll, idle && !is_single);

    uint32_t max_show = g_app.topo.physical_core_count;
    if (max_show > 32) max_show = 32;
    for (uint32_t i = 0; i < max_show; i++) {
        if (g_app.hCoreChecks[i]) {
            EnableWindow(g_app.hCoreChecks[i], idle && !is_single);
        }
    }
}

static uint32_t get_selected_duration_ms(void) {
    int sel = (int)SendMessageW(g_app.hComboDuration, CB_GETCURSEL, 0, 0);
    if (sel == 1) return 10000;
    if (sel == 2) return 60000;
    return 30000;
}

static void start_benchmark(void) {
    if (g_app.running) return;

    BenchThreadParams *tp = (BenchThreadParams *)calloc(1, sizeof(BenchThreadParams));
    if (!tp) return;
    pi_bench_config_default(&tp->cfg);
    tp->cfg.mode = g_app.mode;
    tp->cfg.duration_ms = get_selected_duration_ms();
    tp->cfg.use_all_logical_in_core = 0;

    if (g_app.mode == PI_MODE_SINGLE_CORE) {
        int sel = (int)SendMessageW(g_app.hComboSingleCore, CB_GETCURSEL, 0, 0);
        if (sel < 0) sel = 0;
        tp->cfg.core_count = 1;
        tp->cfg.physical_core_ids[0] = (uint32_t)sel;
        swprintf(g_app.status_text, 160, L"正在运行单核心测试 (物理核心 #%d)...", sel);
    } else {
        uint32_t count = 0;
        uint32_t max_show = g_app.topo.physical_core_count;
        if (max_show > 32) max_show = 32;
        for (uint32_t i = 0; i < max_show; i++) {
            if (g_app.hCoreChecks[i] &&
                SendMessageW(g_app.hCoreChecks[i], BM_GETCHECK, 0, 0) == BST_CHECKED) {
                tp->cfg.physical_core_ids[count++] = i;
            }
        }
        if (count == 0) {
            free(tp);
            MessageBoxW(g_app.hWnd, L"请至少勾选一个物理核心后再开始多核测试。", L"提示", MB_OK | MB_ICONINFORMATION);
            return;
        }
        tp->cfg.core_count = count;
        swprintf(g_app.status_text, 160, L"正在运行多核心测试 (%u 个物理核心)...", count);
    }

    g_app.cancel.cancelled = 0;
    g_app.running = 1;
    g_app.cur_elapsed_ms = 0;
    g_app.cur_duration_ms = tp->cfg.duration_ms;
    g_app.cur_digits = 0;
    g_app.cur_terms = 0;
    g_app.cur_blocks = 0;
    g_app.cur_speed = 0.0;
    g_app.cur_score_100k = 0.0;
    g_app.cur_score_10m = 0.0;
    g_app.cur_cores_used = tp->cfg.core_count;

    update_control_enablement();
    InvalidateRect(g_app.hWnd, NULL, FALSE);

    g_app.worker_thread = CreateThread(NULL, 0, bench_worker_proc, tp, 0, NULL);
    if (!g_app.worker_thread) {
        free(tp);
        g_app.running = 0;
        wcscpy(g_app.status_text, L"启动测试线程失败。");
        update_control_enablement();
    }
}

static void copy_result_to_clipboard(void) {
    wchar_t digits_str[64], speed_str[64];
    format_commas_u64(g_app.cur_digits, digits_str, 64);
    format_commas_u64((uint64_t)g_app.cur_speed, speed_str, 64);

    wchar_t cpu_w[160];
    MultiByteToWideChar(CP_UTF8, 0, g_app.topo.cpu_name, -1, cpu_w, 160);

    wchar_t report[512];
    swprintf(report, 512,
             L"PiBench 圆周率性能测试成绩\r\n"
             L"CPU: %s\r\n"
             L"模式: %s (%u 个物理核心)\r\n"
             L"用时: %.2f 秒\r\n"
             L"计算位数 (小数点后): %s 位\r\n"
             L"平均速度: %s 位/秒\r\n"
             L"分数 (÷十万): %.2f\r\n"
             L"分数 (÷千万): %.4f\r\n"
             L"校验和: 0x%016llX\r\n",
             cpu_w,
             g_app.mode == PI_MODE_SINGLE_CORE ? L"单核心" : L"多核心",
             g_app.cur_cores_used,
             (double)g_app.cur_elapsed_ms / 1000.0,
             digits_str,
             speed_str,
             g_app.cur_score_100k,
             g_app.cur_score_10m,
             (unsigned long long)g_app.cur_checksum);

    size_t bytes = (wcslen(report) + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!hMem) return;
    void *ptr = GlobalLock(hMem);
    if (ptr) {
        memcpy(ptr, report, bytes);
        GlobalUnlock(hMem);
        if (OpenClipboard(g_app.hWnd)) {
            EmptyClipboard();
            SetClipboardData(CF_UNICODETEXT, hMem);
            CloseClipboard();
            wcscpy(g_app.status_text, L"已将测试成绩复制到剪贴板。");
            InvalidateRect(g_app.hWnd, NULL, FALSE);
        } else {
            GlobalFree(hMem);
        }
    } else {
        GlobalFree(hMem);
    }
}

/* =========================================================================
 * UI Creation & Painting
 * ========================================================================= */

static HWND make_ctrl(const wchar_t *cls, const wchar_t *text, DWORD style, int x, int y, int w, int h, int id, HFONT font) {
    HWND hw = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style,
                              S(x), S(y), S(w), S(h),
                              g_app.hWnd, (HMENU)(INT_PTR)id, g_app.hInst, NULL);
    SendMessageW(hw, WM_SETFONT, (WPARAM)font, TRUE);
    return hw;
}

static void create_controls(void) {
    /* Left panel x=28..356 */
    g_app.hRadioSingle = make_ctrl(L"BUTTON", L"单核心测试", BS_AUTORADIOBUTTON | WS_GROUP,
                                   38, 146, 130, 24, IDC_RADIO_SINGLE, g_app.fBody);
    g_app.hRadioMulti  = make_ctrl(L"BUTTON", L"多核心测试", BS_AUTORADIOBUTTON,
                                   182, 146, 130, 24, IDC_RADIO_MULTI, g_app.fBody);
    SendMessageW(g_app.hRadioSingle, BM_SETCHECK, BST_CHECKED, 0);

    g_app.hComboSingleCore = make_ctrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL,
                                       38, 200, 296, 260, IDC_COMBO_SINGLE_CORE, g_app.fBody);
    for (uint32_t i = 0; i < g_app.topo.physical_core_count; i++) {
        const PiPhysicalCoreInfo *c = &g_app.topo.cores[i];
        wchar_t label[96];
        const wchar_t *cls_str = L"";
        if (g_app.has_hybrid) {
            cls_str = (c->efficiency_class > 0) ? L" [P核]" : L" [E核]";
        }
        if (c->logical_count >= 2) {
            swprintf(label, 96, L"物理核心 #%u%s (逻辑核 %u, %u)",
                     c->physical_id, cls_str, c->logical_ids[0], c->logical_ids[1]);
        } else {
            swprintf(label, 96, L"物理核心 #%u%s (逻辑核 %u)",
                     c->physical_id, cls_str, c->logical_ids[0]);
        }
        SendMessageW(g_app.hComboSingleCore, CB_ADDSTRING, 0, (LPARAM)label);
    }
    SendMessageW(g_app.hComboSingleCore, CB_SETCURSEL, 0, 0);

    g_app.hBtnSelectAll = make_ctrl(L"BUTTON", L"全选", BS_PUSHBUTTON, 224, 236, 52, 22, IDC_BTN_SELECT_ALL, g_app.fSmall);
    g_app.hBtnClearAll  = make_ctrl(L"BUTTON", L"清空", BS_PUSHBUTTON, 282, 236, 52, 22, IDC_BTN_CLEAR_ALL, g_app.fSmall);

    /* Multi-core physical core checkbox grid (up to 32 cores displayed cleanly) */
    uint32_t max_show = g_app.topo.physical_core_count;
    if (max_show > 32) max_show = 32;
    int cols = 4;
    for (uint32_t i = 0; i < max_show; i++) {
        int col = (int)(i % cols);
        int row = (int)(i / cols);
        wchar_t lbl[24];
        if (g_app.has_hybrid) {
            swprintf(lbl, 24, L"C%u %s", i, g_app.topo.cores[i].efficiency_class > 0 ? L"P" : L"E");
        } else {
            swprintf(lbl, 24, L"核心 %u", i);
        }
        int cx = 38 + col * 75;
        int cy = 264 + row * 23;
        g_app.hCoreChecks[i] = make_ctrl(L"BUTTON", lbl, BS_AUTOCHECKBOX,
                                         cx, cy, 72, 21, IDC_CORE_GRID_BASE + (int)i, g_app.fSmall);
        SendMessageW(g_app.hCoreChecks[i], BM_SETCHECK, BST_CHECKED, 0);
    }

    int bottom_y = 468;
    g_app.hRadio100k = make_ctrl(L"BUTTON", L"÷ 十万 (100,000)", BS_AUTORADIOBUTTON | WS_GROUP,
                                 38, bottom_y, 146, 22, IDC_RADIO_SCALE_100K, g_app.fBody);
    g_app.hRadio10m  = make_ctrl(L"BUTTON", L"÷ 千万 (10,000,000)", BS_AUTORADIOBUTTON,
                                 186, bottom_y, 152, 22, IDC_RADIO_SCALE_10M, g_app.fBody);
    SendMessageW(g_app.hRadio100k, BM_SETCHECK, BST_CHECKED, 0);

    g_app.hComboDuration = make_ctrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST,
                                     136, 502, 198, 120, IDC_COMBO_DURATION, g_app.fBody);
    SendMessageW(g_app.hComboDuration, CB_ADDSTRING, 0, (LPARAM)L"30 秒 (标准基准)");
    SendMessageW(g_app.hComboDuration, CB_ADDSTRING, 0, (LPARAM)L"10 秒 (快速测试)");
    SendMessageW(g_app.hComboDuration, CB_ADDSTRING, 0, (LPARAM)L"60 秒 (压力测试)");
    SendMessageW(g_app.hComboDuration, CB_SETCURSEL, 0, 0);

    g_app.hBtnStart  = make_ctrl(L"BUTTON", L"开始测试", BS_DEFPUSHBUTTON, 38, 546, 146, 36, IDC_BTN_START, g_app.fSection);
    g_app.hBtnStop   = make_ctrl(L"BUTTON", L"停止",     BS_PUSHBUTTON,    192, 546, 142, 36, IDC_BTN_STOP, g_app.fBody);
    g_app.hBtnVerify = make_ctrl(L"BUTTON", L"验证 π 精度 (100位)", BS_PUSHBUTTON, 38, 590, 146, 28, IDC_BTN_VERIFY, g_app.fSmall);
    g_app.hBtnCopy   = make_ctrl(L"BUTTON", L"复制成绩", BS_PUSHBUTTON,    192, 590, 142, 28, IDC_BTN_COPY_RESULT, g_app.fSmall);

    update_control_enablement();
}

static void paint_ui(HDC hdc) {
    RECT client;
    GetClientRect(g_app.hWnd, &client);

    /* Double-buffer to avoid flicker */
    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, client.right, client.bottom);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    FillRect(memDC, &client, g_app.brBg);

    /* Header Card */
    RECT rcHeader = { S(20), S(16), client.right - S(20), S(96) };
    draw_rounded_card(memDC, rcHeader);
    draw_text_line(memDC, g_app.fTitle, CLR_TEXT, S(38), S(26), S(520), S(28),
                   L"PiBench · 圆周率性能基准测试", DT_LEFT | DT_VCENTER);

    wchar_t cpu_w[160], topo_line[240];
    MultiByteToWideChar(CP_UTF8, 0, g_app.topo.cpu_name, -1, cpu_w, 160);
    swprintf(topo_line, 240, L"%s   |   %u 物理核心 / %u 逻辑线程   |   Chudnovsky 二分分裂引擎 (v%S)",
             cpu_w, g_app.topo.physical_core_count, g_app.topo.logical_core_count, PI_BENCH_VERSION_STR);
    draw_text_line(memDC, g_app.fSubtitle, CLR_MUTED, S(38), S(60), client.right - S(80), S(22),
                   topo_line, DT_LEFT | DT_VCENTER);

    /* Left Config Card */
    RECT rcLeft = { S(20), S(110), S(356), client.bottom - S(18) };
    draw_rounded_card(memDC, rcLeft);
    draw_text_line(memDC, g_app.fSection, CLR_TEXT, S(38), S(122), S(200), S(20), L"测试模式", DT_LEFT);
    draw_text_line(memDC, g_app.fSmall, CLR_MUTED, S(38), S(179), S(280), S(18), L"单核心指定物理核心:", DT_LEFT);
    draw_text_line(memDC, g_app.fSmall, CLR_MUTED, S(38), S(238), S(180), S(18), L"多核心勾选物理核心:", DT_LEFT);
    draw_text_line(memDC, g_app.fSection, CLR_TEXT, S(38), S(444), S(240), S(20), L"分数显示挡位", DT_LEFT);
    draw_text_line(memDC, g_app.fBody, CLR_MUTED, S(38), S(506), S(90), S(20), L"测试时长:", DT_LEFT);

    /* Right Score Card */
    RECT rcRightTop = { S(374), S(110), client.right - S(20), S(396) };
    draw_rounded_card(memDC, rcRightTop);

    const wchar_t *scale_lbl = (g_app.scale == PI_SCORE_DIV_10M)
        ? L"当前基准分数  (30秒位数 ÷ 10,000,000 · 千万挡位)"
        : L"当前基准分数  (30秒位数 ÷ 100,000 · 十万挡位)";
    draw_text_line(memDC, g_app.fSection, CLR_MUTED, S(398), S(126), S(520), S(22), scale_lbl, DT_LEFT);

    wchar_t score_str[64];
    if (g_app.scale == PI_SCORE_DIV_10M) {
        swprintf(score_str, 64, L"%.4f", g_app.cur_score_10m);
    } else {
        swprintf(score_str, 64, L"%.2f", g_app.cur_score_100k);
    }
    COLORREF score_color = g_app.running ? CLR_ACCENT : (g_app.finished_once ? CLR_SUCCESS : CLR_TEXT);
    draw_text_line(memDC, g_app.fScoreHuge, score_color, S(398), S(152), S(460), S(62), score_str, DT_LEFT | DT_VCENTER);

    /* Alt scale pill */
    wchar_t alt_str[96];
    if (g_app.scale == PI_SCORE_DIV_10M) {
        swprintf(alt_str, 96, L"十万挡位: %.2f 分", g_app.cur_score_100k);
    } else {
        swprintf(alt_str, 96, L"千万挡位: %.4f 分", g_app.cur_score_10m);
    }
    draw_text_line(memDC, g_app.fSmall, CLR_MUTED, S(398), S(218), S(320), S(18), alt_str, DT_LEFT);

    /* Progress bar */
    int bx = S(398), by = S(252), bw = (client.right - S(46)) - bx, bh = S(16);
    RECT rBarBg = { bx, by, bx + bw, by + bh };
    HBRUSH brBarBg = CreateSolidBrush(CLR_BAR_BG);
    HGDIOBJ nullPen = GetStockObject(NULL_PEN);
    HGDIOBJ oldPen = SelectObject(memDC, nullPen);
    HGDIOBJ oldBr = SelectObject(memDC, brBarBg);
    RoundRect(memDC, rBarBg.left, rBarBg.top, rBarBg.right, rBarBg.bottom, S(8), S(8));
    DeleteObject(brBarBg);

    double pct = 0.0;
    if (g_app.cur_duration_ms > 0) {
        pct = (double)g_app.cur_elapsed_ms / (double)g_app.cur_duration_ms;
        if (pct > 1.0) pct = 1.0;
        if (pct < 0.0) pct = 0.0;
    }
    if (pct > 0.005) {
        int fw = (int)(bw * pct);
        HBRUSH brFill = CreateSolidBrush(g_app.running ? CLR_ACCENT : CLR_SUCCESS);
        SelectObject(memDC, brFill);
        RoundRect(memDC, bx, by, bx + fw, by + bh, S(8), S(8));
        DeleteObject(brFill);
    }
    SelectObject(memDC, oldBr);
    SelectObject(memDC, oldPen);

    wchar_t prog_txt[96];
    swprintf(prog_txt, 96, L"进度: %.1f / %.1f 秒  (%d%%)",
             (double)g_app.cur_elapsed_ms / 1000.0,
             (double)(g_app.cur_duration_ms ? g_app.cur_duration_ms : 30000) / 1000.0,
             (int)(pct * 100.0 + 0.5));
    draw_text_line(memDC, g_app.fSmall, CLR_MUTED, S(398), S(274), S(260), S(18), prog_txt, DT_LEFT);
    draw_text_line(memDC, g_app.fSmall, g_app.running ? CLR_ACCENT : CLR_MUTED,
                   S(610), S(274), client.right - S(654), S(18), g_app.status_text, DT_RIGHT);

    /* Metrics row */
    int my = S(312);
    int mw = (bw) / 3;
    wchar_t digits_c[64], speed_c[64], cores_c[32];
    format_commas_u64(g_app.cur_digits, digits_c, 64);
    format_commas_u64((uint64_t)g_app.cur_speed, speed_c, 64);
    swprintf(cores_c, 32, L"%u 核", g_app.cur_cores_used);

    draw_text_line(memDC, g_app.fSmall, CLR_MUTED, bx, my, mw, S(16), L"小数点后位数 (基准)", DT_LEFT);
    draw_text_line(memDC, g_app.fMetric, CLR_TEXT, bx, my + S(20), mw, S(24), digits_c, DT_LEFT);

    draw_text_line(memDC, g_app.fSmall, CLR_MUTED, bx + mw, my, mw, S(16), L"平均计算速度 (位/秒)", DT_LEFT);
    draw_text_line(memDC, g_app.fMetric, CLR_TEXT, bx + mw, my + S(20), mw, S(24), speed_c, DT_LEFT);

    draw_text_line(memDC, g_app.fSmall, CLR_MUTED, bx + mw * 2, my, mw, S(16), L"参与物理核心", DT_LEFT);
    draw_text_line(memDC, g_app.fMetric, CLR_TEXT, bx + mw * 2, my + S(20), mw, S(24), cores_c, DT_LEFT);

    /* Right History Card */
    RECT rcHist = { S(374), S(412), client.right - S(20), client.bottom - S(18) };
    draw_rounded_card(memDC, rcHist);
    draw_text_line(memDC, g_app.fSection, CLR_TEXT, S(398), S(426), S(280), S(20), L"历史测试记录", DT_LEFT);

    int hy = S(456);
    draw_text_line(memDC, g_app.fSmall, CLR_MUTED, S(398), hy, S(130), S(18), L"模式 / 核心", DT_LEFT);
    draw_text_line(memDC, g_app.fSmall, CLR_MUTED, S(536), hy, S(115), S(18), L"总位数", DT_RIGHT);
    draw_text_line(memDC, g_app.fSmall, CLR_MUTED, S(658), hy, S(85), S(18), L"÷十万", DT_RIGHT);
    draw_text_line(memDC, g_app.fSmall, CLR_MUTED, S(750), hy, S(85), S(18), L"÷千万", DT_RIGHT);
    hy += S(22);

    if (g_app.history_count == 0) {
        draw_text_line(memDC, g_app.fBody, CLR_MUTED, S(398), hy + S(20), S(420), S(24),
                       L"暂无记录，点击左侧“开始测试”运行基准测试。", DT_LEFT);
    } else {
        for (int i = 0; i < g_app.history_count; i++) {
            const HistoryEntry *h = &g_app.history[i];
            wchar_t dstr[48], s1[32], s2[32];
            format_commas_u64(h->digits, dstr, 48);
            swprintf(s1, 32, L"%.2f", h->score_100k);
            swprintf(s2, 32, L"%.4f", h->score_10m);

            draw_text_line(memDC, g_app.fSmall, CLR_TEXT, S(398), hy, S(134), S(20), h->mode_str, DT_LEFT);
            draw_text_line(memDC, g_app.fSmall, CLR_TEXT, S(536), hy, S(115), S(20), dstr, DT_RIGHT);
            draw_text_line(memDC, g_app.fSmall, CLR_ACCENT, S(658), hy, S(85), S(20), s1, DT_RIGHT);
            draw_text_line(memDC, g_app.fSmall, CLR_SUCCESS, S(750), hy, S(85), S(20), s2, DT_RIGHT);
            hy += S(24);
        }
    }

    BitBlt(hdc, 0, 0, client.right, client.bottom, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

/* =========================================================================
 * Window Procedure
 * ========================================================================= */

static LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        g_app.hWnd = hWnd;
        g_app.dpi = GetDpiForWindow(hWnd);
        g_app.brBg = CreateSolidBrush(CLR_BG);
        g_app.brCard = CreateSolidBrush(CLR_CARD);
        create_fonts();
        create_controls();
        wcscpy(g_app.status_text, L"就绪，点击“开始测试”。");
        return 0;

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HDC hdc = (HDC)wParam;
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, CLR_TEXT);
        return (LRESULT)g_app.brCard;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == IDC_RADIO_SINGLE) {
            g_app.mode = PI_MODE_SINGLE_CORE;
            update_control_enablement();
        } else if (id == IDC_RADIO_MULTI) {
            g_app.mode = PI_MODE_MULTI_CORE;
            update_control_enablement();
        } else if (id == IDC_RADIO_SCALE_100K) {
            g_app.scale = PI_SCORE_DIV_100K;
            InvalidateRect(hWnd, NULL, FALSE);
        } else if (id == IDC_RADIO_SCALE_10M) {
            g_app.scale = PI_SCORE_DIV_10M;
            InvalidateRect(hWnd, NULL, FALSE);
        } else if (id == IDC_BTN_SELECT_ALL) {
            uint32_t max_show = g_app.topo.physical_core_count;
            if (max_show > 32) max_show = 32;
            for (uint32_t i = 0; i < max_show; i++) {
                if (g_app.hCoreChecks[i]) SendMessageW(g_app.hCoreChecks[i], BM_SETCHECK, BST_CHECKED, 0);
            }
        } else if (id == IDC_BTN_CLEAR_ALL) {
            uint32_t max_show = g_app.topo.physical_core_count;
            if (max_show > 32) max_show = 32;
            for (uint32_t i = 0; i < max_show; i++) {
                if (g_app.hCoreChecks[i]) SendMessageW(g_app.hCoreChecks[i], BM_SETCHECK, BST_UNCHECKED, 0);
            }
        } else if (id == IDC_BTN_START) {
            start_benchmark();
        } else if (id == IDC_BTN_STOP) {
            if (g_app.running) {
                pi_pal_atomic_store_i32(&g_app.cancel.cancelled, 1);
                wcscpy(g_app.status_text, L"正在停止...");
                InvalidateRect(hWnd, NULL, FALSE);
            }
        } else if (id == IDC_BTN_VERIFY) {
            if (!g_app.running) {
                wcscpy(g_app.status_text, L"正在校验圆周率前 100 位...");
                InvalidateRect(hWnd, NULL, FALSE);
                HANDLE ht = CreateThread(NULL, 0, verify_worker_proc, NULL, 0, NULL);
                if (ht) CloseHandle(ht);
            }
        } else if (id == IDC_BTN_COPY_RESULT) {
            copy_result_to_clipboard();
        }
        return 0;
    }

    case WM_APP_PROGRESS: {
        PiBenchProgress *p = (PiBenchProgress *)lParam;
        if (p) {
            g_app.cur_elapsed_ms = p->elapsed_ms;
            g_app.cur_duration_ms = p->duration_ms;
            g_app.cur_digits = p->decimal_digits;
            g_app.cur_terms = p->terms_completed;
            g_app.cur_blocks = p->blocks_completed;
            g_app.cur_speed = p->digits_per_sec;
            g_app.cur_score_100k = p->score_100k;
            g_app.cur_score_10m = p->score_10m;
            free(p);
            InvalidateRect(hWnd, NULL, FALSE);
        }
        return 0;
    }

    case WM_APP_FINISHED: {
        PiBenchResult *res = (PiBenchResult *)lParam;
        if (g_app.worker_thread) {
            WaitForSingleObject(g_app.worker_thread, INFINITE);
            CloseHandle(g_app.worker_thread);
            g_app.worker_thread = NULL;
        }
        g_app.running = 0;
        if (res) {
            g_app.cur_elapsed_ms = res->elapsed_ms;
            g_app.cur_digits = res->decimal_digits;
            g_app.cur_terms = res->terms_completed;
            g_app.cur_blocks = res->blocks_completed;
            g_app.cur_speed = res->digits_per_sec;
            g_app.cur_score_100k = res->score_100k;
            g_app.cur_score_10m = res->score_10m;
            g_app.cur_cores_used = res->cores_used;
            g_app.cur_checksum = res->checksum;
            g_app.finished_once = 1;

            if (res->cancelled) {
                wcscpy(g_app.status_text, L"测试已手动停止。");
            } else if (res->error_code != 0) {
                swprintf(g_app.status_text, 160, L"测试出错 (错误码 %d)。", res->error_code);
            } else {
                wcscpy(g_app.status_text, L"测试完成！");
                /* Push into history ring */
                if (g_app.history_count < MAX_HISTORY) g_app.history_count++;
                for (int i = g_app.history_count - 1; i > 0; i--) {
                    g_app.history[i] = g_app.history[i - 1];
                }
                HistoryEntry *h = &g_app.history[0];
                if (res->mode == PI_MODE_SINGLE_CORE) {
                    int sel = (int)SendMessageW(g_app.hComboSingleCore, CB_GETCURSEL, 0, 0);
                    swprintf(h->mode_str, 48, L"单核 #%d", sel >= 0 ? sel : 0);
                } else {
                    swprintf(h->mode_str, 48, L"多核 (%u 核)", res->cores_used);
                }
                h->cores = res->cores_used;
                h->digits = res->decimal_digits;
                h->score_100k = res->score_100k;
                h->score_10m = res->score_10m;
                h->speed = res->digits_per_sec;
                h->elapsed_ms = res->elapsed_ms;
            }
            free(res);
        }
        update_control_enablement();
        InvalidateRect(hWnd, NULL, FALSE);
        return 0;
    }

    case WM_APP_VERIFY_DONE: {
        int rc = (int)wParam;
        if (rc == 0) {
            wcscpy(g_app.status_text, L"验证通过：π 前 100 位与精确值完全一致。");
            MessageBoxW(hWnd,
                        L"Chudnovsky 二分分裂算法自检通过！\n计算所得 π 小数点后前 100 位与标准值完全一致。",
                        L"算法校验成功", MB_OK | MB_ICONINFORMATION);
        } else {
            swprintf(g_app.status_text, 160, L"验证失败 (错误码 %d)。", rc);
            MessageBoxW(hWnd, L"算法校验失败，请检查编译配置。", L"校验失败", MB_OK | MB_ICONERROR);
        }
        InvalidateRect(hWnd, NULL, FALSE);
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        paint_ui(hdc);
        EndPaint(hWnd, &ps);
        return 0;
    }

    case WM_CLOSE:
        if (g_app.running) {
            pi_pal_atomic_store_i32(&g_app.cancel.cancelled, 1);
            if (g_app.worker_thread) {
                WaitForSingleObject(g_app.worker_thread, 3000);
                CloseHandle(g_app.worker_thread);
                g_app.worker_thread = NULL;
            }
        }
        DestroyWindow(hWnd);
        return 0;

    case WM_DESTROY:
        if (g_app.brBg) DeleteObject(g_app.brBg);
        if (g_app.brCard) DeleteObject(g_app.brCard);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR lpCmdLine, int nCmdShow) {
    (void)hPrev;
    (void)lpCmdLine;

    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    memset(&g_app, 0, sizeof(g_app));
    g_app.hInst = hInst;
    g_app.mode = PI_MODE_SINGLE_CORE;
    g_app.scale = PI_SCORE_DIV_100K;
    g_app.cur_duration_ms = 30000;
    g_app.cur_cores_used = 1;

    pi_pal_get_topology(&g_app.topo);
    uint8_t first_cls = g_app.topo.cores[0].efficiency_class;
    for (uint32_t i = 1; i < g_app.topo.physical_core_count; i++) {
        if (g_app.topo.cores[i].efficiency_class != first_cls) {
            g_app.has_hybrid = 1;
            break;
        }
    }

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hIcon = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
                                 GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
    wc.hIconSm = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
                                   GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    if (!wc.hIcon) wc.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    if (!wc.hIconSm) wc.hIconSm = wc.hIcon;
    wc.lpszClassName = L"PiBenchMainWnd";
    RegisterClassExW(&wc);

    UINT sys_dpi = GetDpiForSystem();
    g_app.dpi = sys_dpi ? sys_dpi : 96;

    RECT wr = { 0, 0, S(900), S(652) };
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRectExForDpi(&wr, style, FALSE, 0, g_app.dpi);

    HWND hWnd = CreateWindowExW(0, L"PiBenchMainWnd",
                                L"PiBench - 圆周率性能基准测试 (x64)",
                                style,
                                CW_USEDEFAULT, CW_USEDEFAULT,
                                wr.right - wr.left, wr.bottom - wr.top,
                                NULL, NULL, hInst, NULL);
    if (!hWnd) return 1;

    ShowWindow(hWnd, nCmdShow);
    UpdateWindow(hWnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}

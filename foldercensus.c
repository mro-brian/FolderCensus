/*
 * FolderCensus - Fast directory statistics utility
 * Pure C / Win32 API, single-file implementation
 * Target: Windows Vista+
 */

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <strsafe.h>

#pragma comment(lib, "kernel32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "shlwapi.lib")

/* ── Window dimensions ─────────────────────────────────────────────── */
#define WND_W   500
#define WND_H   360

/* ── Control IDs ───────────────────────────────────────────────────── */
#define IDC_PATH_EDIT       101
#define IDC_BROWSE_BTN      102
#define IDC_SUBFOLDERS_CHK  103
#define IDC_START_BTN       104
#define IDC_CANCEL_BTN      105
#define IDC_STATUS_LABEL    106
#define IDC_FILES_LABEL     107
#define IDC_FOLDERS_LABEL   108
#define IDC_SIZE_LABEL      109
#define IDC_TIME_LABEL      110
#define IDC_CURDIR_LABEL    111
#define IDC_ERRORS_LABEL    112
#define IDC_COPYALL_BTN     113
#define IDC_ABOUT_BTN       114
#define IDC_COPYVAL_CMD     200

/* ── Custom messages ───────────────────────────────────────────────── */
#define WM_SCAN_UPDATE  (WM_APP + 1)
#define WM_SCAN_DONE    (WM_APP + 2)

/* ── Timer ─────────────────────────────────────────────────────────── */
#define IDT_ELAPSED  1

/* ── Long path prefix ──────────────────────────────────────────────── */
#define LONGPATH_PREFIX  L"\\\\?\\"
#define LONGPATH_PREFIX_LEN  4

/* ── Directory stack ───────────────────────────────────────────────── */
#define DIRSTACK_INIT_CAP  256
#define DIRSTACK_PATH_BUF  (1 << 20)  /* 1 MB initial path buffer */

typedef struct {
    DWORD *offsets;     /* offset into pathbuf for each entry */
    DWORD  count;
    DWORD  cap;
    WCHAR *pathbuf;
    DWORD  pathlen;     /* current used length in pathbuf */
    DWORD  pathcap;     /* capacity of pathbuf in WCHARs */
} DirStack;

static void DirStack_Init(DirStack *s) {
    s->cap = DIRSTACK_INIT_CAP;
    s->count = 0;
    s->offsets = (DWORD *)HeapAlloc(GetProcessHeap(), 0, s->cap * sizeof(DWORD));
    s->pathcap = DIRSTACK_PATH_BUF;
    s->pathlen = 0;
    s->pathbuf = (WCHAR *)HeapAlloc(GetProcessHeap(), 0, s->pathcap * sizeof(WCHAR));
}

static void DirStack_Free(DirStack *s) {
    if (s->offsets) { HeapFree(GetProcessHeap(), 0, s->offsets); s->offsets = NULL; }
    if (s->pathbuf) { HeapFree(GetProcessHeap(), 0, s->pathbuf); s->pathbuf = NULL; }
    s->count = s->cap = s->pathlen = s->pathcap = 0;
}

static void DirStack_Push(DirStack *s, const WCHAR *path, DWORD pathLen) {
    /* Grow offsets array if needed */
    if (s->count == s->cap) {
        s->cap *= 2;
        s->offsets = (DWORD *)HeapReAlloc(GetProcessHeap(), 0, s->offsets, s->cap * sizeof(DWORD));
    }
    /* Grow path buffer if needed (path + null terminator) */
    while (s->pathlen + pathLen + 1 > s->pathcap) {
        s->pathcap *= 2;
        s->pathbuf = (WCHAR *)HeapReAlloc(GetProcessHeap(), 0, s->pathbuf, s->pathcap * sizeof(WCHAR));
    }
    s->offsets[s->count++] = s->pathlen;
    memcpy(s->pathbuf + s->pathlen, path, pathLen * sizeof(WCHAR));
    s->pathbuf[s->pathlen + pathLen] = L'\0';
    s->pathlen += pathLen + 1;
}

static BOOL DirStack_Pop(DirStack *s, WCHAR *out, DWORD outCap) {
    if (s->count == 0) return FALSE;
    s->count--;
    DWORD off = s->offsets[s->count];
    const WCHAR *src = s->pathbuf + off;
    DWORD len = (DWORD)wcslen(src);
    if (len + 1 > outCap) return FALSE;
    memcpy(out, src, (len + 1) * sizeof(WCHAR));
    s->pathlen = off;  /* reclaim space */
    return TRUE;
}

/* ── Scan results (shared between threads) ─────────────────────────── */
typedef struct {
    volatile LONGLONG fileCount;
    volatile LONGLONG folderCount;
    volatile LONGLONG totalSize;
    volatile LONG     errorCount;
    volatile LONG     cancelFlag;
    WCHAR             currentDir[1024];
    CRITICAL_SECTION  csDirName;
} ScanState;

/* ── Scan thread parameters ────────────────────────────────────────── */
typedef struct {
    HWND       hwnd;
    WCHAR      rootPath[MAX_PATH + 16];
    BOOL       includeSubfolders;
    ScanState *state;
} ScanParams;

/* ── Global state ──────────────────────────────────────────────────── */
static HINSTANCE g_hInst;
static HFONT     g_hFont;
static HWND      g_hwndMain;
static HWND      g_hwndPathEdit;
static HWND      g_hwndBrowseBtn;
static HWND      g_hwndSubfoldersChk;
static HWND      g_hwndStartBtn;
static HWND      g_hwndCancelBtn;
static HWND      g_hwndStatusLabel;
static HWND      g_hwndFilesLabel;
static HWND      g_hwndFoldersLabel;
static HWND      g_hwndSizeLabel;
static HWND      g_hwndTimeLabel;
static HWND      g_hwndCurDirLabel;
static HWND      g_hwndErrorsLabel;

static HWND      g_hwndCopyAllBtn;

static HANDLE    g_hThread;
static ScanState g_scanState;
static DWORD     g_scanStartTick;
static BOOL      g_scanning;
static HBRUSH    g_hBrushWindow;

/* ── Forward declarations ──────────────────────────────────────────── */
static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
static void CreateControls(HWND hwnd);
static void BrowseForFolder(HWND hwnd);
static void StartScan(HWND hwnd);
static void CancelScan(HWND hwnd);
static DWORD WINAPI ScanThreadProc(LPVOID lpParam);
static void UpdateDisplay(HWND hwnd);
static void FormatHumanSize(LONGLONG bytes, WCHAR *buf, DWORD bufLen);
static void FormatCountWithCommas(LONGLONG value, WCHAR *buf, DWORD bufLen);
static void FormatElapsedTime(DWORD ms, WCHAR *buf, DWORD bufLen);
static void SetScanUIState(BOOL scanning);
static void BuildLongPath(const WCHAR *input, WCHAR *output, DWORD outputCap);
static void CopyAllToClipboard(HWND hwnd);
static void CopyTextToClipboard(HWND hwnd, const WCHAR *text);
static void ShowAboutDialog(HWND hwnd);

/* ── Entry point ───────────────────────────────────────────────────── */
int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance,
                    LPWSTR lpCmdLine, int nCmdShow)
{
    (void)hPrevInstance;
    (void)lpCmdLine;

    g_hInst = hInstance;

    /* Enable visual styles */
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    /* Register window class */
    WNDCLASSEXW wc = {0};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = WndProc;
    wc.hInstance      = hInstance;
    wc.hCursor        = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground  = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName  = L"FolderCensusWnd";
    wc.hIcon          = LoadIconW(hInstance, MAKEINTRESOURCEW(1));
    wc.hIconSm        = LoadIconW(hInstance, MAKEINTRESOURCEW(1));

    if (!RegisterClassExW(&wc)) return 1;

    /* Calculate centered position */
    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);
    int posX = (screenW - WND_W) / 2;
    int posY = (screenH - WND_H) / 2;

    /* Create main window */
    g_hwndMain = CreateWindowExW(
        0, L"FolderCensusWnd", L"FolderCensus",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        posX, posY, WND_W, WND_H,
        NULL, NULL, hInstance, NULL);

    if (!g_hwndMain) return 1;

    ShowWindow(g_hwndMain, nCmdShow);
    UpdateWindow(g_hwndMain);

    /* Message loop */
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        if (!IsDialogMessageW(g_hwndMain, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    return (int)msg.wParam;
}

/* ── Window procedure ──────────────────────────────────────────────── */
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_CREATE:
        InitializeCriticalSection(&g_scanState.csDirName);
        g_hBrushWindow = CreateSolidBrush(GetSysColor(COLOR_WINDOW));
        CreateControls(hwnd);
        return 0;

    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)wParam;
        SetBkColor(hdc, GetSysColor(COLOR_WINDOW));
        SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
        return (LRESULT)g_hBrushWindow;
    }

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDC_BROWSE_BTN:
            BrowseForFolder(hwnd);
            return 0;
        case IDC_START_BTN:
            StartScan(hwnd);
            return 0;
        case IDC_CANCEL_BTN:
            CancelScan(hwnd);
            return 0;
        case IDC_COPYALL_BTN:
            CopyAllToClipboard(hwnd);
            return 0;
        case IDC_ABOUT_BTN:
            ShowAboutDialog(hwnd);
            return 0;
        }
        break;

    case WM_CONTEXTMENU: {
        HWND hCtl = (HWND)wParam;
        /* Only show context menu for value labels */
        if (hCtl == g_hwndFilesLabel   || hCtl == g_hwndFoldersLabel ||
            hCtl == g_hwndSizeLabel    || hCtl == g_hwndTimeLabel    ||
            hCtl == g_hwndErrorsLabel  || hCtl == g_hwndStatusLabel  ||
            hCtl == g_hwndCurDirLabel) {
            HMENU hMenu = CreatePopupMenu();
            AppendMenuW(hMenu, MF_STRING, IDC_COPYVAL_CMD, L"Copy");
            int x = GET_X_LPARAM(lParam);
            int y = GET_Y_LPARAM(lParam);
            /* Keyboard-invoked context menu: position near the control */
            if (x == -1 && y == -1) {
                RECT rc;
                GetWindowRect(hCtl, &rc);
                x = rc.left;
                y = rc.bottom;
            }
            int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                     x, y, 0, hwnd, NULL);
            DestroyMenu(hMenu);
            if (cmd == IDC_COPYVAL_CMD) {
                WCHAR text[512];
                GetWindowTextW(hCtl, text, 512);
                CopyTextToClipboard(hwnd, text);
            }
            return 0;
        }
        break;
    }

    case WM_TIMER:
        if (wParam == IDT_ELAPSED && g_scanning) {
            UpdateDisplay(hwnd);
        }
        return 0;

    case WM_SCAN_UPDATE:
        UpdateDisplay(hwnd);
        return 0;

    case WM_SCAN_DONE:
        g_scanning = FALSE;
        KillTimer(hwnd, IDT_ELAPSED);
        UpdateDisplay(hwnd);
        SetScanUIState(FALSE);
        {
            WCHAR status[128];
            if (g_scanState.cancelFlag) {
                StringCchCopyW(status, 128, L"Scan cancelled.");
            } else if (g_scanState.errorCount > 0) {
                WCHAR errBuf[32];
                FormatCountWithCommas(g_scanState.errorCount, errBuf, 32);
                StringCchPrintfW(status, 128, L"Scan complete. (%s folders not accessible)", errBuf);
            } else {
                StringCchCopyW(status, 128, L"Scan complete.");
            }
            SetWindowTextW(g_hwndStatusLabel, status);
            SetWindowTextW(g_hwndCurDirLabel, L"");
        }
        if (g_hThread) {
            WaitForSingleObject(g_hThread, 3000);
            CloseHandle(g_hThread);
            g_hThread = NULL;
        }
        return 0;

    case WM_CLOSE:
        if (g_scanning) {
            InterlockedExchange(&g_scanState.cancelFlag, 1);
            if (g_hThread) {
                WaitForSingleObject(g_hThread, 3000);
                CloseHandle(g_hThread);
                g_hThread = NULL;
            }
        }
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        DeleteCriticalSection(&g_scanState.csDirName);
        if (g_hFont) DeleteObject(g_hFont);
        if (g_hBrushWindow) DeleteObject(g_hBrushWindow);
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

/* ── Create all UI controls ────────────────────────────────────────── */
static void CreateControls(HWND hwnd)
{
    /* Create Segoe UI font */
    NONCLIENTMETRICSW ncm = { sizeof(ncm) };
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    g_hFont = CreateFontIndirectW(&ncm.lfMessageFont);

    int x = 12, y = 12;
    int editW = WND_W - 110;

    /* "Folder:" label */
    HWND hLabel = CreateWindowExW(0, L"STATIC", L"Folder:",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        x, y + 3, 46, 20, hwnd, NULL, g_hInst, NULL);
    SendMessageW(hLabel, WM_SETFONT, (WPARAM)g_hFont, TRUE);

    /* Path edit box */
    g_hwndPathEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL,
        x + 50, y, editW - 50, 23, hwnd, (HMENU)(UINT_PTR)IDC_PATH_EDIT, g_hInst, NULL);
    SendMessageW(g_hwndPathEdit, WM_SETFONT, (WPARAM)g_hFont, TRUE);

    /* Browse button */
    g_hwndBrowseBtn = CreateWindowExW(0, L"BUTTON", L"Browse...",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        WND_W - 104, y - 1, 80, 25, hwnd, (HMENU)(UINT_PTR)IDC_BROWSE_BTN, g_hInst, NULL);
    SendMessageW(g_hwndBrowseBtn, WM_SETFONT, (WPARAM)g_hFont, TRUE);

    y += 32;

    /* Include subfolders checkbox */
    g_hwndSubfoldersChk = CreateWindowExW(0, L"BUTTON", L"Include subfolders",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
        x, y, 160, 22, hwnd, (HMENU)(UINT_PTR)IDC_SUBFOLDERS_CHK, g_hInst, NULL);
    SendMessageW(g_hwndSubfoldersChk, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    SendMessageW(g_hwndSubfoldersChk, BM_SETCHECK, BST_CHECKED, 0);

    y += 28;

    /* Start button */
    g_hwndStartBtn = CreateWindowExW(0, L"BUTTON", L"Start",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        x, y, 80, 28, hwnd, (HMENU)(UINT_PTR)IDC_START_BTN, g_hInst, NULL);
    SendMessageW(g_hwndStartBtn, WM_SETFONT, (WPARAM)g_hFont, TRUE);

    /* Cancel button */
    g_hwndCancelBtn = CreateWindowExW(0, L"BUTTON", L"Cancel",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        x + 90, y, 80, 28, hwnd, (HMENU)(UINT_PTR)IDC_CANCEL_BTN, g_hInst, NULL);
    SendMessageW(g_hwndCancelBtn, WM_SETFONT, (WPARAM)g_hFont, TRUE);
    EnableWindow(g_hwndCancelBtn, FALSE);

    /* Copy All button */
    g_hwndCopyAllBtn = CreateWindowExW(0, L"BUTTON", L"Copy All",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        x + 180, y, 80, 28, hwnd, (HMENU)(UINT_PTR)IDC_COPYALL_BTN, g_hInst, NULL);
    SendMessageW(g_hwndCopyAllBtn, WM_SETFONT, (WPARAM)g_hFont, TRUE);

    /* About button - right-aligned */
    HWND hAboutBtn = CreateWindowExW(0, L"BUTTON", L"About",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
        WND_W - 104, y, 80, 28, hwnd, (HMENU)(UINT_PTR)IDC_ABOUT_BTN, g_hInst, NULL);
    SendMessageW(hAboutBtn, WM_SETFONT, (WPARAM)g_hFont, TRUE);

    y += 40;

    /* Separator line */
    CreateWindowExW(0, L"STATIC", NULL,
        WS_CHILD | WS_VISIBLE | SS_ETCHEDHORZ,
        x, y, WND_W - 40, 2, hwnd, NULL, g_hInst, NULL);

    y += 12;

    /* Results labels */
    int labelX = x + 10;
    int valX   = x + 110;
    int valW   = WND_W - valX - 30;

    #define MAKE_ROW(labelText, valHwnd, valId) do { \
        HWND _hl = CreateWindowExW(0, L"STATIC", labelText, \
            WS_CHILD | WS_VISIBLE | SS_LEFT, \
            labelX, y + 1, 95, 20, hwnd, NULL, g_hInst, NULL); \
        SendMessageW(_hl, WM_SETFONT, (WPARAM)g_hFont, TRUE); \
        valHwnd = CreateWindowExW(0, L"STATIC", L"-", \
            WS_CHILD | WS_VISIBLE | SS_LEFT, \
            valX, y + 1, valW, 20, hwnd, (HMENU)(UINT_PTR)(valId), g_hInst, NULL); \
        SendMessageW(valHwnd, WM_SETFONT, (WPARAM)g_hFont, TRUE); \
        y += 24; \
    } while(0)

    MAKE_ROW(L"Files:",    g_hwndFilesLabel,   IDC_FILES_LABEL);
    MAKE_ROW(L"Folders:",  g_hwndFoldersLabel,  IDC_FOLDERS_LABEL);
    MAKE_ROW(L"Total size:", g_hwndSizeLabel,   IDC_SIZE_LABEL);
    MAKE_ROW(L"Elapsed:",  g_hwndTimeLabel,     IDC_TIME_LABEL);
    MAKE_ROW(L"Errors:",   g_hwndErrorsLabel,   IDC_ERRORS_LABEL);

    #undef MAKE_ROW

    y += 8;

    /* Status label */
    g_hwndStatusLabel = CreateWindowExW(0, L"STATIC", L"Ready.",
        WS_CHILD | WS_VISIBLE | SS_LEFT,
        labelX, y, valW + 100, 20, hwnd, (HMENU)(UINT_PTR)IDC_STATUS_LABEL, g_hInst, NULL);
    SendMessageW(g_hwndStatusLabel, WM_SETFONT, (WPARAM)g_hFont, TRUE);

    y += 24;

    /* Current directory label */
    g_hwndCurDirLabel = CreateWindowExW(0, L"STATIC", L"",
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_PATHELLIPSIS,
        labelX, y, WND_W - labelX - 24, 20, hwnd, (HMENU)(UINT_PTR)IDC_CURDIR_LABEL, g_hInst, NULL);
    SendMessageW(g_hwndCurDirLabel, WM_SETFONT, (WPARAM)g_hFont, TRUE);
}

/* ── Browse for folder (IFileOpenDialog) ───────────────────────────── */
static void BrowseForFolder(HWND hwnd)
{
    HRESULT hr;
    IFileOpenDialog *pDlg = NULL;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(hr)) return;

    hr = CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IFileOpenDialog, (void **)&pDlg);
    if (SUCCEEDED(hr)) {
        DWORD opts = 0;
        IFileOpenDialog_GetOptions(pDlg, &opts);
        IFileOpenDialog_SetOptions(pDlg, opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        IFileOpenDialog_SetTitle(pDlg, L"Select Folder to Scan");

        /* Set initial folder from edit box if non-empty */
        WCHAR curPath[MAX_PATH];
        GetWindowTextW(g_hwndPathEdit, curPath, MAX_PATH);
        if (curPath[0] && GetFileAttributesW(curPath) != INVALID_FILE_ATTRIBUTES) {
            IShellItem *pFolder = NULL;
            hr = SHCreateItemFromParsingName(curPath, NULL, &IID_IShellItem, (void **)&pFolder);
            if (SUCCEEDED(hr)) {
                IFileOpenDialog_SetFolder(pDlg, pFolder);
                IShellItem_Release(pFolder);
            }
        }

        hr = IFileOpenDialog_Show(pDlg, hwnd);
        if (SUCCEEDED(hr)) {
            IShellItem *pItem = NULL;
            hr = IFileOpenDialog_GetResult(pDlg, &pItem);
            if (SUCCEEDED(hr)) {
                LPWSTR path = NULL;
                hr = IShellItem_GetDisplayName(pItem, SIGDN_FILESYSPATH, &path);
                if (SUCCEEDED(hr) && path) {
                    SetWindowTextW(g_hwndPathEdit, path);
                    CoTaskMemFree(path);
                }
                IShellItem_Release(pItem);
            }
        }
        IFileOpenDialog_Release(pDlg);
    }

    CoUninitialize();
}

/* ── Build long path with \\?\ prefix ─────────────────────────────── */
static void BuildLongPath(const WCHAR *input, WCHAR *output, DWORD outputCap)
{
    /* Already has prefix? */
    if (wcsncmp(input, LONGPATH_PREFIX, LONGPATH_PREFIX_LEN) == 0) {
        StringCchCopyW(output, outputCap, input);
        return;
    }
    /* UNC path \\server\share -> \\?\UNC\server\share */
    if (input[0] == L'\\' && input[1] == L'\\') {
        StringCchPrintfW(output, outputCap, L"\\\\?\\UNC\\%s", input + 2);
        return;
    }
    /* Normal path -> \\?\C:\... */
    StringCchPrintfW(output, outputCap, L"%s%s", LONGPATH_PREFIX, input);
}

/* ── Start scan ────────────────────────────────────────────────────── */
static void StartScan(HWND hwnd)
{
    if (g_scanning) return;

    WCHAR rawPath[MAX_PATH + 16];
    GetWindowTextW(g_hwndPathEdit, rawPath, MAX_PATH);

    /* Trim trailing whitespace */
    int len = (int)wcslen(rawPath);
    while (len > 0 && (rawPath[len-1] == L' ' || rawPath[len-1] == L'\t')) {
        rawPath[--len] = L'\0';
    }

    if (len == 0) {
        MessageBoxW(hwnd, L"Please enter or browse to a folder path.",
                    L"FolderCensus", MB_OK | MB_ICONINFORMATION);
        return;
    }

    /* Trim trailing backslash (but not from root like C:\) */
    if (len > 3 && rawPath[len-1] == L'\\') {
        rawPath[--len] = L'\0';
    }

    /* Validate path exists */
    DWORD attr = GetFileAttributesW(rawPath);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(hwnd, L"The specified folder does not exist.",
                    L"FolderCensus", MB_OK | MB_ICONERROR);
        return;
    }
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        MessageBoxW(hwnd, L"The specified path is not a folder.",
                    L"FolderCensus", MB_OK | MB_ICONERROR);
        return;
    }

    /* Reset state */
    g_scanState.fileCount   = 0;
    g_scanState.folderCount = 0;
    g_scanState.totalSize   = 0;
    g_scanState.errorCount  = 0;
    g_scanState.cancelFlag  = 0;
    g_scanState.currentDir[0] = L'\0';

    /* Reset display */
    SetWindowTextW(g_hwndFilesLabel,   L"0");
    SetWindowTextW(g_hwndFoldersLabel, L"0");
    SetWindowTextW(g_hwndSizeLabel,    L"0 bytes");
    SetWindowTextW(g_hwndTimeLabel,    L"00:00.00");
    SetWindowTextW(g_hwndErrorsLabel,  L"0");
    SetWindowTextW(g_hwndStatusLabel,  L"Scanning...");
    SetWindowTextW(g_hwndCurDirLabel,  L"");

    /* Allocate params for thread */
    ScanParams *params = (ScanParams *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ScanParams));
    if (!params) return;
    params->hwnd = hwnd;
    StringCchCopyW(params->rootPath, MAX_PATH + 16, rawPath);
    params->includeSubfolders = (SendMessageW(g_hwndSubfoldersChk, BM_GETCHECK, 0, 0) == BST_CHECKED);
    params->state = &g_scanState;

    g_scanning = TRUE;
    g_scanStartTick = GetTickCount();
    SetScanUIState(TRUE);

    /* Start elapsed timer (100ms) */
    SetTimer(hwnd, IDT_ELAPSED, 100, NULL);

    /* Launch worker thread */
    g_hThread = CreateThread(NULL, 0, ScanThreadProc, params, 0, NULL);
    if (!g_hThread) {
        g_scanning = FALSE;
        KillTimer(hwnd, IDT_ELAPSED);
        SetScanUIState(FALSE);
        HeapFree(GetProcessHeap(), 0, params);
        SetWindowTextW(g_hwndStatusLabel, L"Failed to start scan thread.");
    }
}

/* ── Cancel scan ───────────────────────────────────────────────────── */
static void CancelScan(HWND hwnd)
{
    (void)hwnd;
    if (g_scanning) {
        InterlockedExchange(&g_scanState.cancelFlag, 1);
        SetWindowTextW(g_hwndStatusLabel, L"Cancelling...");
        EnableWindow(g_hwndCancelBtn, FALSE);
    }
}

/* ── Scan thread ───────────────────────────────────────────────────── */
static DWORD WINAPI ScanThreadProc(LPVOID lpParam)
{
    ScanParams *params = (ScanParams *)lpParam;
    ScanState  *st     = params->state;
    HWND        hwnd   = params->hwnd;
    BOOL        recurse = params->includeSubfolders;

    DirStack stack;
    DirStack_Init(&stack);

    /* Build long-path version of root */
    WCHAR longRoot[32768];
    BuildLongPath(params->rootPath, longRoot, 32768);

    DirStack_Push(&stack, longRoot, (DWORD)wcslen(longRoot));

    WCHAR dirBuf[32768];
    WCHAR searchPattern[32768 + 4];
    WIN32_FIND_DATAW fd;
    DWORD lastUpdateTick = GetTickCount();

    while (DirStack_Pop(&stack, dirBuf, 32768)) {
        if (InterlockedCompareExchange(&st->cancelFlag, 0, 0))
            break;

        /* Update current directory name for display */
        EnterCriticalSection(&st->csDirName);
        {
            /* Strip \\?\ prefix for display */
            const WCHAR *displayPath = dirBuf;
            if (wcsncmp(displayPath, L"\\\\?\\UNC\\", 8) == 0) {
                /* \\?\UNC\server\share -> \\server\share */
                static WCHAR uncDisplay[1024];
                StringCchPrintfW(uncDisplay, 1024, L"\\\\%s", displayPath + 8);
                displayPath = uncDisplay;
            } else if (wcsncmp(displayPath, LONGPATH_PREFIX, LONGPATH_PREFIX_LEN) == 0) {
                displayPath = dirBuf + LONGPATH_PREFIX_LEN;
            }
            StringCchCopyW(st->currentDir, 1024, displayPath);
        }
        LeaveCriticalSection(&st->csDirName);

        /* Build search pattern: dir\* */
        DWORD dirLen = (DWORD)wcslen(dirBuf);
        if (dirLen > 0 && dirBuf[dirLen-1] == L'\\') {
            StringCchPrintfW(searchPattern, 32768 + 4, L"%s*", dirBuf);
        } else {
            StringCchPrintfW(searchPattern, 32768 + 4, L"%s\\*", dirBuf);
        }

        HANDLE hFind = FindFirstFileExW(
            searchPattern,
            FindExInfoBasic,        /* skip 8.3 names */
            &fd,
            FindExSearchNameMatch,
            NULL,
            FIND_FIRST_EX_LARGE_FETCH  /* batch reads */
        );

        if (hFind == INVALID_HANDLE_VALUE) {
            DWORD err = GetLastError();
            if (err == ERROR_ACCESS_DENIED || err == ERROR_PATH_NOT_FOUND) {
                InterlockedIncrement(&st->errorCount);
            }
            continue;
        }

        do {
            /* Skip . and .. */
            if (fd.cFileName[0] == L'.') {
                if (fd.cFileName[1] == L'\0') continue;
                if (fd.cFileName[1] == L'.' && fd.cFileName[2] == L'\0') continue;
            }

            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                /* Skip reparse points (junctions, symlinks) to prevent loops */
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
                    continue;

                InterlockedIncrement64(&st->folderCount);

                if (recurse) {
                    /* Build full child path */
                    WCHAR childPath[32768];
                    if (dirLen > 0 && dirBuf[dirLen-1] == L'\\') {
                        StringCchPrintfW(childPath, 32768, L"%s%s", dirBuf, fd.cFileName);
                    } else {
                        StringCchPrintfW(childPath, 32768, L"%s\\%s", dirBuf, fd.cFileName);
                    }
                    DirStack_Push(&stack, childPath, (DWORD)wcslen(childPath));
                }
            } else {
                InterlockedIncrement64(&st->fileCount);
                LONGLONG fileSize = ((LONGLONG)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
                /* Atomic add for 64-bit */
                InterlockedExchangeAdd64(&st->totalSize, fileSize);
            }
        } while (FindNextFileW(hFind, &fd));

        FindClose(hFind);

        /* Throttle UI updates to ~100ms */
        DWORD now = GetTickCount();
        if (now - lastUpdateTick >= 100) {
            PostMessageW(hwnd, WM_SCAN_UPDATE, 0, 0);
            lastUpdateTick = now;
        }
    }

    DirStack_Free(&stack);
    HeapFree(GetProcessHeap(), 0, params);

    PostMessageW(hwnd, WM_SCAN_DONE, 0, 0);
    return 0;
}

/* ── Format file size in human-readable units ──────────────────────── */
static void FormatHumanSize(LONGLONG bytes, WCHAR *buf, DWORD bufLen)
{
    static const WCHAR *units[] = { L"bytes", L"KB", L"MB", L"GB", L"TB", L"PB" };
    int unitIdx = 0;
    double size = (double)bytes;

    if (bytes < 1024) {
        WCHAR countBuf[64];
        FormatCountWithCommas(bytes, countBuf, 64);
        StringCchPrintfW(buf, bufLen, L"%s bytes", countBuf);
        return;
    }

    while (size >= 1024.0 && unitIdx < 5) {
        size /= 1024.0;
        unitIdx++;
    }

    /* Show appropriate precision */
    if (size >= 100.0) {
        StringCchPrintfW(buf, bufLen, L"%.0f %s", size, units[unitIdx]);
    } else if (size >= 10.0) {
        StringCchPrintfW(buf, bufLen, L"%.1f %s", size, units[unitIdx]);
    } else {
        StringCchPrintfW(buf, bufLen, L"%.2f %s", size, units[unitIdx]);
    }

    /* Append exact byte count in parentheses for sizes >= 1 KB */
    WCHAR exactBuf[64];
    FormatCountWithCommas(bytes, exactBuf, 64);
    DWORD curLen = (DWORD)wcslen(buf);
    StringCchPrintfW(buf + curLen, bufLen - curLen, L" (%s bytes)", exactBuf);
}

/* ── Format number with locale-aware thousand separators ───────────── */
static void FormatCountWithCommas(LONGLONG value, WCHAR *buf, DWORD bufLen)
{
    WCHAR numStr[64];
    StringCchPrintfW(numStr, 64, L"%lld", value);

    NUMBERFMTW fmt = {0};
    fmt.NumDigits    = 0;
    fmt.LeadingZero  = 0;
    fmt.Grouping     = 3;
    fmt.lpDecimalSep = L".";
    fmt.lpThousandSep = L",";
    fmt.NegativeOrder = 1;

    /* Try locale-aware formatting */
    WCHAR thousandSep[8] = L",";
    WCHAR decimalSep[8]  = L".";
    GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_STHOUSAND, thousandSep, 8);
    GetLocaleInfoW(LOCALE_USER_DEFAULT, LOCALE_SDECIMAL, decimalSep, 8);
    fmt.lpThousandSep = thousandSep;
    fmt.lpDecimalSep  = decimalSep;

    if (!GetNumberFormatW(LOCALE_USER_DEFAULT, 0, numStr, &fmt, buf, (int)bufLen)) {
        StringCchCopyW(buf, bufLen, numStr);
    }
}

/* ── Format elapsed time as MM:SS.hh ───────────────────────────────── */
static void FormatElapsedTime(DWORD ms, WCHAR *buf, DWORD bufLen)
{
    DWORD totalSec = ms / 1000;
    DWORD hundredths = (ms % 1000) / 10;
    DWORD minutes = totalSec / 60;
    DWORD seconds = totalSec % 60;
    StringCchPrintfW(buf, bufLen, L"%02u:%02u.%02u", minutes, seconds, hundredths);
}

/* ── Update display with current scan values ───────────────────────── */
static void UpdateDisplay(HWND hwnd)
{
    (void)hwnd;
    WCHAR buf[256];

    FormatCountWithCommas(g_scanState.fileCount, buf, 256);
    SetWindowTextW(g_hwndFilesLabel, buf);

    FormatCountWithCommas(g_scanState.folderCount, buf, 256);
    SetWindowTextW(g_hwndFoldersLabel, buf);

    FormatHumanSize(g_scanState.totalSize, buf, 256);
    SetWindowTextW(g_hwndSizeLabel, buf);

    DWORD elapsed = GetTickCount() - g_scanStartTick;
    FormatElapsedTime(elapsed, buf, 256);
    SetWindowTextW(g_hwndTimeLabel, buf);

    FormatCountWithCommas(g_scanState.errorCount, buf, 256);
    SetWindowTextW(g_hwndErrorsLabel, buf);

    /* Current directory */
    EnterCriticalSection(&g_scanState.csDirName);
    SetWindowTextW(g_hwndCurDirLabel, g_scanState.currentDir);
    LeaveCriticalSection(&g_scanState.csDirName);
}

/* ── Toggle UI state between scanning / idle ───────────────────────── */
static void SetScanUIState(BOOL scanning)
{
    EnableWindow(g_hwndPathEdit, !scanning);
    EnableWindow(g_hwndBrowseBtn, !scanning);
    EnableWindow(g_hwndSubfoldersChk, !scanning);
    EnableWindow(g_hwndStartBtn, !scanning);
    EnableWindow(g_hwndCancelBtn, scanning);
}

/* ── Copy text to clipboard ────────────────────────────────────────── */
static void CopyTextToClipboard(HWND hwnd, const WCHAR *text)
{
    DWORD len = (DWORD)wcslen(text);
    if (len == 0) return;

    if (!OpenClipboard(hwnd)) return;
    EmptyClipboard();

    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, (len + 1) * sizeof(WCHAR));
    if (hMem) {
        WCHAR *pMem = (WCHAR *)GlobalLock(hMem);
        memcpy(pMem, text, (len + 1) * sizeof(WCHAR));
        GlobalUnlock(hMem);
        SetClipboardData(CF_UNICODETEXT, hMem);
    }
    CloseClipboard();
}

/* ── Copy all results to clipboard ─────────────────────────────────── */
static void CopyAllToClipboard(HWND hwnd)
{
    WCHAR path[MAX_PATH + 16];
    WCHAR files[256], folders[256], size[256], elapsed[256], errors[256], status[256];

    GetWindowTextW(g_hwndPathEdit, path, MAX_PATH + 16);
    GetWindowTextW(g_hwndFilesLabel, files, 256);
    GetWindowTextW(g_hwndFoldersLabel, folders, 256);
    GetWindowTextW(g_hwndSizeLabel, size, 256);
    GetWindowTextW(g_hwndTimeLabel, elapsed, 256);
    GetWindowTextW(g_hwndErrorsLabel, errors, 256);
    GetWindowTextW(g_hwndStatusLabel, status, 256);

    WCHAR buf[2048];
    StringCchPrintfW(buf, 2048,
        L"Folder:     %s\r\n"
        L"Files:      %s\r\n"
        L"Folders:    %s\r\n"
        L"Total size: %s\r\n"
        L"Elapsed:    %s\r\n"
        L"Errors:     %s\r\n"
        L"Status:     %s",
        path, files, folders, size, elapsed, errors, status);

    CopyTextToClipboard(hwnd, buf);
}

/* ── About dialog ──────────────────────────────────────────────────── */
static void ShowAboutDialog(HWND hwnd)
{
    MessageBoxW(hwnd,
        L"FolderCensus v1.0\r\n"
        L"\r\n"
        L"A fast, portable Windows utility that counts files and folders\r\n"
        L"and reports total size. Handles massive directories with hundreds\r\n"
        L"of thousands of files and terabytes of data. Requires no\r\n"
        L"installation \u2014 just copy and run.\r\n"
        L"\r\n"
        L"Files are never opened during scanning, so FolderCensus will\r\n"
        L"not interfere with other applications using those files.\r\n"
        L"\r\n"
        L"Contact:\r\n"
        L"  Brian Hewitt\r\n"
        L"  bhewitt@mrocorp.com",
        L"About FolderCensus",
        MB_OK | MB_ICONINFORMATION);
}

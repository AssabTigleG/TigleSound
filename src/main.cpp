#include <windows.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <commctrl.h>
#include <uxtheme.h>
#include "shared.hpp"
#include "strutil.hpp"
#include "config.hpp"
#include "install.hpp"

namespace {

constexpr UINT WM_TRAYICON       = WM_APP + 1;
constexpr int  kIdBtnPower       = 1001;
constexpr int  kIdComboPreset    = 1002;
constexpr int  kIdBtnInstall     = 1003;
constexpr int  kIdBtnResetEq     = 1004;
constexpr int  kIdBtnStartup     = 1005;
constexpr int  kIdSliderBoost    = 1100;
constexpr int  kIdSliderDyn      = 1101;
constexpr int  kIdSliderBass     = 1102;
constexpr int  kIdSliderClarity  = 1103;
constexpr int  kIdValBase        = 1110; // 1110..1113
constexpr int  kIdEqBase         = 1200; // 1200..1209
constexpr int  kIdStatusLbl      = 1300;

constexpr int  kMenuOpen         = 2001;
constexpr int  kMenuToggle       = 2002;
constexpr int  kMenuStartup      = 2003;
constexpr int  kMenuStartMin     = 2004;
constexpr int  kMenuPresetBase   = 2010; // 2011..2015
constexpr int  kMenuExit         = 2099;

struct AppState {
    HINSTANCE hInst = nullptr;
    HWND hwnd = nullptr;
    NOTIFYICONDATAW nid = {};
    TigleSound::AppConfig cfg = {};

    HBRUSH bgBrush = nullptr;
    HBRUSH cardBrush = nullptr;
    HFONT fontMain = nullptr;
    HFONT fontBold = nullptr;
    HFONT fontSmall = nullptr;

    HWND btnPower = nullptr;
    HWND cbPreset = nullptr;
    HWND btnInstall = nullptr;
    HWND btnResetEq = nullptr;
    HWND btnStartup = nullptr;
    HWND sliders[4] = {};
    HWND sliderVals[4] = {};
    HWND eqSliders[TigleSound::kEqBands] = {};
    HWND statusLbl = nullptr;
    bool syncing = false;
};

static AppState g_app;

void PrintHelp() {
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
        if (hOut && hOut != INVALID_HANDLE_VALUE) {
            const wchar_t* msg =
                L"\nTigleSound - Zero-CRT Windows APO Sound Booster\n"
                L"Usage: TigleSound.exe [--minimized | --install | --uninstall | --help]\n";
            char utf8[512];
            int bytes = WideCharToMultiByte(CP_UTF8, 0, msg, -1, utf8, sizeof(utf8), nullptr, nullptr);
            if (bytes > 1) {
                DWORD wr = 0;
                WriteFile(hOut, utf8, static_cast<DWORD>(bytes - 1), &wr, nullptr);
            }
        }
        FreeConsole();
    }
}

bool HasFlag(const wchar_t* cmdLine, const wchar_t* flag) {
    if (!cmdLine || !flag) return false;
    size_t flen = TigleSound::StrLen(flag);
    for (const wchar_t* p = cmdLine; *p; ++p) {
        size_t i = 0;
        while (i < flen && p[i]) {
            wchar_t ca = (p[i] >= L'A' && p[i] <= L'Z') ? static_cast<wchar_t>(p[i] + 32) : p[i];
            wchar_t cb = (flag[i] >= L'A' && flag[i] <= L'Z') ? static_cast<wchar_t>(flag[i] + 32) : flag[i];
            if (ca != cb) break;
            ++i;
        }
        if (i == flen && (p[i] == L'\0' || p[i] == L' ' || p[i] == L'\t')) return true;
    }
    return false;
}

void UpdateMacroLabels() {
    wchar_t buf[32];
    TigleSound::FormatInt(buf, 32, g_app.cfg.params.boostPct);
    TigleSound::StrCat(buf, 32, L"%");
    SetWindowTextW(g_app.sliderVals[0], buf);

    const int vals[3] = { g_app.cfg.params.dynamicPct, g_app.cfg.params.bassPct, g_app.cfg.params.clarityPct };
    for (int i = 0; i < 3; ++i) {
        TigleSound::FormatInt(buf, 32, vals[i]);
        TigleSound::StrCat(buf, 32, L"%");
        SetWindowTextW(g_app.sliderVals[1 + i], buf);
    }
}

void RefreshInstallStatus() {
    bool installed = TigleSound::IsApoRegistered();
    if (g_app.btnInstall) {
        SetWindowTextW(g_app.btnInstall, installed ? L"Uninstall Driver" : L"Install Driver");
        InvalidateRect(g_app.btnInstall, nullptr, TRUE);
    }
    if (g_app.statusLbl) {
        SetWindowTextW(g_app.statusLbl, installed
            ? L"APO Driver Installed (Active on Default Playback Device) | F1: Help"
            : L"APO Driver Not Installed — Click \"Install Driver\" (Admin) to activate");
    }
}

void SyncUiFromConfig() {
    if (!g_app.hwnd) return;
    g_app.syncing = true;

    SetWindowTextW(g_app.btnPower, g_app.cfg.params.enabled ? L"Power: ON" : L"Power: BYPASS");
    InvalidateRect(g_app.btnPower, nullptr, TRUE);

    if (g_app.btnStartup) {
        SetWindowTextW(g_app.btnStartup, TigleSound::IsRunAtStartup() ? L"Startup: ON" : L"Startup: OFF");
        InvalidateRect(g_app.btnStartup, nullptr, TRUE);
    }

    SendMessageW(g_app.cbPreset, CB_SETCURSEL, static_cast<WPARAM>(g_app.cfg.preset), 0);

    SendMessageW(g_app.sliders[0], TBM_SETPOS, TRUE, g_app.cfg.params.boostPct);
    SendMessageW(g_app.sliders[1], TBM_SETPOS, TRUE, g_app.cfg.params.dynamicPct);
    SendMessageW(g_app.sliders[2], TBM_SETPOS, TRUE, g_app.cfg.params.bassPct);
    SendMessageW(g_app.sliders[3], TBM_SETPOS, TRUE, g_app.cfg.params.clarityPct);

    for (int i = 0; i < TigleSound::kEqBands; ++i) {
        // Vertical trackbar: top is min, bottom is max -> invert (-12..+12)
        SendMessageW(g_app.eqSliders[i], TBM_SETPOS, TRUE, -g_app.cfg.params.eqDb[i]);
    }

    UpdateMacroLabels();
    g_app.syncing = false;
}

void CommitParams() {
    TigleSound::PublishParams(&g_app.cfg.params);
    TigleSound::SaveConfig(&g_app.cfg);
}

void EnableDarkMenus() {
    HMODULE hUx = GetModuleHandleW(L"uxtheme.dll");
    if (!hUx) hUx = LoadLibraryW(L"uxtheme.dll");
    if (hUx) {
        using FnSetPreferredAppMode = int(WINAPI*)(int);
        auto fn = reinterpret_cast<FnSetPreferredAppMode>(GetProcAddress(hUx, MAKEINTRESOURCEA(135)));
        if (fn) fn(2); // ForceDark
    }
}

void ShowTrayMenu(HWND hwnd) {
    HMENU menu = CreatePopupMenu();
    HMENU presetMenu = CreatePopupMenu();

    AppendMenuW(menu, MF_STRING, kMenuOpen, L"Open TigleSound");
    SetMenuDefaultItem(menu, kMenuOpen, FALSE);

    wchar_t boostLbl[64], pct[16];
    TigleSound::StrCopy(boostLbl, 64, L"Enable Boost (");
    TigleSound::FormatInt(pct, 16, g_app.cfg.params.boostPct);
    TigleSound::StrCat(boostLbl, 64, pct);
    TigleSound::StrCat(boostLbl, 64, L"%)");
    AppendMenuW(menu, MF_STRING | (g_app.cfg.params.enabled ? MF_CHECKED : 0), kMenuToggle, boostLbl);

    const wchar_t* presets[] = { L"Custom", L"General Boost", L"Music", L"Voice / Movie", L"Bass Heavy", L"Flat" };
    for (int i = 1; i <= 5; ++i) {
        UINT flags = MF_STRING | (g_app.cfg.preset == i ? MF_CHECKED : 0);
        AppendMenuW(presetMenu, flags, static_cast<UINT_PTR>(kMenuPresetBase + i), presets[i]);
    }
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(presetMenu), L"Presets");

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (TigleSound::IsRunAtStartup() ? MF_CHECKED : 0), kMenuStartup, L"Run at Windows Startup");
    AppendMenuW(menu, MF_STRING | (g_app.cfg.startMinimized ? MF_CHECKED : 0), kMenuStartMin, L"Start Minimized to Tray");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuExit, L"Exit");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, nullptr);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            g_app.hwnd = hwnd;
            BOOL dark = TRUE;
            DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));

            g_app.bgBrush = CreateSolidBrush(RGB(22, 24, 30));
            g_app.cardBrush = CreateSolidBrush(RGB(34, 38, 48));
            g_app.fontMain = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                         CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            g_app.fontBold = CreateFontW(-14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                         DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                         CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            g_app.fontSmall = CreateFontW(-11, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                          DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                          CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

            // Top controls
            g_app.btnPower = CreateWindowW(L"BUTTON", L"Power: ON", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                           14, 14, 118, 30, hwnd,
                                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdBtnPower)), g_app.hInst, nullptr);

            HWND lblPreset = CreateWindowW(L"STATIC", L"Preset:", WS_CHILD | WS_VISIBLE,
                                           144, 19, 48, 22, hwnd, nullptr, g_app.hInst, nullptr);
            SendMessageW(lblPreset, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontMain), TRUE);

            g_app.cbPreset = CreateWindowW(L"COMBOBOX", L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST,
                                           194, 15, 138, 180, hwnd,
                                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdComboPreset)), g_app.hInst, nullptr);
            SetWindowTheme(g_app.cbPreset, L"", L"");
            SendMessageW(g_app.cbPreset, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontMain), TRUE);
            const wchar_t* presets[] = { L"Custom", L"General Boost", L"Music", L"Voice / Movie", L"Bass Heavy", L"Flat" };
            for (const auto* p : presets) SendMessageW(g_app.cbPreset, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(p));

            g_app.btnInstall = CreateWindowW(L"BUTTON", L"Install Driver", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                             344, 14, 128, 30, hwnd,
                                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdBtnInstall)), g_app.hInst, nullptr);

            // Macro sliders
            const wchar_t* macroNames[4] = { L"Volume Boost", L"Dynamic Boost", L"Bass Boost", L"Clarity" };
            const int minV[4] = { 100, 0, 0, 0 };
            const int maxV[4] = { 400, 100, 100, 100 };
            for (int i = 0; i < 4; ++i) {
                int y = 60 + i * 34;
                HWND lbl = CreateWindowW(L"STATIC", macroNames[i], WS_CHILD | WS_VISIBLE,
                                         14, y + 3, 102, 22, hwnd, nullptr, g_app.hInst, nullptr);
                SendMessageW(lbl, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontMain), TRUE);

                g_app.sliders[i] = CreateWindowW(TRACKBAR_CLASSW, L"",
                                                 WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS,
                                                 120, y, 294, 26, hwnd,
                                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdSliderBoost + i)),
                                                 g_app.hInst, nullptr);
                SetWindowTheme(g_app.sliders[i], L"", L"");
                SendMessageW(g_app.sliders[i], TBM_SETRANGE, TRUE, MAKELPARAM(minV[i], maxV[i]));

                g_app.sliderVals[i] = CreateWindowW(L"STATIC", L"100%", WS_CHILD | WS_VISIBLE | SS_RIGHT,
                                                    420, y + 3, 52, 22, hwnd,
                                                    reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdValBase + i)),
                                                    g_app.hInst, nullptr);
                SendMessageW(g_app.sliderVals[i], WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontBold), TRUE);
            }

            // 10-Band EQ header + Startup + Reset button
            HWND lblEq = CreateWindowW(L"STATIC", L"10-Band Equalizer (-12 dB to +12 dB)", WS_CHILD | WS_VISIBLE,
                                       14, 204, 268, 20, hwnd, nullptr, g_app.hInst, nullptr);
            SendMessageW(lblEq, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontBold), TRUE);

            g_app.btnStartup = CreateWindowW(L"BUTTON", L"Startup: OFF", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                             290, 200, 88, 24, hwnd,
                                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdBtnStartup)), g_app.hInst, nullptr);

            g_app.btnResetEq = CreateWindowW(L"BUTTON", L"Reset EQ", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                             384, 200, 88, 24, hwnd,
                                             reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdBtnResetEq)), g_app.hInst, nullptr);

            const wchar_t* bandNames[10] = { L"31", L"62", L"125", L"250", L"500", L"1k", L"2k", L"4k", L"8k", L"16k" };
            for (int i = 0; i < TigleSound::kEqBands; ++i) {
                int x = 18 + i * 45;
                g_app.eqSliders[i] = CreateWindowW(TRACKBAR_CLASSW, L"",
                                                   WS_CHILD | WS_VISIBLE | TBS_VERT | TBS_NOTICKS,
                                                   x + 6, 230, 28, 122, hwnd,
                                                   reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdEqBase + i)),
                                                   g_app.hInst, nullptr);
                SetWindowTheme(g_app.eqSliders[i], L"", L"");
                SendMessageW(g_app.eqSliders[i], TBM_SETRANGE, TRUE, MAKELPARAM(-12, 12));

                HWND bl = CreateWindowW(L"STATIC", bandNames[i], WS_CHILD | WS_VISIBLE | SS_CENTER,
                                        x, 354, 40, 18, hwnd, nullptr, g_app.hInst, nullptr);
                SendMessageW(bl, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontSmall), TRUE);
            }

            g_app.statusLbl = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE,
                                            14, 384, 458, 20, hwnd,
                                            reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdStatusLbl)),
                                            g_app.hInst, nullptr);
            SendMessageW(g_app.statusLbl, WM_SETFONT, reinterpret_cast<WPARAM>(g_app.fontSmall), TRUE);

            SyncUiFromConfig();
            RefreshInstallStatus();
            return 0;
        }

        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, RGB(235, 238, 245));
            bool isBox = (msg != WM_CTLCOLORSTATIC);
            SetBkColor(hdc, isBox ? RGB(34, 38, 48) : RGB(22, 24, 30));
            return reinterpret_cast<LRESULT>(isBox ? g_app.cardBrush : g_app.bgBrush);
        }

        case WM_ERASEBKGND: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            RECT rc;
            GetClientRect(hwnd, &rc);
            FillRect(hdc, &rc, g_app.bgBrush);
            return 1;
        }

        case WM_DRAWITEM: {
            DRAWITEMSTRUCT* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
            if (!dis) break;
            int id = static_cast<int>(dis->CtlID);
            bool pressed = (dis->itemState & ODS_SELECTED) != 0;

            COLORREF bg = RGB(42, 46, 58);
            COLORREF border = RGB(76, 82, 100);
            if (id == kIdBtnPower) {
                bg = g_app.cfg.params.enabled
                    ? (pressed ? RGB(20, 130, 185) : RGB(32, 160, 220))
                    : (pressed ? RGB(68, 70, 82) : RGB(52, 54, 66));
                border = g_app.cfg.params.enabled ? RGB(80, 195, 250) : RGB(90, 92, 105);
            } else if (id == kIdBtnStartup) {
                bool on = TigleSound::IsRunAtStartup();
                bg = on
                    ? (pressed ? RGB(20, 110, 160) : RGB(28, 125, 175))
                    : (pressed ? RGB(58, 64, 80) : RGB(42, 46, 58));
                border = on ? RGB(70, 175, 225) : RGB(76, 82, 100);
            } else if (pressed) {
                bg = RGB(58, 64, 80);
            }

            HBRUSH br = CreateSolidBrush(bg);
            FillRect(dis->hDC, &dis->rcItem, br);
            DeleteObject(br);
            HPEN pen = CreatePen(PS_SOLID, 1, border);
            HPEN oldP = static_cast<HPEN>(SelectObject(dis->hDC, pen));
            HBRUSH oldB = static_cast<HBRUSH>(SelectObject(dis->hDC, GetStockObject(NULL_BRUSH)));
            Rectangle(dis->hDC, dis->rcItem.left, dis->rcItem.top, dis->rcItem.right, dis->rcItem.bottom);
            SelectObject(dis->hDC, oldP);
            SelectObject(dis->hDC, oldB);
            DeleteObject(pen);

            wchar_t txt[64];
            GetWindowTextW(dis->hwndItem, txt, 64);
            SetBkMode(dis->hDC, TRANSPARENT);
            SetTextColor(dis->hDC, RGB(245, 248, 252));
            HFONT oldF = static_cast<HFONT>(SelectObject(dis->hDC, g_app.fontMain));
            DrawTextW(dis->hDC, txt, -1, &dis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dis->hDC, oldF);
            return TRUE;
        }

        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);

            if (id == kIdBtnPower) {
                g_app.cfg.params.enabled = g_app.cfg.params.enabled ? 0 : 1;
                SyncUiFromConfig();
                CommitParams();
                return 0;
            }
            if (id == kIdComboPreset && code == CBN_SELCHANGE) {
                int sel = static_cast<int>(SendMessageW(g_app.cbPreset, CB_GETCURSEL, 0, 0));
                if (sel > 0 && sel <= 5) {
                    TigleSound::ApplyPreset(&g_app.cfg, sel);
                    SyncUiFromConfig();
                    CommitParams();
                }
                return 0;
            }
            if (id == kIdBtnStartup) {
                TigleSound::SetRunAtStartup(!TigleSound::IsRunAtStartup());
                SyncUiFromConfig();
                return 0;
            }
            if (id == kIdBtnResetEq) {
                for (int i = 0; i < TigleSound::kEqBands; ++i) g_app.cfg.params.eqDb[i] = 0;
                g_app.cfg.preset = 0;
                SyncUiFromConfig();
                CommitParams();
                return 0;
            }
            if (id == kIdBtnInstall) {
                bool installed = TigleSound::IsApoRegistered();
                wchar_t exe[MAX_PATH];
                GetModuleFileNameW(nullptr, exe, MAX_PATH);
                SHELLEXECUTEINFOW sei = {};
                sei.cbSize = sizeof(sei);
                sei.fMask = SEE_MASK_NOCLOSEPROCESS;
                sei.hwnd = hwnd;
                sei.lpVerb = L"runas";
                sei.lpFile = exe;
                sei.lpParameters = installed ? L"--uninstall" : L"--install";
                sei.nShow = SW_HIDE;
                if (ShellExecuteExW(&sei) && sei.hProcess) {
                    WaitForSingleObject(sei.hProcess, 20000);
                    CloseHandle(sei.hProcess);
                    RefreshInstallStatus();
                }
                return 0;
            }

            // Tray menu commands
            if (id == kMenuOpen) {
                ShowWindow(hwnd, SW_SHOWNORMAL);
                SetForegroundWindow(hwnd);
                return 0;
            }
            if (id == kMenuToggle) {
                g_app.cfg.params.enabled = g_app.cfg.params.enabled ? 0 : 1;
                SyncUiFromConfig();
                CommitParams();
                return 0;
            }
            if (id == kMenuStartup) {
                TigleSound::SetRunAtStartup(!TigleSound::IsRunAtStartup());
                SyncUiFromConfig();
                return 0;
            }
            if (id == kMenuStartMin) {
                g_app.cfg.startMinimized = g_app.cfg.startMinimized ? 0 : 1;
                TigleSound::SaveConfig(&g_app.cfg);
                return 0;
            }
            if (id > kMenuPresetBase && id <= kMenuPresetBase + 5) {
                TigleSound::ApplyPreset(&g_app.cfg, id - kMenuPresetBase);
                SyncUiFromConfig();
                CommitParams();
                return 0;
            }
            if (id == kMenuExit) {
                DestroyWindow(hwnd);
                return 0;
            }
            return 0;
        }

        case WM_HSCROLL:
        case WM_VSCROLL: {
            if (g_app.syncing) return 0;
            g_app.cfg.params.boostPct   = static_cast<int>(SendMessageW(g_app.sliders[0], TBM_GETPOS, 0, 0));
            g_app.cfg.params.dynamicPct = static_cast<int>(SendMessageW(g_app.sliders[1], TBM_GETPOS, 0, 0));
            g_app.cfg.params.bassPct    = static_cast<int>(SendMessageW(g_app.sliders[2], TBM_GETPOS, 0, 0));
            g_app.cfg.params.clarityPct = static_cast<int>(SendMessageW(g_app.sliders[3], TBM_GETPOS, 0, 0));
            for (int i = 0; i < TigleSound::kEqBands; ++i) {
                g_app.cfg.params.eqDb[i] = -static_cast<int>(SendMessageW(g_app.eqSliders[i], TBM_GETPOS, 0, 0));
            }
            g_app.cfg.preset = 0;
            SendMessageW(g_app.cbPreset, CB_SETCURSEL, 0, 0);
            UpdateMacroLabels();
            CommitParams();
            return 0;
        }

        case WM_KEYDOWN:
            if (wParam == VK_F1) {
                MessageBoxW(hwnd,
                    L"TigleSound — Zero-CRT Sound Booster\n\n"
                    L"1. Click 'Install Driver' once (Admin) to hook into your default playback device.\n"
                    L"2. Adjust Volume Boost (up to 400%), Dynamic Boost, Bass, Clarity, and 10-Band EQ.\n"
                    L"3. Built-in brickwall limiter prevents clipping/distortion.\n"
                    L"4. Closing this window keeps TigleSound running in the system tray.",
                    L"TigleSound Help", MB_OK | MB_ICONINFORMATION);
                return 0;
            }
            return 0;

        case WM_TRAYICON:
            if (lParam == WM_LBUTTONDBLCLK) {
                ShowWindow(hwnd, IsWindowVisible(hwnd) ? SW_HIDE : SW_SHOWNORMAL);
                if (IsWindowVisible(hwnd)) SetForegroundWindow(hwnd);
            } else if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                ShowTrayMenu(hwnd);
            }
            return 0;

        case WM_SYSCOMMAND:
            if ((wParam & 0xFFF0) == SC_MINIMIZE) {
                ShowWindow(hwnd, SW_HIDE);
                return 0;
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);

        case WM_CLOSE:
            ShowWindow(hwnd, SW_HIDE);
            return 0;

        case WM_DESTROY:
            Shell_NotifyIconW(NIM_DELETE, &g_app.nid);
            if (g_app.bgBrush) DeleteObject(g_app.bgBrush);
            if (g_app.cardBrush) DeleteObject(g_app.cardBrush);
            if (g_app.fontMain) DeleteObject(g_app.fontMain);
            if (g_app.fontBold) DeleteObject(g_app.fontBold);
            if (g_app.fontSmall) DeleteObject(g_app.fontSmall);
            PostQuitMessage(0);
            return 0;

        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR cmdLine, int) {
    if (HasFlag(cmdLine, L"--help") || HasFlag(cmdLine, L"-h")) {
        PrintHelp();
        return 0;
    }

    if (HasFlag(cmdLine, L"--install")) {
        wchar_t msg[256] = {};
        bool ok = TigleSound::InstallApo(msg, 256);
        return ok ? 0 : 1;
    }
    if (HasFlag(cmdLine, L"--uninstall")) {
        wchar_t msg[256] = {};
        bool ok = TigleSound::UninstallApo(msg, 256);
        return ok ? 0 : 1;
    }

    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\TigleSoundMutex");
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(L"TigleSoundWindow", nullptr);
        if (existing) {
            ShowWindow(existing, SW_SHOWNORMAL);
            SetForegroundWindow(existing);
        }
        CloseHandle(hMutex);
        return 0;
    }

    g_app.hInst = hInst;
    EnableDarkMenus();
    TigleSound::LoadConfig(&g_app.cfg);
    TigleSound::PublishParams(&g_app.cfg.params);

    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInst;
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"TigleSoundWindow";
    RegisterClassExW(&wc);

    RECT wr = { 0, 0, 486, 412 };
    AdjustWindowRectEx(&wr, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, FALSE, 0);

    g_app.hwnd = CreateWindowExW(
        0, L"TigleSoundWindow", L"TigleSound",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top,
        nullptr, nullptr, hInst, nullptr);

    g_app.nid.cbSize = sizeof(g_app.nid);
    g_app.nid.hWnd = g_app.hwnd;
    g_app.nid.uID = 1;
    g_app.nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_app.nid.uCallbackMessage = WM_TRAYICON;
    g_app.nid.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(101));
    TigleSound::StrCopy(g_app.nid.szTip, 128, L"TigleSound Audio Booster");
    Shell_NotifyIconW(NIM_ADD, &g_app.nid);

    if (!HasFlag(cmdLine, L"--minimized") && !g_app.cfg.startMinimized) {
        ShowWindow(g_app.hwnd, SW_SHOWNORMAL);
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (hMutex) CloseHandle(hMutex);
    return 0;
}

extern "C" void WINAPI wWinMainCRTStartup() {
    UINT code = static_cast<UINT>(wWinMain(GetModuleHandleW(nullptr), nullptr, GetCommandLineW(), SW_SHOWDEFAULT));
    ExitProcess(code);
}

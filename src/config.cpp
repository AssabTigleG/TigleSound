#include "config.hpp"
#include "strutil.hpp"

namespace TigleSound {

namespace {

HANDLE g_hFile = INVALID_HANDLE_VALUE;
HANDLE g_hMap = nullptr;
SoundParams* g_view = nullptr;

int GetIniInt(const wchar_t* key, int defVal, const wchar_t* ini) {
    wchar_t buf[32], defStr[32];
    FormatInt(defStr, 32, defVal);
    GetPrivateProfileStringW(L"Settings", key, defStr, buf, 32, ini);
    int sign = 1;
    size_t i = 0;
    if (buf[0] == L'-') { sign = -1; i = 1; }
    int val = 0;
    bool any = false;
    while (buf[i] >= L'0' && buf[i] <= L'9') {
        val = val * 10 + (buf[i] - L'0');
        any = true;
        ++i;
    }
    return any ? (val * sign) : defVal;
}

} // namespace

void GetIniPath(wchar_t* outPath, size_t cap) {
    GetModuleFileNameW(nullptr, outPath, static_cast<DWORD>(cap));
    size_t len = StrLen(outPath);
    while (len > 0 && outPath[len - 1] != L'\\' && outPath[len - 1] != L'/') {
        --len;
    }
    outPath[len] = L'\0';
    StrCat(outPath, cap, L"TigleSound.ini");
}

void LoadConfig(AppConfig* cfg) {
    if (!cfg) return;
    SetDefaultParams(&cfg->params);
    cfg->preset = 1;

    wchar_t ini[MAX_PATH];
    GetIniPath(ini, MAX_PATH);

    cfg->params.enabled    = GetIniInt(L"Enabled", 1, ini);
    cfg->params.boostPct   = GetIniInt(L"BoostPct", 150, ini);
    cfg->params.dynamicPct = GetIniInt(L"DynamicPct", 40, ini);
    cfg->params.bassPct    = GetIniInt(L"BassPct", 25, ini);
    cfg->params.clarityPct = GetIniInt(L"ClarityPct", 30, ini);
    cfg->preset            = GetIniInt(L"Preset", 1, ini);
    cfg->startMinimized    = GetIniInt(L"StartMinimized", 0, ini);

    for (int i = 0; i < kEqBands; ++i) {
        wchar_t key[16], idx[16];
        FormatUint(idx, 16, static_cast<unsigned int>(i));
        StrCopy(key, 16, L"Eq");
        StrCat(key, 16, idx);
        cfg->params.eqDb[i] = GetIniInt(key, 0, ini);
    }
}

void SaveConfig(const AppConfig* cfg) {
    if (!cfg) return;
    wchar_t ini[MAX_PATH], buf[32];
    GetIniPath(ini, MAX_PATH);

    FormatInt(buf, 32, cfg->params.enabled);    WritePrivateProfileStringW(L"Settings", L"Enabled", buf, ini);
    FormatInt(buf, 32, cfg->params.boostPct);   WritePrivateProfileStringW(L"Settings", L"BoostPct", buf, ini);
    FormatInt(buf, 32, cfg->params.dynamicPct); WritePrivateProfileStringW(L"Settings", L"DynamicPct", buf, ini);
    FormatInt(buf, 32, cfg->params.bassPct);    WritePrivateProfileStringW(L"Settings", L"BassPct", buf, ini);
    FormatInt(buf, 32, cfg->params.clarityPct); WritePrivateProfileStringW(L"Settings", L"ClarityPct", buf, ini);
    FormatInt(buf, 32, cfg->preset);            WritePrivateProfileStringW(L"Settings", L"Preset", buf, ini);
    FormatInt(buf, 32, cfg->startMinimized);    WritePrivateProfileStringW(L"Settings", L"StartMinimized", buf, ini);

    for (int i = 0; i < kEqBands; ++i) {
        wchar_t key[16], idx[16];
        FormatUint(idx, 16, static_cast<unsigned int>(i));
        StrCopy(key, 16, L"Eq");
        StrCat(key, 16, idx);
        FormatInt(buf, 32, cfg->params.eqDb[i]);
        WritePrivateProfileStringW(L"Settings", key, buf, ini);
    }
}

void ApplyPreset(AppConfig* cfg, int preset) {
    if (!cfg) return;
    cfg->preset = preset;
    // 0: Custom, 1: General Boost, 2: Music, 3: Voice / Movie, 4: Bass Heavy, 5: Flat
    if (preset == 1) {
        cfg->params.boostPct = 160; cfg->params.dynamicPct = 45; cfg->params.bassPct = 25; cfg->params.clarityPct = 35;
        int eq[10] = { 1, 2, 1, 0, 0, 1, 2, 2, 2, 1 };
        for (int i = 0; i < 10; ++i) cfg->params.eqDb[i] = eq[i];
    } else if (preset == 2) {
        cfg->params.boostPct = 150; cfg->params.dynamicPct = 30; cfg->params.bassPct = 40; cfg->params.clarityPct = 45;
        int eq[10] = { 3, 3, 2, 0, -1, 0, 2, 3, 4, 3 };
        for (int i = 0; i < 10; ++i) cfg->params.eqDb[i] = eq[i];
    } else if (preset == 3) {
        cfg->params.boostPct = 200; cfg->params.dynamicPct = 70; cfg->params.bassPct = 10; cfg->params.clarityPct = 55;
        int eq[10] = { -2, -1, 0, 2, 4, 5, 4, 3, 1, 0 };
        for (int i = 0; i < 10; ++i) cfg->params.eqDb[i] = eq[i];
    } else if (preset == 4) {
        cfg->params.boostPct = 175; cfg->params.dynamicPct = 40; cfg->params.bassPct = 75; cfg->params.clarityPct = 25;
        int eq[10] = { 6, 5, 4, 2, 0, 0, 1, 2, 2, 1 };
        for (int i = 0; i < 10; ++i) cfg->params.eqDb[i] = eq[i];
    } else if (preset == 5) {
        cfg->params.boostPct = 100; cfg->params.dynamicPct = 0; cfg->params.bassPct = 0; cfg->params.clarityPct = 0;
        for (int i = 0; i < 10; ++i) cfg->params.eqDb[i] = 0;
    }
}

void PublishParams(SoundParams* p) {
    if (!p) return;
    p->magic = kParamsMagic;
    LONG nextVer = p->version + 1;
    if (nextVer <= 0) nextVer = 1;
    p->version = nextVer;

    if (!g_view) {
        CreateDirectoryW(kSharedDir, nullptr);
        g_hFile = CreateFileW(kSharedFile, GENERIC_READ | GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (g_hFile != INVALID_HANDLE_VALUE) {
            DWORD sz = GetFileSize(g_hFile, nullptr);
            if (sz < sizeof(SoundParams)) {
                DWORD wr = 0;
                WriteFile(g_hFile, p, sizeof(SoundParams), &wr, nullptr);
            }
            g_hMap = CreateFileMappingW(g_hFile, nullptr, PAGE_READWRITE, 0, sizeof(SoundParams), nullptr);
            if (g_hMap) {
                g_view = static_cast<SoundParams*>(
                    MapViewOfFile(g_hMap, FILE_MAP_WRITE, 0, 0, sizeof(SoundParams)));
            }
        }
    }

    if (g_view) {
        memcpy(g_view, p, sizeof(SoundParams));
        InterlockedExchange(&g_view->version, nextVer);
    }
}

bool IsRunAtStartup() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                      0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    wchar_t val[MAX_PATH] = {};
    DWORD sz = sizeof(val);
    DWORD type = 0;
    LONG res = RegQueryValueExW(hKey, L"TigleSound", nullptr, &type,
                                reinterpret_cast<BYTE*>(val), &sz);
    RegCloseKey(hKey);
    return res == ERROR_SUCCESS;
}

void SetRunAtStartup(bool enable) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                      0, KEY_WRITE, &hKey) != ERROR_SUCCESS) {
        return;
    }
    if (enable) {
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        wchar_t cmd[MAX_PATH + 16];
        StrCopy(cmd, MAX_PATH + 16, L"\"");
        StrCat(cmd, MAX_PATH + 16, exe);
        StrCat(cmd, MAX_PATH + 16, L"\" --minimized");
        DWORD bytes = static_cast<DWORD>((StrLen(cmd) + 1) * sizeof(wchar_t));
        RegSetValueExW(hKey, L"TigleSound", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(cmd), bytes);
    } else {
        RegDeleteValueW(hKey, L"TigleSound");
    }
    RegCloseKey(hKey);
}

} // namespace TigleSound

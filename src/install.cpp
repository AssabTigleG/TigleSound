#include "install.hpp"
#include "shared.hpp"
#include "strutil.hpp"
#include <objbase.h>
#include <mmdeviceapi.h>
#include <aclapi.h>

namespace TigleSound {

namespace {

constexpr GUID kCLSID_MMDeviceEnumerator = { 0xBCDE0395, 0xE52F, 0x467C, { 0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E } };
constexpr GUID kIID_IMMDeviceEnumerator  = { 0xA95664D2, 0x9614, 0x4F35, { 0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6 } };

void RestartAudioService() {
    SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!scm) return;
    SC_HANDLE svc = OpenServiceW(scm, L"Audiosrv", SERVICE_STOP | SERVICE_START | SERVICE_QUERY_STATUS);
    if (svc) {
        SERVICE_STATUS_PROCESS ssp = {};
        DWORD needed = 0;
        if (ControlService(svc, SERVICE_CONTROL_STOP, reinterpret_cast<LPSERVICE_STATUS>(&ssp))) {
            for (int i = 0; i < 40; ++i) {
                if (!QueryServiceStatusEx(svc, SC_STATUS_PROCESS_INFO, reinterpret_cast<LPBYTE>(&ssp), sizeof(ssp), &needed)) break;
                if (ssp.dwCurrentState == SERVICE_STOPPED) break;
                Sleep(150);
            }
        }
        StartServiceW(svc, 0, nullptr);
        for (int i = 0; i < 40; ++i) {
            if (!QueryServiceStatusEx(svc, SC_STATUS_PROCESS_INFO, reinterpret_cast<LPBYTE>(&ssp), sizeof(ssp), &needed)) break;
            if (ssp.dwCurrentState == SERVICE_RUNNING) break;
            Sleep(150);
        }
        CloseServiceHandle(svc);
    }
    CloseServiceHandle(scm);
}

void RunHidden(const wchar_t* cmdLine) {
    wchar_t buf[1024];
    StrCopy(buf, 1024, cmdLine);
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi = {};
    if (CreateProcessW(nullptr, buf, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 15000);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}

bool EnablePrivilege(const wchar_t* priv) {
    HANDLE hTok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hTok)) return false;
    LUID luid = {};
    bool ok = false;
    if (LookupPrivilegeValueW(nullptr, priv, &luid)) {
        TOKEN_PRIVILEGES tp = {};
        tp.PrivilegeCount = 1;
        tp.Privileges[0].Luid = luid;
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        ok = AdjustTokenPrivileges(hTok, FALSE, &tp, sizeof(tp), nullptr, nullptr) != FALSE;
    }
    CloseHandle(hTok);
    return ok;
}

bool TakeOwnershipAndGrantAdmin(const wchar_t* regPath) {
    EnablePrivilege(L"SeTakeOwnershipPrivilege");
    EnablePrivilege(L"SeSecurityPrivilege");

    SID_IDENTIFIER_AUTHORITY ntAuth = SECURITY_NT_AUTHORITY;
    PSID adminSid = nullptr;
    if (!AllocateAndInitializeSid(&ntAuth, 2, SECURITY_BUILTIN_DOMAIN_RID,
                                  DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &adminSid)) {
        return false;
    }

    wchar_t objName[512];
    StrCopy(objName, 512, L"MACHINE\\");
    StrCat(objName, 512, regPath);

    SetNamedSecurityInfoW(objName, SE_REGISTRY_KEY, OWNER_SECURITY_INFORMATION, adminSid, nullptr, nullptr, nullptr);

    EXPLICIT_ACCESSW ea = {};
    ea.grfAccessPermissions = KEY_ALL_ACCESS;
    ea.grfAccessMode = SET_ACCESS;
    ea.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
    ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    ea.Trustee.TrusteeType = TRUSTEE_IS_GROUP;
    ea.Trustee.ptstrName = reinterpret_cast<LPWSTR>(adminSid);

    PACL oldDacl = nullptr;
    PSECURITY_DESCRIPTOR pSd = nullptr;
    GetNamedSecurityInfoW(objName, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION, nullptr, nullptr, &oldDacl, nullptr, &pSd);

    PACL newDacl = nullptr;
    if (SetEntriesInAclW(1, &ea, oldDacl, &newDacl) == ERROR_SUCCESS) {
        SetNamedSecurityInfoW(objName, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION, nullptr, nullptr, newDacl, nullptr);
        LocalFree(newDacl);
    }
    if (pSd) LocalFree(pSd);
    FreeSid(adminSid);
    return true;
}

bool GetDefaultEndpointGuid(wchar_t* outGuid, size_t cap) {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    bool didInit = SUCCEEDED(hr);
    IMMDeviceEnumerator* pEnum = nullptr;
    bool ok = false;

    if (SUCCEEDED(CoCreateInstance(kCLSID_MMDeviceEnumerator, nullptr, CLSCTX_ALL,
                                   kIID_IMMDeviceEnumerator, reinterpret_cast<void**>(&pEnum))) && pEnum) {
        IMMDevice* pDev = nullptr;
        if (SUCCEEDED(pEnum->GetDefaultAudioEndpoint(eRender, eMultimedia, &pDev)) && pDev) {
            LPWSTR id = nullptr;
            if (SUCCEEDED(pDev->GetId(&id)) && id) {
                // Format is "{0.0.0.00000000}.{guid}" -> take last '{...}'
                const wchar_t* lastBrace = nullptr;
                for (const wchar_t* p = id; *p; ++p) {
                    if (*p == L'{') lastBrace = p;
                }
                if (lastBrace) {
                    StrCopy(outGuid, cap, lastBrace);
                    ok = true;
                }
                CoTaskMemFree(id);
            }
            pDev->Release();
        }
        pEnum->Release();
    }
    if (didInit) CoUninitialize();
    return ok;
}

void GetApoDllPath(wchar_t* outPath, size_t cap) {
    GetModuleFileNameW(nullptr, outPath, static_cast<DWORD>(cap));
    size_t len = StrLen(outPath);
    while (len > 0 && outPath[len - 1] != L'\\' && outPath[len - 1] != L'/') --len;
    outPath[len] = L'\0';
    StrCat(outPath, cap, L"TigleSoundAPO.dll");
}

} // namespace

bool IsApoRegistered() {
    wchar_t key[256];
    StrCopy(key, 256, L"SOFTWARE\\Classes\\AudioEngine\\AudioProcessingObjects\\");
    StrCat(key, 256, kClsidStr);
    HKEY h = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, key, 0, KEY_READ, &h) != ERROR_SUCCESS) return false;
    RegCloseKey(h);
    return true;
}

bool InstallApo(wchar_t* outMsg, size_t cap) {
    wchar_t dllPath[MAX_PATH];
    GetApoDllPath(dllPath, MAX_PATH);
    if (GetFileAttributesW(dllPath) == INVALID_FILE_ATTRIBUTES) {
        if (outMsg) StrCopy(outMsg, cap, L"Missing TigleSoundAPO.dll next to TigleSound.exe.");
        return false;
    }

    // Grant read/execute on DLL to ALL APPLICATION PACKAGES & LOCAL SERVICE
    wchar_t cmd[1024];
    StrCopy(cmd, 1024, L"icacls \"");
    StrCat(cmd, 1024, dllPath);
    StrCat(cmd, 1024, L"\" /grant *S-1-15-2-1:RX /grant *S-1-5-19:RX /Q");
    RunHidden(cmd);

    // Ensure shared ProgramData folder is writable by Users and readable by LOCAL SERVICE
    CreateDirectoryW(kSharedDir, nullptr);
    StrCopy(cmd, 1024, L"icacls \"");
    StrCat(cmd, 1024, kSharedDir);
    StrCat(cmd, 1024, L"\" /grant *S-1-1-0:(OI)(CI)M /Q");
    RunHidden(cmd);

    // Register COM + APO keys via DllRegisterServer
    HMODULE hDll = LoadLibraryW(dllPath);
    if (!hDll) {
        if (outMsg) StrCopy(outMsg, cap, L"Failed to load TigleSoundAPO.dll.");
        return false;
    }
    using RegFn = HRESULT(__stdcall*)();
    auto fn = reinterpret_cast<RegFn>(GetProcAddress(hDll, "DllRegisterServer"));
    HRESULT hr = fn ? fn() : E_FAIL;
    FreeLibrary(hDll);
    if (FAILED(hr)) {
        if (outMsg) StrCopy(outMsg, cap, L"DllRegisterServer failed (run as Administrator).");
        return false;
    }

    wchar_t epGuid[128] = {};
    if (!GetDefaultEndpointGuid(epGuid, 128)) {
        if (outMsg) StrCopy(outMsg, cap, L"No default playback audio endpoint found.");
        return false;
    }

    wchar_t fxKey[512];
    StrCopy(fxKey, 512, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\MMDevices\\Audio\\Render\\");
    StrCat(fxKey, 512, epGuid);
    StrCat(fxKey, 512, L"\\FxProperties");

    TakeOwnershipAndGrantAdmin(fxKey);

    HKEY hFx = nullptr;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, fxKey, 0, nullptr, 0, KEY_READ | KEY_WRITE, nullptr, &hFx, nullptr) != ERROR_SUCCESS) {
        if (outMsg) StrCopy(outMsg, cap, L"Failed to open endpoint FxProperties (run as Administrator).");
        return false;
    }

    const wchar_t* prop2 = L"{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},2";
    const wchar_t* prop7 = L"{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},7";
    const wchar_t* mode7 = L"{d3993a3f-99c2-4402-b5ec-a92a0367664b},7";
    const wchar_t* defaultModeMulti = L"{C18E2F7E-933D-4965-B7D1-1EEF228D2AF3}\0";

    wchar_t cur[256] = {};
    DWORD sz = sizeof(cur);
    if (RegQueryValueExW(hFx, prop2, nullptr, nullptr, reinterpret_cast<BYTE*>(cur), &sz) == ERROR_SUCCESS) {
        if (lstrcmpiW(cur, kClsidStr) != 0) {
            RegSetValueExW(hFx, L"TigleSound_Backup2", 0, REG_SZ, reinterpret_cast<const BYTE*>(cur), sz);
        }
    }
    sz = sizeof(cur);
    if (RegQueryValueExW(hFx, prop7, nullptr, nullptr, reinterpret_cast<BYTE*>(cur), &sz) == ERROR_SUCCESS) {
        if (lstrcmpiW(cur, kClsidStr) != 0) {
            RegSetValueExW(hFx, L"TigleSound_Backup7", 0, REG_SZ, reinterpret_cast<const BYTE*>(cur), sz);
        }
    }
    sz = sizeof(cur);
    DWORD type = 0;
    if (RegQueryValueExW(hFx, mode7, nullptr, &type, reinterpret_cast<BYTE*>(cur), &sz) == ERROR_SUCCESS) {
        if (RegQueryValueExW(hFx, L"TigleSound_BackupMode7", nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
            RegSetValueExW(hFx, L"TigleSound_BackupMode7", 0, type, reinterpret_cast<const BYTE*>(cur), sz);
        }
    }

    DWORD clsidBytes = static_cast<DWORD>((StrLen(kClsidStr) + 1) * sizeof(wchar_t));
    RegSetValueExW(hFx, prop2, 0, REG_SZ, reinterpret_cast<const BYTE*>(kClsidStr), clsidBytes);
    RegSetValueExW(hFx, prop7, 0, REG_SZ, reinterpret_cast<const BYTE*>(kClsidStr), clsidBytes);
    // REG_MULTI_SZ requires double-null terminator: 38 chars + 2 nulls = 40 wchar_t
    DWORD modeBytes = static_cast<DWORD>((StrLen(defaultModeMulti) + 2) * sizeof(wchar_t));
    RegSetValueExW(hFx, mode7, 0, REG_MULTI_SZ, reinterpret_cast<const BYTE*>(defaultModeMulti), modeBytes);
    RegCloseKey(hFx);

    // Restart Windows Audio service so audiodg.exe loads TigleSoundAPO.dll
    RestartAudioService();

    if (outMsg) StrCopy(outMsg, cap, L"TigleSound APO installed on default playback device.");
    return true;
}

bool UninstallApo(wchar_t* outMsg, size_t cap) {
    wchar_t epGuid[128] = {};
    if (GetDefaultEndpointGuid(epGuid, 128)) {
        wchar_t fxKey[512];
        StrCopy(fxKey, 512, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\MMDevices\\Audio\\Render\\");
        StrCat(fxKey, 512, epGuid);
        StrCat(fxKey, 512, L"\\FxProperties");
        TakeOwnershipAndGrantAdmin(fxKey);

        HKEY hFx = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, fxKey, 0, KEY_READ | KEY_WRITE, &hFx) == ERROR_SUCCESS) {
            const wchar_t* prop2 = L"{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},2";
            const wchar_t* prop7 = L"{d04e05a6-594b-4fb6-a80d-01af5eed7d1d},7";
            const wchar_t* mode7 = L"{d3993a3f-99c2-4402-b5ec-a92a0367664b},7";
            wchar_t bak[256] = {};
            DWORD sz = sizeof(bak);
            if (RegQueryValueExW(hFx, L"TigleSound_Backup2", nullptr, nullptr, reinterpret_cast<BYTE*>(bak), &sz) == ERROR_SUCCESS) {
                RegSetValueExW(hFx, prop2, 0, REG_SZ, reinterpret_cast<const BYTE*>(bak), sz);
                RegDeleteValueW(hFx, L"TigleSound_Backup2");
            } else {
                RegDeleteValueW(hFx, prop2);
            }
            sz = sizeof(bak);
            if (RegQueryValueExW(hFx, L"TigleSound_Backup7", nullptr, nullptr, reinterpret_cast<BYTE*>(bak), &sz) == ERROR_SUCCESS) {
                RegSetValueExW(hFx, prop7, 0, REG_SZ, reinterpret_cast<const BYTE*>(bak), sz);
                RegDeleteValueW(hFx, L"TigleSound_Backup7");
            } else {
                RegDeleteValueW(hFx, prop7);
            }
            sz = sizeof(bak);
            DWORD type = 0;
            if (RegQueryValueExW(hFx, L"TigleSound_BackupMode7", nullptr, &type, reinterpret_cast<BYTE*>(bak), &sz) == ERROR_SUCCESS) {
                RegSetValueExW(hFx, mode7, 0, type, reinterpret_cast<const BYTE*>(bak), sz);
                RegDeleteValueW(hFx, L"TigleSound_BackupMode7");
            } else {
                RegDeleteValueW(hFx, mode7);
            }
            RegCloseKey(hFx);
        }
    }

    wchar_t dllPath[MAX_PATH];
    GetApoDllPath(dllPath, MAX_PATH);
    HMODULE hDll = LoadLibraryW(dllPath);
    if (hDll) {
        using RegFn = HRESULT(__stdcall*)();
        auto fn = reinterpret_cast<RegFn>(GetProcAddress(hDll, "DllUnregisterServer"));
        if (fn) fn();
        FreeLibrary(hDll);
    }

    RestartAudioService();
    if (outMsg) StrCopy(outMsg, cap, L"TigleSound APO uninstalled.");
    return true;
}

} // namespace TigleSound

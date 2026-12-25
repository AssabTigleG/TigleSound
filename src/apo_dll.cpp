#include <windows.h>
#include <objbase.h>
#include <mmreg.h>
#include <ks.h>
#include <ksmedia.h>
#include <audioenginebaseapo.h>
#include "shared.hpp"
#include "dsp.hpp"
#include "strutil.hpp"

inline void* operator new(size_t, void* p) noexcept { return p; }
inline void operator delete(void*, void*) noexcept {}
void operator delete(void*, size_t) noexcept {}

namespace {

// Manual IIDs to avoid uuid.lib
constexpr GUID kIID_IUnknown = { 0x00000000, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
constexpr GUID kIID_IClassFactory = { 0x00000001, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
constexpr GUID kIID_IAudioProcessingObject = { 0xFD7F2B29, 0x24D0, 0x4B5C, { 0xB1, 0x77, 0x59, 0x2C, 0x39, 0xF9, 0xCA, 0x10 } };
constexpr GUID kIID_IAudioProcessingObjectRT = { 0x9E1D6A6D, 0xDDBC, 0x4E95, { 0xA4, 0xC7, 0xAD, 0x64, 0xBA, 0x37, 0x84, 0x6C } };
constexpr GUID kIID_IAudioProcessingObjectConfiguration = { 0x0E5ED805, 0xABA6, 0x49C3, { 0x8F, 0x9A, 0x2B, 0x8C, 0x5D, 0x9E, 0x78, 0xB3 } };
constexpr GUID kIID_IAudioSystemEffects = { 0x5FA00F27, 0xADD6, 0x499A, { 0x8A, 0x9D, 0x6B, 0x98, 0x52, 0x1F, 0xA7, 0x5B } };
constexpr GUID kIID_IAudioSystemEffects2 = { 0xBAFE99D2, 0x7436, 0x44CE, { 0x9E, 0x0E, 0x4D, 0x89, 0xAF, 0xBF, 0xFF, 0x56 } };
constexpr GUID kSubTypeFloat = { 0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71 } };

HINSTANCE g_hInst = nullptr;
volatile LONG g_objCount = 0;

bool IsFloatFormat(IAudioMediaType* fmt, float* outRate, int* outCh) {
    if (!fmt) return false;
    const WAVEFORMATEX* wfx = fmt->GetAudioFormat();
    if (!wfx) return false;
    bool isFloat = (wfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT);
    if (!isFloat && wfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE && wfx->cbSize >= 22) {
        const auto* wfxe = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wfx);
        isFloat = (memcmp(&wfxe->SubFormat, &kSubTypeFloat, sizeof(GUID)) == 0);
    }
    if (!isFloat || wfx->wBitsPerSample != 32) return false;
    if (wfx->nChannels < 1 || wfx->nChannels > TigleSound::kMaxChannels) return false;
    if (outRate) *outRate = static_cast<float>(wfx->nSamplesPerSec);
    if (outCh) *outCh = static_cast<int>(wfx->nChannels);
    return true;
}

class TigleSoundAPO :
    public IAudioProcessingObject,
    public IAudioProcessingObjectRT,
    public IAudioProcessingObjectConfiguration,
    public IAudioSystemEffects2 {
public:
    struct InnerUnknown : public IUnknown {
        TigleSoundAPO* owner;
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
            return owner->NonDelegatingQueryInterface(riid, ppv);
        }
        ULONG STDMETHODCALLTYPE AddRef() override {
            return owner->NonDelegatingAddRef();
        }
        ULONG STDMETHODCALLTYPE Release() override {
            return owner->NonDelegatingRelease();
        }
    };

    explicit TigleSoundAPO(IUnknown* pUnkOuter)
        : m_ref(1), m_locked(false), m_channels(2), m_sampleRate(48000.0f),
          m_hFile(INVALID_HANDLE_VALUE), m_hMap(nullptr), m_params(nullptr) {
        m_inner.owner = this;
        m_pUnkOuter = pUnkOuter ? pUnkOuter : &m_inner;
        InterlockedIncrement(&g_objCount);
        OpenSharedParams();
    }

    ~TigleSoundAPO() {
        CloseSharedParams();
        InterlockedDecrement(&g_objCount);
    }

    // Delegating IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        return m_pUnkOuter->QueryInterface(riid, ppv);
    }
    ULONG STDMETHODCALLTYPE AddRef() override {
        return m_pUnkOuter->AddRef();
    }
    ULONG STDMETHODCALLTYPE Release() override {
        return m_pUnkOuter->Release();
    }

    // Non-delegating IUnknown
    HRESULT NonDelegatingQueryInterface(REFIID riid, void** ppv) {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (memcmp(&riid, &kIID_IUnknown, sizeof(GUID)) == 0) {
            *ppv = static_cast<IUnknown*>(&m_inner);
        } else if (memcmp(&riid, &kIID_IAudioProcessingObject, sizeof(GUID)) == 0) {
            *ppv = static_cast<IAudioProcessingObject*>(this);
        } else if (memcmp(&riid, &kIID_IAudioProcessingObjectRT, sizeof(GUID)) == 0) {
            *ppv = static_cast<IAudioProcessingObjectRT*>(this);
        } else if (memcmp(&riid, &kIID_IAudioProcessingObjectConfiguration, sizeof(GUID)) == 0) {
            *ppv = static_cast<IAudioProcessingObjectConfiguration*>(this);
        } else if (memcmp(&riid, &kIID_IAudioSystemEffects, sizeof(GUID)) == 0) {
            *ppv = static_cast<IAudioSystemEffects*>(this);
        } else if (memcmp(&riid, &kIID_IAudioSystemEffects2, sizeof(GUID)) == 0) {
            *ppv = static_cast<IAudioSystemEffects2*>(this);
        } else {
            return E_NOINTERFACE;
        }
        reinterpret_cast<IUnknown*>(*ppv)->AddRef();
        return S_OK;
    }

    ULONG NonDelegatingAddRef() {
        return static_cast<ULONG>(InterlockedIncrement(&m_ref));
    }

    ULONG NonDelegatingRelease() {
        ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_ref));
        if (r == 0) {
            this->~TigleSoundAPO();
            HeapFree(GetProcessHeap(), 0, this);
        }
        return r;
    }

    // IAudioProcessingObject
    HRESULT STDMETHODCALLTYPE Reset() override {
        m_dsp.Reset();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetLatency(HNSTIME* pTime) override {
        if (!pTime) return E_POINTER;
        *pTime = 0;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetRegistrationProperties(APO_REG_PROPERTIES** ppRegProps) override {
        if (!ppRegProps) return E_POINTER;
        const size_t sz = sizeof(APO_REG_PROPERTIES) + 4 * sizeof(IID);
        auto* props = static_cast<APO_REG_PROPERTIES*>(CoTaskMemAlloc(sz));
        if (!props) return E_OUTOFMEMORY;
        memset(props, 0, sz);
        props->clsid = TigleSound::CLSID_TigleSoundAPO;
        props->Flags = static_cast<APO_FLAG>(APO_FLAG_INPLACE | APO_FLAG_FRAMESPERSECOND_MUST_MATCH | APO_FLAG_BITSPERSAMPLE_MUST_MATCH);
        TigleSound::StrCopy(props->szFriendlyName, 256, L"TigleSound Audio Booster APO");
        TigleSound::StrCopy(props->szCopyrightInfo, 256, L"TigleSound");
        props->u32MajorVersion = 1;
        props->u32MinorVersion = 0;
        props->u32MinInputConnections = 1;
        props->u32MaxInputConnections = 1;
        props->u32MinOutputConnections = 1;
        props->u32MaxOutputConnections = 1;
        props->u32MaxInstances = 0xFFFFFFFF;
        props->u32NumAPOInterfaces = 5;
        props->iidAPOInterfaceList[0] = kIID_IAudioProcessingObject;
        props->iidAPOInterfaceList[1] = kIID_IAudioProcessingObjectRT;
        props->iidAPOInterfaceList[2] = kIID_IAudioProcessingObjectConfiguration;
        props->iidAPOInterfaceList[3] = kIID_IAudioSystemEffects;
        props->iidAPOInterfaceList[4] = kIID_IAudioSystemEffects2;
        *ppRegProps = props;
        return S_OK;
    }

    // IAudioSystemEffects2
    HRESULT STDMETHODCALLTYPE GetEffectsList(LPGUID* ppEffectsIds, UINT* pcEffects, HANDLE) override {
        if (!ppEffectsIds || !pcEffects) return E_POINTER;
        constexpr GUID kEffectOther = { 0xE4870E26, 0x3CC5, 0x4CD2, { 0xBA, 0x46, 0xCA, 0x0A, 0x9A, 0x70, 0xED, 0x04 } };
        auto* list = static_cast<LPGUID>(CoTaskMemAlloc(sizeof(GUID)));
        if (!list) {
            *ppEffectsIds = nullptr;
            *pcEffects = 0;
            return E_OUTOFMEMORY;
        }
        *list = kEffectOther;
        *ppEffectsIds = list;
        *pcEffects = 1;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Initialize(UINT32, BYTE*) override {
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE IsInputFormatSupported(
        IAudioMediaType* pOppositeFormat,
        IAudioMediaType* pRequestedInputFormat,
        IAudioMediaType** ppSupportedInputFormat) override {
        if (!pRequestedInputFormat || !ppSupportedInputFormat) return E_POINTER;
        *ppSupportedInputFormat = nullptr;
        if (!IsFloatFormat(pRequestedInputFormat, nullptr, nullptr)) {
            return APOERR_FORMAT_NOT_SUPPORTED;
        }
        if (pOppositeFormat) {
            const WAVEFORMATEX* w1 = pRequestedInputFormat->GetAudioFormat();
            const WAVEFORMATEX* w2 = pOppositeFormat->GetAudioFormat();
            if (!w1 || !w2 || w1->nChannels != w2->nChannels || w1->nSamplesPerSec != w2->nSamplesPerSec) {
                return APOERR_FORMAT_NOT_SUPPORTED;
            }
        }
        pRequestedInputFormat->AddRef();
        *ppSupportedInputFormat = pRequestedInputFormat;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE IsOutputFormatSupported(
        IAudioMediaType* pOppositeFormat,
        IAudioMediaType* pRequestedOutputFormat,
        IAudioMediaType** ppSupportedOutputFormat) override {
        return IsInputFormatSupported(pOppositeFormat, pRequestedOutputFormat, ppSupportedOutputFormat);
    }

    HRESULT STDMETHODCALLTYPE GetInputChannelCount(UINT32* pu32ChannelCount) override {
        if (!pu32ChannelCount) return E_POINTER;
        *pu32ChannelCount = static_cast<UINT32>(m_channels);
        return S_OK;
    }

    // IAudioProcessingObjectConfiguration
    HRESULT STDMETHODCALLTYPE LockForProcess(
        UINT32 u32NumInputConnections,
        APO_CONNECTION_DESCRIPTOR** ppInputConnections,
        UINT32 u32NumOutputConnections,
        APO_CONNECTION_DESCRIPTOR** ppOutputConnections) override {
        if (m_locked) return APOERR_APO_LOCKED;
        if (u32NumInputConnections != 1 || u32NumOutputConnections != 1 ||
            !ppInputConnections || !ppOutputConnections ||
            !ppInputConnections[0] || !ppOutputConnections[0]) {
            return APOERR_NUM_CONNECTIONS_INVALID;
        }
        float rate = 48000.0f;
        int ch = 2;
        if (!IsFloatFormat(ppInputConnections[0]->pFormat, &rate, &ch)) {
            return APOERR_INVALID_CONNECTION_FORMAT;
        }
        m_sampleRate = rate;
        m_channels = ch;
        m_dsp.Init(rate, ch);
        m_locked = true;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE UnlockForProcess() override {
        if (!m_locked) return APOERR_ALREADY_UNLOCKED;
        m_locked = false;
        return S_OK;
    }

    // IAudioProcessingObjectRT
    void STDMETHODCALLTYPE APOProcess(
        UINT32 u32NumInputConnections,
        APO_CONNECTION_PROPERTY** ppInputConnections,
        UINT32 u32NumOutputConnections,
        APO_CONNECTION_PROPERTY** ppOutputConnections) override {
        if (u32NumInputConnections < 1 || u32NumOutputConnections < 1 ||
            !ppInputConnections || !ppOutputConnections ||
            !ppInputConnections[0] || !ppOutputConnections[0]) {
            return;
        }
        APO_CONNECTION_PROPERTY* inConn  = ppInputConnections[0];
        APO_CONNECTION_PROPERTY* outConn = ppOutputConnections[0];

        outConn->u32ValidFrameCount = inConn->u32ValidFrameCount;
        outConn->u32BufferFlags     = inConn->u32BufferFlags;

        if (inConn->u32BufferFlags != BUFFER_VALID || inConn->u32ValidFrameCount == 0) {
            return;
        }

        if (inConn->pBuffer != outConn->pBuffer) {
            memcpy(reinterpret_cast<void*>(outConn->pBuffer),
                   reinterpret_cast<const void*>(inConn->pBuffer),
                   static_cast<size_t>(inConn->u32ValidFrameCount) * static_cast<size_t>(m_channels) * sizeof(float));
        }

        if (!m_params) {
            OpenSharedParams();
        }
        if (m_params) {
            m_dsp.UpdateParams(*m_params);
            m_dsp.Process(reinterpret_cast<float*>(outConn->pBuffer), inConn->u32ValidFrameCount);
        }
    }

    UINT32 STDMETHODCALLTYPE CalcInputFrames(UINT32 u32OutputFrameCount) override {
        return u32OutputFrameCount;
    }

    UINT32 STDMETHODCALLTYPE CalcOutputFrames(UINT32 u32InputFrameCount) override {
        return u32InputFrameCount;
    }

private:
    void OpenSharedParams() {
        if (m_params) return;
        m_hFile = CreateFileW(TigleSound::kSharedFile, GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (m_hFile == INVALID_HANDLE_VALUE) return;
        m_hMap = CreateFileMappingW(m_hFile, nullptr, PAGE_READONLY, 0, sizeof(TigleSound::SoundParams), nullptr);
        if (!m_hMap) {
            CloseHandle(m_hFile);
            m_hFile = INVALID_HANDLE_VALUE;
            return;
        }
        m_params = static_cast<const TigleSound::SoundParams*>(
            MapViewOfFile(m_hMap, FILE_MAP_READ, 0, 0, sizeof(TigleSound::SoundParams)));
        if (!m_params) {
            CloseHandle(m_hMap);
            CloseHandle(m_hFile);
            m_hMap = nullptr;
            m_hFile = INVALID_HANDLE_VALUE;
        }
    }

    void CloseSharedParams() {
        if (m_params) { UnmapViewOfFile(m_params); m_params = nullptr; }
        if (m_hMap) { CloseHandle(m_hMap); m_hMap = nullptr; }
        if (m_hFile != INVALID_HANDLE_VALUE) { CloseHandle(m_hFile); m_hFile = INVALID_HANDLE_VALUE; }
    }

    InnerUnknown m_inner;
    IUnknown* m_pUnkOuter;
    volatile LONG m_ref;
    bool m_locked;
    int m_channels;
    float m_sampleRate;
    HANDLE m_hFile;
    HANDLE m_hMap;
    const TigleSound::SoundParams* m_params;
    TigleSound::DspEngine m_dsp;
};

class TigleSoundFactory : public IClassFactory {
public:
    TigleSoundFactory() : m_ref(1) { InterlockedIncrement(&g_objCount); }
    ~TigleSoundFactory() { InterlockedDecrement(&g_objCount); }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (memcmp(&riid, &kIID_IUnknown, sizeof(GUID)) == 0 ||
            memcmp(&riid, &kIID_IClassFactory, sizeof(GUID)) == 0) {
            *ppv = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_ref)); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = static_cast<ULONG>(InterlockedDecrement(&m_ref));
        if (r == 0) {
            this->~TigleSoundFactory();
            HeapFree(GetProcessHeap(), 0, this);
        }
        return r;
    }

    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (pUnkOuter && memcmp(&riid, &kIID_IUnknown, sizeof(GUID)) != 0) {
            return CLASS_E_NOAGGREGATION;
        }
        void* mem = HeapAlloc(GetProcessHeap(), 0, sizeof(TigleSoundAPO));
        if (!mem) return E_OUTOFMEMORY;
        auto* obj = new (mem) TigleSoundAPO(pUnkOuter);
        HRESULT hr = obj->NonDelegatingQueryInterface(riid, ppv);
        obj->NonDelegatingRelease();
        return hr;
    }

    HRESULT STDMETHODCALLTYPE LockServer(BOOL fLock) override {
        if (fLock) InterlockedIncrement(&g_objCount);
        else InterlockedDecrement(&g_objCount);
        return S_OK;
    }

private:
    volatile LONG m_ref;
};

void SetRegStr(HKEY root, const wchar_t* sub, const wchar_t* name, const wchar_t* val) {
    HKEY h = nullptr;
    if (RegCreateKeyExW(root, sub, 0, nullptr, 0, KEY_WRITE, nullptr, &h, nullptr) == ERROR_SUCCESS) {
        DWORD bytes = static_cast<DWORD>((TigleSound::StrLen(val) + 1) * sizeof(wchar_t));
        RegSetValueExW(h, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(val), bytes);
        RegCloseKey(h);
    }
}

void SetRegDword(HKEY root, const wchar_t* sub, const wchar_t* name, DWORD val) {
    HKEY h = nullptr;
    if (RegCreateKeyExW(root, sub, 0, nullptr, 0, KEY_WRITE, nullptr, &h, nullptr) == ERROR_SUCCESS) {
        RegSetValueExW(h, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&val), sizeof(val));
        RegCloseKey(h);
    }
}

} // namespace

extern "C" BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_hInst = hInst;
        DisableThreadLibraryCalls(hInst);
    }
    return TRUE;
}

extern "C" HRESULT __stdcall DllCanUnloadNow() {
    return (g_objCount == 0) ? S_OK : S_FALSE;
}

extern "C" HRESULT __stdcall DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (memcmp(&rclsid, &TigleSound::CLSID_TigleSoundAPO, sizeof(GUID)) != 0) {
        return CLASS_E_CLASSNOTAVAILABLE;
    }
    void* mem = HeapAlloc(GetProcessHeap(), 0, sizeof(TigleSoundFactory));
    if (!mem) return E_OUTOFMEMORY;
    auto* fac = new (mem) TigleSoundFactory();
    HRESULT hr = fac->QueryInterface(riid, ppv);
    fac->Release();
    return hr;
}

extern "C" HRESULT __stdcall DllRegisterServer() {
    wchar_t dllPath[MAX_PATH];
    GetModuleFileNameW(g_hInst, dllPath, MAX_PATH);

    wchar_t key[256];
    TigleSound::StrCopy(key, 256, L"CLSID\\");
    TigleSound::StrCat(key, 256, TigleSound::kClsidStr);
    SetRegStr(HKEY_CLASSES_ROOT, key, nullptr, L"TigleSound Audio Booster APO");

    TigleSound::StrCat(key, 256, L"\\InprocServer32");
    SetRegStr(HKEY_CLASSES_ROOT, key, nullptr, dllPath);
    SetRegStr(HKEY_CLASSES_ROOT, key, L"ThreadingModel", L"Both");

    TigleSound::StrCopy(key, 256, L"SOFTWARE\\Classes\\AudioEngine\\AudioProcessingObjects\\");
    TigleSound::StrCat(key, 256, TigleSound::kClsidStr);
    SetRegStr(HKEY_LOCAL_MACHINE, key, L"FriendlyName", L"TigleSound Audio Booster APO");
    SetRegStr(HKEY_LOCAL_MACHINE, key, L"Copyright", L"TigleSound");
    SetRegDword(HKEY_LOCAL_MACHINE, key, L"MajorVersion", 1);
    SetRegDword(HKEY_LOCAL_MACHINE, key, L"MinorVersion", 0);
    SetRegDword(HKEY_LOCAL_MACHINE, key, L"Flags", APO_FLAG_INPLACE | APO_FLAG_FRAMESPERSECOND_MUST_MATCH | APO_FLAG_BITSPERSAMPLE_MUST_MATCH);
    SetRegDword(HKEY_LOCAL_MACHINE, key, L"MinInputConnections", 1);
    SetRegDword(HKEY_LOCAL_MACHINE, key, L"MaxInputConnections", 1);
    SetRegDword(HKEY_LOCAL_MACHINE, key, L"MinOutputConnections", 1);
    SetRegDword(HKEY_LOCAL_MACHINE, key, L"MaxOutputConnections", 1);
    SetRegDword(HKEY_LOCAL_MACHINE, key, L"MaxInstances", 0xFFFFFFFF);
    SetRegDword(HKEY_LOCAL_MACHINE, key, L"NumAPOInterfaces", 5);
    SetRegStr(HKEY_LOCAL_MACHINE, key, L"APOInterface0", L"{FD7F2B29-24D0-4B5C-B177-592C39F9CA10}");
    SetRegStr(HKEY_LOCAL_MACHINE, key, L"APOInterface1", L"{9E1D6A6D-DDBC-4E95-A4C7-AD64BA37846C}");
    SetRegStr(HKEY_LOCAL_MACHINE, key, L"APOInterface2", L"{0E5ED805-ABA6-49C3-8F9A-2B8C5D9E78B3}");
    SetRegStr(HKEY_LOCAL_MACHINE, key, L"APOInterface3", L"{5FA00F27-ADD6-499A-8A9D-6B98521FA75B}");
    SetRegStr(HKEY_LOCAL_MACHINE, key, L"APOInterface4", L"{BAFE99D2-7436-44CE-9E0E-4D89AFBFFF56}");
    return S_OK;
}

extern "C" HRESULT __stdcall DllUnregisterServer() {
    wchar_t key[256];
    TigleSound::StrCopy(key, 256, L"CLSID\\");
    TigleSound::StrCat(key, 256, TigleSound::kClsidStr);
    RegDeleteTreeW(HKEY_CLASSES_ROOT, key);

    TigleSound::StrCopy(key, 256, L"SOFTWARE\\Classes\\AudioEngine\\AudioProcessingObjects\\");
    TigleSound::StrCat(key, 256, TigleSound::kClsidStr);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, key);
    return S_OK;
}

#pragma once

#include <windows.h>

namespace TigleSound {

// {B7E2A410-8F31-4C5A-9E2D-1F4A6C8B0E11}
inline constexpr GUID CLSID_TigleSoundAPO = {
    0xB7E2A410, 0x8F31, 0x4C5A, { 0x9E, 0x2D, 0x1F, 0x4A, 0x6C, 0x8B, 0x0E, 0x11 }
};
inline constexpr wchar_t kClsidStr[] = L"{B7E2A410-8F31-4C5A-9E2D-1F4A6C8B0E11}";

inline constexpr wchar_t kSharedDir[]  = L"C:\\ProgramData\\TigleSound";
inline constexpr wchar_t kSharedFile[] = L"C:\\ProgramData\\TigleSound\\params.bin";
inline constexpr UINT32 kParamsMagic   = 0x54534E44u; // 'TSND'
inline constexpr int kEqBands          = 10;

struct SoundParams {
    UINT32 magic;
    volatile LONG version;
    INT32 enabled;      // 1 = active, 0 = bypass
    INT32 boostPct;     // 100..400 (%)
    INT32 dynamicPct;   // 0..100 (%)
    INT32 bassPct;      // 0..100 (%)
    INT32 clarityPct;   // 0..100 (%)
    INT32 eqDb[kEqBands]; // -12..+12 dB
    INT32 reserved[16];
};

inline void SetDefaultParams(SoundParams* p) {
    if (!p) return;
    p->magic = kParamsMagic;
    p->version = 1;
    p->enabled = 1;
    p->boostPct = 150;
    p->dynamicPct = 40;
    p->bassPct = 25;
    p->clarityPct = 30;
    for (int i = 0; i < kEqBands; ++i) p->eqDb[i] = 0;
    for (int i = 0; i < 16; ++i) p->reserved[i] = 0;
}

} // namespace TigleSound

#pragma once

#include <windows.h>

namespace TigleSound {

inline size_t StrLen(const wchar_t* s) {
    size_t n = 0;
    if (s) {
        while (s[n] != L'\0') ++n;
    }
    return n;
}

inline void StrCopy(wchar_t* dst, size_t cap, const wchar_t* src) {
    if (!dst || cap == 0) return;
    size_t i = 0;
    if (src) {
        while (i + 1 < cap && src[i] != L'\0') {
            dst[i] = src[i];
            ++i;
        }
    }
    dst[i] = L'\0';
}

inline void StrCat(wchar_t* dst, size_t cap, const wchar_t* src) {
    if (!dst || !src || cap == 0) return;
    size_t len = StrLen(dst);
    if (len >= cap) return;
    StrCopy(dst + len, cap - len, src);
}

inline void FormatUint(wchar_t* dst, size_t cap, unsigned int v) {
    if (!dst || cap == 0) return;
    wchar_t tmp[16];
    size_t n = 0;
    do {
        tmp[n++] = static_cast<wchar_t>(L'0' + (v % 10u));
        v /= 10u;
    } while (v != 0 && n < 16);
    size_t out = 0;
    while (n > 0 && out + 1 < cap) {
        dst[out++] = tmp[--n];
    }
    dst[out] = L'\0';
}

inline void FormatInt(wchar_t* dst, size_t cap, int v) {
    if (!dst || cap == 0) return;
    if (v < 0) {
        dst[0] = L'-';
        FormatUint(dst + 1, cap - 1, static_cast<unsigned int>(-v));
    } else {
        FormatUint(dst, cap, static_cast<unsigned int>(v));
    }
}

} // namespace TigleSound

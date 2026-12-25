#include <stddef.h>

extern "C" {
int _fltused = 1;
void* __cdecl memset(void* dst, int val, size_t count);
void* __cdecl memcpy(void* dst, const void* src, size_t count);
int __cdecl memcmp(const void* a, const void* b, size_t count);
}

#pragma function(memset)
extern "C" void* __cdecl memset(void* dst, int val, size_t count) {
    auto* p = static_cast<unsigned char*>(dst);
    unsigned char byteVal = static_cast<unsigned char>(val);
    while (count--) {
        *p++ = byteVal;
    }
    return dst;
}

#pragma function(memcpy)
extern "C" void* __cdecl memcpy(void* dst, const void* src, size_t count) {
    auto* d = static_cast<unsigned char*>(dst);
    const auto* s = static_cast<const unsigned char*>(src);
    while (count--) {
        *d++ = *s++;
    }
    return dst;
}

#pragma function(memcmp)
extern "C" int __cdecl memcmp(const void* a, const void* b, size_t count) {
    const auto* p1 = static_cast<const unsigned char*>(a);
    const auto* p2 = static_cast<const unsigned char*>(b);
    while (count--) {
        if (*p1 != *p2) return (*p1 < *p2) ? -1 : 1;
        ++p1;
        ++p2;
    }
    return 0;
}

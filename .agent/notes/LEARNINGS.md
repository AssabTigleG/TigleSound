# LEARNINGS.md — TigleSound

## 2026-12-25
1. In zero-CRT C++20 DLLs using placement `new`, also define non-inline `void operator delete(void*, size_t) noexcept {}` to satisfy MSVC's sized-delete references on classes with destructors without pulling in CRT.
2. `audioenginebaseapo.h` defines `APOERR_APO_LOCKED` (not `APOERR_ALREADY_LOCKED`) for `LockForProcess` double-lock checks.

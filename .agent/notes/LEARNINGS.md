# LEARNINGS.md — TigleSound

## 2026-12-25
1. In zero-CRT C++20 DLLs using placement `new`, also define non-inline `void operator delete(void*, size_t) noexcept {}` to satisfy MSVC's sized-delete references on classes with destructors without pulling in CRT.
2. `audioenginebaseapo.h` defines `APOERR_APO_LOCKED` (not `APOERR_ALREADY_LOCKED`) for `LockForProcess` double-lock checks.

3. **Never hand-type COM IIDs in zero-CRT code**: Use MSVC's `__uuidof(Interface)` intrinsic instead of manual `constexpr GUID` literals; a single wrong byte (`IAudioProcessingObjectConfiguration` tail `889C4FA8` vs `5D9E78B3`) silently breaks `audiodg.exe`'s `QueryInterface` before `LockForProcess`/`APOProcess`.
4. **Windows 11 APO Requirements**: `audiodg.exe` requires COM aggregation (`InnerUnknown` + `m_pUnkOuter`), `IAudioSystemEffects2::GetEffectsList`, MFX `ProcessingModes_Supported_For_Streaming`, and `ALL APPLICATION PACKAGES` (`*S-1-15-2-1`) ACL on shared file-mapped IPC in `ProgramData`.
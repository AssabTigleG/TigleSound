# DISCOVERIES.md — TigleSound

- **Cross-Session APO IPC**: `audiodg.exe` runs in Session 0 (`LOCAL SERVICE`), while UI runs in Session 1; file-backed mapping on `C:\ProgramData\TigleSound\params.bin` (with `Everyone` Modify + `LOCAL SERVICE` Read) works without `SeCreateGlobalPrivilege`.
- **Windows APO Interfaces**: `TigleSoundAPO.dll` implements `IAudioProcessingObject`, `IAudioProcessingObjectRT`, `IAudioProcessingObjectConfiguration`, and `IAudioSystemEffects` (`APOERR_APO_LOCKED` on double-lock).
- **Endpoint Hook**: Taking ownership (`SeTakeOwnershipPrivilege`) of `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render\{guid}\FxProperties` allows setting `PKEY_FX_PostMixEffectClsid` (`,2`) and `PKEY_FX_EndpointEffectClsid` (`,7`).

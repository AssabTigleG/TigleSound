# AGENTS.md — TigleSound

Zero-CRT Win32 / C++20 Windows APO audio booster & enhancer (`bin\TigleSoundAPO.dll` + `bin\TigleSound.exe`).

## Build & Verify
```powershell
Stop-Process -Name TigleSound -ErrorAction SilentlyContinue; .\build.bat
dumpbin /imports bin\TigleSound.exe | findstr /i .dll
dumpbin /imports bin\TigleSoundAPO.dll | findstr /i .dll
```

## Invariants
- Zero-CRT `/NODEFAULTLIB`, `/Gs65536`, `/W4` (`0` warnings), `/ENTRY:DllMain` (DLL) and `/ENTRY:wWinMainCRTStartup` (EXE).
- `crt_stubs.cpp` compiled without `/GL` (`memset`, `memcpy`, `memcmp`, `_fltused = 1`).
- COM objects allocated with `HeapAlloc` MUST use placement `new (p) T()` so `vptr` vtables are initialized.
- Cross-session IPC uses `C:\ProgramData\TigleSound\params.bin` (readable by `LOCAL SERVICE` inside `audiodg.exe`).

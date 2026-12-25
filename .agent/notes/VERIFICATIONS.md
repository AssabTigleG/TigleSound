# VERIFICATIONS.md — TigleSound

- `.\build.bat`: 0 warnings, 0 errors -> `bin\TigleSoundAPO.dll` (`13,824` B), `bin\TigleSound.exe` (`27,136` B).
- `dumpbin /imports bin\TigleSoundAPO.dll`: OS DLLs only (`KERNEL32`, `ole32`, `ADVAPI32`).
- `dumpbin /imports bin\TigleSound.exe`: OS DLLs only (`KERNEL32`, `USER32`, `GDI32`, `dwmapi`, `SHELL32`, `ole32`, `ADVAPI32`, `COMCTL32`, `UxTheme`).
- Smoke test `.\bin\TigleSound.exe`: `ALIVE=True`, `TITLE=TigleSound`.

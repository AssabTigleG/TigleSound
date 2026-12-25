# VERIFICATIONS.md — TigleSound

- `.\build.bat`: 0 warnings, 0 errors -> `bin\TigleSoundAPO.dll` (`13,824` B), `bin\TigleSound.exe` (`27,136` B).
- `dumpbin /imports bin\TigleSoundAPO.dll`: OS DLLs only (`KERNEL32`, `ole32`, `ADVAPI32`).
- `dumpbin /imports bin\TigleSound.exe`: OS DLLs only (`KERNEL32`, `USER32`, `GDI32`, `dwmapi`, `SHELL32`, `ole32`, `ADVAPI32`, `COMCTL32`, `UxTheme`).
- Smoke test `.\bin\TigleSound.exe`: `ALIVE=True`, `TITLE=TigleSound`.

- **Live AudioMeter A/B Test (440 Hz sine wave, 2026-12-25)**:
  - `PEAK_BYPASS` (`enabled=0`): `0.0793457`
  - `PEAK_BOOST_200` (`enabled=1, boostPct=200`): `0.1586914` (`2.000x`)
  - `PEAK_BOOST_400` (`enabled=1, boostPct=400`): `0.3173828` (`4.000x`)

- **Startup UI Sync & Minimized Startup (2026-12-25)**:
  - Fixed `WM_CREATE` (`g_app.hwnd = hwnd` before `SyncUiFromConfig()`) -> `POWER=Power: BYPASS`, `PRESET_IDX=4`, `STARTUP_BTN=Startup: ON`, `VALS=175%,40%,75%,25%` on cold launch.
  - `--minimized` and `[Settings] StartMinimized=1` start hidden in tray (`MINIMIZED_VISIBLE=False`).
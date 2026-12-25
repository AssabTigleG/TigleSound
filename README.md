# TigleSound

Zero-CRT native Win32/C++20 Windows Audio Processing Object (MFX APO) sound booster and 10-band equalizer (`TigleSound.exe` ~28 KB + `TigleSoundAPO.dll` ~14 KB).

## Features

- **In-Process Windows MFX APO**: Runs inside `audiodg.exe` on your default Windows playback device with zero virtual audio driver installation and zero external dependencies.
- **Volume & Dynamic Boost**:
  - **Volume Boost (`100%–400%`)**: Clean digital gain scaling.
  - **Dynamic Boost (`0%–100%`)**: Soft-knee compressor and brickwall limiter to increase perceived loudness without clipping.
  - **Bass Boost (`0%–100%`) & Clarity (`0%–100%`)**: Low-shelf and high-shelf presence filters.
- **10-Band Graphic Equalizer**: `-12 dB` to `+12 dB` across `31`, `62`, `125`, `250`, `500`, `1k`, `2k`, `4k`, `8k`, `16k` Hz with **Reset EQ** and 6 built-in presets (including **General Boost**).
- **Dark Mode UI & Tray**: Instant **Power: ON / BYPASS** toggle, one-click **Install / Uninstall Driver** (registers `TigleSoundAPO.dll` and restarts `Audiosrv`), `F1` help, system tray icon, and automatic settings persistence in `TigleSound.ini`.
- **Zero-CRT Footprint**: Built under `/NODEFAULTLIB` with OS DLLs only (`KERNEL32`, `ole32`, `ADVAPI32` for `TigleSoundAPO.dll`; `KERNEL32`, `USER32`, `GDI32`, `dwmapi`, `SHELL32`, `ole32`, `ADVAPI32`, `COMCTL32`, `UxTheme` for `TigleSound.exe`).

## Usage

1. Extract `TigleSound.exe` and `TigleSoundAPO.dll` into the same folder.
2. Run `TigleSound.exe` as Administrator on first launch and click **Install Driver** to hook the default playback endpoint.
3. Toggle **Power: ON / BYPASS** and adjust sliders or presets in real time (changes sync to `audiodg.exe` via `C:\ProgramData\TigleSound\params.bin`).
4. Click **Uninstall Driver** before deleting to cleanly restore the endpoint's original `FxProperties`.

## Build

Requires Visual Studio 2022 C++ x64 build tools (`cl.exe`, `rc.exe`):

```cmd
build.bat
```

Outputs `bin\TigleSoundAPO.dll` and `bin\TigleSound.exe`.

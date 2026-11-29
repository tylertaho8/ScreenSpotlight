# ScreenSpotlight

[English](README.md) | [简体中文](README_zh.md)

A ~110 KB zero-dependency native Windows utility for live presentations, screen sharing, and demos: **right-click and drag anywhere on screen** to spotlight or frame any area in real time, while short right-clicks continue to open native context menus untouched.

## Features

- **Smart Click vs. Drag (`RButton`)**:
  - Movement `< 10 px` → transparently passes through native right-click context menus.
  - Movement `>= 10 px` → suppresses context menu and draws a live highlight overlay.
  - Automatically ignores `Shift/Ctrl/Alt/Win + Right-Click` and clicks while holding `Left-Click`.
- **Dual Mask Modes** (`Ctrl + Alt + M` or Tray Menu):
  - **Spotlight (Dim Surroundings)**: 40% dark translucent mask outside the selection with a crystal-clear cutout inside.
  - **Frame Only (No Dim)**: fully transparent canvas showing only the crisp highlight outline.
- **4 Anti-Aliased Shapes** (`Ctrl + Alt + S` or Tray Menu):
  - **Rectangle**, **Rounded Rectangle**, **Ellipse**, and **Circle** (1:1 aspect-locked), rendered with Signed Distance Field (SDF) anti-aliasing at 300+ FPS on 4K displays.
- **Customizable Color & Border Width**:
  - 6 curated high-contrast presets (`#FFD700` Gold, `#00BFFF` Cyan, `#FF3B30` Red, `#00E676` Green, `#FF9500` Orange, `#FFFFFF` White) + native Windows color picker (`Custom Color...`).
  - 4 width presets (`2 / 3 / 5 / 8 px`) + custom numeric input dialog (`1 - 32 px`).
- **Linger & Smooth GPU Fade-Out**:
  - Highlight lingers briefly after releasing the right button so your audience can follow, then eases out smoothly via hardware-composited layered window alpha (click-through throughout!).
  - Configurable presets: **Instant Hide**, **Fast (0.8s)**, **Smooth (1.5s, default)**, **Slow (3.0s)**. Starting a new drag interrupts an active fade seamlessly.
- **Multi-Monitor, High-DPI & Windows 11 Friendly**:
  - Full `VirtualScreen` support across mixed-DPI multi-monitor layouts (`PerMonitorV2` manifest + runtime DPI awareness).
  - Non-activating, click-through, taskbar-hidden (`WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE`).
  - Sets `NonRudeHWND` + 1px bezel inset so Windows 11 does not falsely trigger **"Do Not Disturb"** full-screen mode.
- **Multi-Language UI & Portable Persistence**:
  - **Auto (Follow System)**, **简体中文**, and **English** selectable live from the tray menu.
  - Preferences auto-save to `ScreenSpotlight.ini` alongside the executable.
- **Zero Leaks & Zero Dependencies**:
  - Links only built-in Windows DLLs (`KERNEL32`, `USER32`, `GDI32`, `SHELL32`, `comdlg32`, `msvcrt`).
  - Offscreen 32-bit DIB surfaces are created on demand during drags and immediately freed once hidden/faded out.

## Shortcuts

| Shortcut | Action |
| --- | --- |
| `Right-Click + Drag` | Draw spotlight / highlight frame |
| `Ctrl + Alt + H` | Enable / Pause (also double-click tray icon) |
| `Ctrl + Alt + M` | Toggle **Spotlight (Dim)** / **Frame Only (No Dim)** |
| `Ctrl + Alt + S` | Cycle **Rectangle → Rounded Rect → Ellipse → Circle** |

## Quick Start

1. Download `ScreenSpotlight.exe` from the [Releases](../../releases) page (or build from source below).
2. Double-click `ScreenSpotlight.exe` — it runs silently in the system tray.
3. Right-click the tray icon to configure **Mask Mode**, **Shape**, **Border Color**, **Border Width**, **Fade-Out**, and **Language**.

> **Note for Elevated Windows:** Due to Windows UIPI isolation, if you need to highlight over Administrator windows (e.g., Task Manager or elevated terminals), run `ScreenSpotlight.exe` as Administrator.

## Build & Test from Source

Requires MinGW-w64 (`gcc` and `windres`) on Windows:

```bat
:: Build standalone ScreenSpotlight.exe
build.bat

:: Build + run full C unit/integration tests + PowerShell binary smoke test
test.bat
```

## Project Structure

```text
├── src/ScreenSpotlight.c       # Native Win32 C implementation
├── assets/                     # Multi-res active/paused icons, DPI manifest, RC script
├── scripts/
│   ├── ScreenSpotlight.ahk     # Standalone AutoHotkey v2.0+ reference script
│   └── generate_icons.py       # Reproducible icon generator (Python stdlib only)
├── tests/
│   ├── test_spotlight.c        # Unit & integration tests (modes, shapes, i18n, fade, INI, GDI leaks)
│   └── smoke_test.ps1          # Live PE import, styles, INI persistence & clean-exit smoke test
├── build.bat                   # One-click release build
└── test.bat                    # One-click build + full automated verification
```

## License

[MIT](LICENSE)

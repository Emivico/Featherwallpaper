# Featherwallpaper

Feather-light live wallpapers for Windows 10 and Windows 11 — crafted in pure C++17 as a single portable ~530 KB executable with native optical Liquid Glass controls and zero browser bloat.

<table>
  <tr>
    <td align="center">
      <img src="docs/preview-light.png" alt="Featherwallpaper Light Theme" width="460" /><br />
      <sub><strong>Light</strong> — Frosted pearl Acrylic with pure achromatic crystal glass</sub>
    </td>
    <td align="center">
      <img src="docs/preview-dark.png" alt="Featherwallpaper Dark Theme" width="460" /><br />
      <sub><strong>Dark</strong> — Frosted obsidian Acrylic with smoked graphite crystal glass</sub>
    </td>
  </tr>
</table>

## Highlights

- **Single portable executable (~530 KB)** — pure native C++17 with zero WebView2, Electron, Chromium, .NET, or third-party runtime DLLs.
- **Feather-light memory footprint** — ~12–14 MB working set while the settings panel is open, trimming to **< 1 MB** when hidden to the system tray, and **0% idle CPU**.
- **Native optical Liquid Glass** — frameless Windows 11 DWM Acrylic sheet (with Windows 10 fallback), software Direct2D/DirectWrite typography, smooth open/hide fade transitions, and an embedded on-demand optical refraction engine (`LiquidGlass.h`, `FeatherPanel.h`) in pure neutral Light & Dark themes.
- **Automatic power-aware playback** — plays any local MP4 behind your desktop icons (muted, looping) and automatically pauses when a window covers the desktop, the session locks, the display turns off, or you switch to battery power.
- **Effortless onboarding** — includes a brief first-run quick guide that can be reopened anytime from the footer `?` button.

## Build & Run

Requires **Windows 10 (1607+)** or **Windows 11 (x64)**. Tested with LLVM-MinGW 20261117 and FFmpeg 8.1.2 (compatible with FFmpeg 5.1+).

1. Download and extract the x64 UCRT toolchain from [LLVM-MinGW releases](https://github.com/mstorsjo/llvm-mingw/releases).
2. Open PowerShell in the repository folder and build the single executable (replace the example path with your toolchain's `bin` directory):

   ```powershell
   .\Build.ps1 -CompilerBin 'C:\Tools\llvm-mingw\bin'
   ```

3. Install FFmpeg to enable local MP4 video imports:

   ```powershell
   winget install --id Gyan.FFmpeg --exact --source winget
   ```

   Featherwallpaper locates FFmpeg directly from the standard `Gyan.FFmpeg` WinGet package folder or `%ProgramFiles%\FFmpeg\bin\ffmpeg.exe` (never via `PATH`).

4. Launch `build\Featherwallpaper.exe`. Click **Choose video** or drag and drop a local `.mp4` file anywhere onto the window.

## Controls

- **Header bar** — drag anywhere on the header to move the window; toggle **Light / Dark** themes with the Sun/Moon capsule; click **`×`** to hide to the system tray while your wallpaper keeps playing. Double-click the feather tray icon to reopen, or right-click the tray icon and choose **Exit** to quit.
- **Choose video** — opens an isolated out-of-process Windows file picker (or drop any local `.mp4` onto the window).
- **Screen layout** — **Fill screen** crops edges to cover the primary display; **Fit video** keeps the entire frame visible. Both preserve aspect ratio.
- **Pause on battery** — automatically pauses playback on battery power and resumes when plugged in.
- **Footer** — click **Pause** / **Resume** to toggle playback, **Remove video** to clear the wallpaper and delete the cached playback copy, **`?`** to reopen the quick guide (`Esc` closes), or **`@emivico`** to open the author's GitHub profile.

## Local Data & Privacy

- Featherwallpaper makes **no network connections** and contains **no telemetry, accounts, or auto-updater**.
- Settings (`lite.ini`), theme preference (`theme.txt`), onboarding state (`onboarded.txt`), and the cached playback copy are stored locally under `%LOCALAPPDATA%\CanliDuvar` (folder name retained for compatibility with earlier local installs).
- On first import, FFmpeg converts the selected MP4 into a local MJPEG AVI copy (capped at 24 FPS, 1920×1080 long edge without upscaling, 850 MB maximum output size, and a 5-minute timeout) and immediately exits. The native player decodes one frame at a time; your original MP4 is never modified.

## Security

Featherwallpaper runs with standard user privileges and strict OS-level hardening. See [SECURITY.md](SECURITY.md) for media sandboxing details, binary mitigations, and vulnerability reporting instructions.

## License

Released under the [MIT License](LICENSE) (`Copyright (c) 2026 emivico`) by [@emivico](https://github.com/emivico).  
See [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt) for notices covering statically linked toolchain runtime libraries.

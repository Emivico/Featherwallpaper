# Security Policy

Featherwallpaper is a single-executable native Windows application built for local video wallpapers. It contains no embedded browser engine (no WebView2/Chromium), no account system, no telemetry, no network server, and no automatic updater. All system UI, desktop composition, typography, and imaging services are provided by Windows system DLLs loaded with `SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)`.

## Media Processing & Resource Limits

- **Fixed FFmpeg lookup**: The importer locates `ffmpeg.exe` only in `%ProgramFiles%\FFmpeg\bin` or standard `Gyan.FFmpeg` WinGet package folders — never via `PATH` or command aliases.
- **Path & symlink validation**: Every path component of selected MP4 files and local cache paths is validated by `LocalPath()` against non-local drives, invalid characters, and directory reparse points (junctions/symlinks) to prevent silent redirection onto network shares.
- **Constrained FFmpeg execution**: Imports restrict FFmpeg to `-protocol_whitelist file`, `-f mov`, `-enable_drefs 0`, `-use_absolute_path 0`, `-max_pixels 67108864`, and `-fs 850M` (preventing runaway output sizes and OpenDML `avifil32.dll` overflows) inside a minimal sanitized environment (`SystemRoot`, `TEMP`, `TMP` only).
- **OS Job Object & import guardrails**: The FFmpeg worker runs under the current user's account inside a Windows Job Object enforcing a 1-process limit, a 1 GiB memory limit, and `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`. In addition, the host enforces a 5-minute wall-clock import timeout and aborts automatically if free disk space drops below 512 MiB.
- **Playback decoding**: Cached MJPEG frames are read via Windows `avifil32.dll` and decoded one frame at a time via Windows Imaging Component (WIC). Keep Windows and FFmpeg up to date (see [FFmpeg security advisories](https://ffmpeg.org/security.html)).

## Native Settings Panel & Hardening

- **Zero browser attack surface**: The settings window (`FeatherPanel.h`, `LiquidGlass.h`) renders entirely in-process using Win32, software Direct2D/DirectWrite, and deterministic C++17 pixel math — zero JavaScript/HTML runtime, zero web requests, and zero bundled third-party DLLs.
- **Isolated file picker**: Clicking **Choose video** launches a short-lived `--pick` helper instance so third-party File Explorer shell extensions do not remain resident in the wallpaper process. The helper verifies `SameProgram()` and the host window class before sending the chosen path over `WM_COPYDATA`.
- **Allowlisted author link**: Clicking `@emivico` invokes `ShellExecuteW` exclusively with the compile-time constant `https://github.com/emivico`; no dynamic or user-supplied URLs are ever opened.
- **Compiled exploit mitigations**: Built with `-fstack-protector-strong`, `HIGH_ENTROPY_VA`, `DYNAMIC_BASE`, `NX_COMPAT`, and `--no-insert-timestamp`.

## Reporting a Vulnerability

If GitHub private vulnerability reporting is enabled on this repository, use **Security → Report a vulnerability**. Otherwise, open a minimal issue requesting a private contact channel. Please include your Windows version, Featherwallpaper build details, and reproduction steps without posting sensitive file paths or private media publicly.

# Pocket Radio

A tiny, portable internet radio for Windows x64. Pick a station, press **Play**, and watch 24 frequency bands respond to the music. Your library lives in a SQLite file next to the player.

[Download PocketRadio.exe](https://github.com/alexkosau/pocket-radio/releases/latest/download/PocketRadio.exe) · [Portable ZIP](https://github.com/alexkosau/pocket-radio/releases/latest/download/PocketRadio-win64.zip) · [Checksums and release notes](https://github.com/alexkosau/pocket-radio/releases/latest)

![Pocket Radio playing Groove Salad with a live spectrum and the station library](docs/playing.jpg)

## Run it

1. Save the EXE in a writable folder on a Windows 10 or 11 x64 PC. If you downloaded the ZIP, extract it first.
2. Launch `PocketRadio.exe`. It creates `PocketRadio.db` with eight starter stations. Playback starts only when you request it.
3. Double-click a station or select it and press **Enter**. Use **Prev** and **Next** to move through the filtered list.

To upgrade, close the player and replace only the EXE. To move your library, close the app and copy both files. SQLite may create a temporary journal while saving changes.

The Windows binary is unsigned. To verify your download, compare the following output with the matching entry in `SHA256SUMS.txt` on the same release.

```powershell
Get-FileHash .\PocketRadio.exe -Algorithm SHA256
```

## Make it yours

Click the star beside a station to save it as a favorite. Search by name, genre, country or stream URL. Click column headings to sort. Volume, selection, sort order and the favorites filter are saved on normal exit.

![Station editor with a direct MP3 stream address](docs/editor.jpg)

| Shortcut | Action |
| --- | --- |
| Ctrl+N | Add a station |
| Ctrl+F | Search |
| Esc | Clear search and return to the list |
| Enter in the list | Play the selection |
| Space in the list | Toggle favorite |
| F2 in the list | Edit the selection |
| Delete in the list | Ask before deleting |

Use a **direct HTTP or HTTPS MP3 stream**. Station websites, playlist files, HLS and AAC streams are unsupported. If a broadcast ends or fails, press Play to retry. Streams are provided by independent broadcasters and may change or be unavailable in your region. Playing a station connects your computer to its stream provider. Station URLs are stored locally in plain text.

## Build from source

Use Windows x64, PowerShell and the [Zig 0.14.1 Windows x64 archive](https://ziglang.org/download/0.14.1/zig-x86_64-windows-0.14.1.zip). Extract the compiler, open PowerShell at the repository root, and run the following, adjusting the compiler path as needed.

```powershell
.\build.ps1 -Zig 'C:\Tools\zig-x86_64-windows-0.14.1\zig.exe'
.\dist\PocketRadio.exe
```

If Zig is on PATH, run `.\build.ps1` without arguments. The script generates an import library for Windows SQLite in `build/` and copies only the executable into `dist/`. No Visual Studio, separate Windows SDK, or external codec installation is required.

## How it works

- **main.zig** manages SQLite queries, station data and preferences via Windows' `winsqlite3.dll`.
- **ui.c** and **radio.rc** implement a Unicode Win32 dialog with common controls and a GDI display.
- **audio.c** downloads with WinHTTP on a worker thread, buffers compressed audio, decodes MP3 frames, and sends PCM samples to WinMM waveOut. A 512-point FFT drives the spectrum before volume scaling.
- **minimp3.h** is the [minimp3](https://github.com/lieff/minimp3) decoder, embedded under its [CC0 dedication](https://creativecommons.org/publicdomain/zero/1.0/). Its original notice is included in the header.

## License

Pocket Radio is available under the [MIT License](LICENSE). The bundled minimp3 decoder retains its own CC0 dedication.

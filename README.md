<p align="center"><img src="icons/radio.svg" width="80" alt=""></p>
<h1 align="center">Pocket Radio</h1>
<p align="center"><strong>Internet radio in a 97.5 KiB Windows app</strong><br>
One portable EXE · Windows 10 and 11 x64 · No installer</p>

<p align="center">
  <strong><a href="https://github.com/alexkosau/pocket-radio/releases/latest/download/PocketRadio.exe">Download PocketRadio.exe</a></strong> &nbsp;·&nbsp;
  <a href="https://github.com/alexkosau/pocket-radio/releases/latest/download/PocketRadio-win64.zip">Portable ZIP</a> &nbsp;·&nbsp;
  <a href="https://github.com/alexkosau/pocket-radio/releases/latest">Release notes &amp; checksums</a>
</p>

Carry your stations on a USB drive or turn a mini PC connected to speakers into an internet radio. Pocket Radio starts with eight stations. Double-click one to listen, or add your own MP3 stream.

![Pocket Radio playing Groove Salad with a live spectrum and the station library](docs/playing.jpg)

## What fits in 97.5 KiB?

The **99,840-byte executable** includes the MP3 decoder, a 24-band live spectrum analyzer, and a native Windows player with search, favorites, and keyboard controls. It follows your Windows light or dark theme and adjusts to larger text.

Your stations and settings live in a separate `PocketRadio.db` beside the EXE. The starter database takes about **24 KiB**, bringing the two files to roughly **122 KiB** before you grow your collection.

## Start listening

1. **Save the player** in a writable folder on your PC or USB drive. If you chose the ZIP, extract it first.
2. **Open `PocketRadio.exe`** with an internet connection. Select a station and press **Enter**. Use **Prev** and **Next** to step through your filtered list.
3. **Take your library with you.** Close the app before unplugging the drive or copying the two files. On another PC, open the same EXE to pick up your saved favorites and volume.

**Upgrading?** Close the app and replace only the EXE. Keep `PocketRadio.db`. SQLite may create a temporary journal while saving changes.

<details>
<summary>Verify the unsigned Windows download</summary>

Compare the output below with the matching entry in [SHA256SUMS.txt](https://github.com/alexkosau/pocket-radio/releases/latest/download/SHA256SUMS.txt) for the latest release.

```powershell
Get-FileHash .\PocketRadio.exe -Algorithm SHA256
```

</details>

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

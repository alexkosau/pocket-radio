param([string] $Zig = 'zig.exe')
$ErrorActionPreference = 'Stop'
$Zig = (Get-Command $Zig -CommandType Application -ErrorAction Stop).Source
Push-Location $PSScriptRoot
try {
    $version = & $Zig version
    if ($version -ne '0.14.1') { Write-Warning "Tested with Zig 0.14.1, found $version" }
    New-Item -ItemType Directory -Force build,dist | Out-Null
    & $Zig dlltool -m i386:x86-64 -d winsqlite3.def -l build/winsqlite3.lib
    if ($LASTEXITCODE) { throw 'Import library failed' }
    & $Zig build-exe main.zig ui.c audio.c radio.rc build/winsqlite3.lib -target x86_64-windows-gnu -lc -luxtheme -ldwmapi -ladvapi32 -lwinmm -lwinhttp -luser32 -lgdi32 -lcomctl32 -lkernel32 -O ReleaseSmall --subsystem windows '-femit-bin=build/PocketRadio.exe'
    if ($LASTEXITCODE) { throw 'Build failed' }
    Copy-Item build/PocketRadio.exe dist/PocketRadio.exe -Force
    Get-FileHash dist/PocketRadio.exe -Algorithm SHA256
} finally { Pop-Location }

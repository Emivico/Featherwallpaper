param(
    [string]$CompilerBin
)
$ErrorActionPreference = 'Stop'
if ($CompilerBin) {
    $compiler = (Get-Item -LiteralPath (Join-Path $CompilerBin 'x86_64-w64-mingw32-clang++.exe')).FullName
} else {
    $compiler = (Get-Command x86_64-w64-mingw32-clang++.exe -CommandType Application -ErrorAction Stop).Source
}
$windres = Join-Path (Split-Path $compiler) 'x86_64-w64-mingw32-windres.exe'
$out = Join-Path $PSScriptRoot 'build'
New-Item -ItemType Directory -Path $out -Force | Out-Null
$resource = Join-Path $out ('resources-' + [guid]::NewGuid() + '.o')
Push-Location $PSScriptRoot
try {
    & $windres Wallpaper.rc $resource
    if ($LASTEXITCODE -ne 0) { throw 'Could not compile application resources.' }
    $flags = @('-std=c++17', '-O2', '-Wall', '-Wextra', '-Wno-missing-field-initializers',
        '-fstack-protector-strong', '-static', '-s', '-municode', '-mwindows',
        '-Wl,--nxcompat,--dynamicbase,--high-entropy-va,--no-insert-timestamp')
    & $compiler @flags Lite.cpp $resource -lavifil32 -lwindowscodecs -lole32 -lgdi32 -lcomdlg32 -lshell32 -ldwmapi -ld2d1 -ldwrite -lwtsapi32 -luuid -o "$out\Featherwallpaper.exe"
    if ($LASTEXITCODE -ne 0) { throw 'Could not build the wallpaper player.' }
    Get-FileHash -Algorithm SHA256 -LiteralPath "$out\Featherwallpaper.exe"
} finally {
    if (Test-Path -LiteralPath $resource) { Remove-Item -LiteralPath $resource }
    Pop-Location
}

param(
    [switch]$Clean,
    [switch]$RebuildToolchain
)

$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$src = Join-Path $root 'src'
$build = Join-Path $root 'build'
$dist = Join-Path $root 'dist'
$exe = Join-Path $dist '证件照尺寸调整.exe'

$toolRoot = Join-Path $env:TEMP 'opencode\mingw-i686'
$toolBin = Join-Path $toolRoot 'mingw32\bin'
$gxx = Join-Path $toolBin 'i686-w64-mingw32-g++.exe'
$windres = Join-Path $toolBin 'windres.exe'

$url = 'https://gh-proxy.com/https://github.com/niXman/mingw-builds-binaries/releases/download/13.2.0-rt_v11-rev1/i686-13.2.0-release-win32-dwarf-msvcrt-rt_v11-rev1.7z'

if ($RebuildToolchain -and (Test-Path -LiteralPath $toolRoot)) {
    Remove-Item -Recurse -Force -LiteralPath $toolRoot
}

if (-not (Test-Path -LiteralPath $gxx)) {
    $arc = Join-Path $env:TEMP 'opencode\mingw-i686.7z'
    if (-not (Test-Path -LiteralPath $arc)) {
        Write-Host 'Downloading i686 toolchain (~86 MB, one time)...'
        & curl.exe -L --fail --retry 5 --retry-delay 3 -o $arc $url
        if (-not (Test-Path -LiteralPath $arc)) { throw 'toolchain download failed' }
    }
    Write-Host 'Extracting toolchain...'
    New-Item -ItemType Directory -Force -Path $toolRoot | Out-Null
    & "$env:SystemRoot\System32\tar.exe" -xf $arc -C $toolRoot
    if (-not (Test-Path -LiteralPath $gxx)) {
        $found = Get-ChildItem -LiteralPath $toolRoot -Recurse -Filter 'i686-w64-mingw32-g++.exe' |
            Select-Object -First 1
        if ($found) {
            $toolBin = Split-Path -Parent $found.FullName
            $gxx = $found.FullName
            $windres = Join-Path $toolBin 'windres.exe'
        } else {
            throw 'toolchain extraction failed'
        }
    }
}

New-Item -ItemType Directory -Force -Path $build, $dist | Out-Null
if ($Clean) {
    Get-ChildItem -LiteralPath $build -Force | Remove-Item -Recurse -Force -ErrorAction SilentlyContinue
    if (Test-Path -LiteralPath $exe) { Remove-Item -Force -LiteralPath $exe }
}

$icon = Join-Path $src 'res\app.ico'
if (-not (Test-Path -LiteralPath $icon)) {
    & (Join-Path $root 'tools\make_icon.ps1')
}

$resObj = Join-Path $build 'app_res.o'
Push-Location $src
try {
    & $windres --codepage=65001 -i app.rc -o $resObj
    if ($LASTEXITCODE -ne 0) { throw 'windres failed (resource compile)' }
} finally {
    Pop-Location
}

$defs = @(
    '-DWINVER=0x0501',
    '-D_WIN32_WINNT=0x0501',
    '-D_WIN32_IE=0x0600',
    '-DUNICODE',
    '-D_UNICODE',
    '-DNOMINMAX'
)
$flags = @(
    '-std=c++17',
    '-O2',
    '-s',
    '-mwindows',
    '-static',
    '-static-libgcc',
    '-static-libstdc++'
) + $defs
$libs = @(
    '-lgdiplus',
    '-lcomctl32',
    '-lole32',
    '-loleaut32',
    '-luuid',
    '-lshell32',
    '-lcomdlg32',
    '-lgdi32',
    '-luser32',
    '-lkernel32'
)

Write-Host 'Compiling...'
& $gxx @flags (Join-Path $src 'main.cpp') (Join-Path $src 'photo.cpp') `
    (Join-Path $src 'xp_compat.cpp') $resObj -o $exe @libs `
    '-Wl,--major-subsystem-version,5' '-Wl,--minor-subsystem-version,1'
if ($LASTEXITCODE -ne 0) { throw 'compile failed' }

$item = Get-Item -LiteralPath $exe
Write-Output ('OK -> {0} ({1:N0} KB)' -f $item.FullName, ($item.Length / 1KB))

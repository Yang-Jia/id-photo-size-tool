$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root 'build'
$gxx = Join-Path $env:TEMP 'opencode\mingw-i686\mingw32\bin\i686-w64-mingw32-g++.exe'

if (-not (Test-Path -LiteralPath $gxx)) {
    $toolRoot = Join-Path $env:TEMP 'opencode\mingw-i686'
    $found = Get-ChildItem -LiteralPath $toolRoot -Recurse -Filter 'i686-w64-mingw32-g++.exe' -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($found) {
        $gxx = $found.FullName
    } else {
        throw 'Toolchain not found. Run build.ps1 first.'
    }
}

New-Item -ItemType Directory -Force -Path $build | Out-Null

$flags = @(
    '-std=c++17',
    '-O2',
    '-DWINVER=0x0501',
    '-D_WIN32_WINNT=0x0501',
    '-DNOMINMAX',
    '-static',
    '-static-libgcc',
    '-static-libstdc++'
)
$libs = @('-lgdiplus', '-lgdi32', '-luser32', '-lkernel32')

$targets = @(
    @{ Src = 'test_photo.cpp'; Out = 'test_photo.exe' },
    @{ Src = 'test_edge.cpp'; Out = 'test_edge.exe' }
)

foreach ($t in $targets) {
    & $gxx @flags (Join-Path $root ('tests\' + $t.Src)) (Join-Path $root 'src\photo.cpp') `
        -o (Join-Path $build $t.Out) @libs
    if ($LASTEXITCODE -ne 0) { throw ('build failed: ' + $t.Out) }
    Write-Output ('built ' + (Join-Path $build $t.Out))
}

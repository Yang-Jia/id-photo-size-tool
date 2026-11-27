param(
    [string]$Exe = (Join-Path (Split-Path -Parent $PSScriptRoot) 'dist\证件照尺寸调整.exe')
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public class NativeUi {
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern IntPtr FindWindow(string cls, string title);
    [DllImport("user32.dll")]
    public static extern IntPtr GetDlgItem(IntPtr h, int id);
    [DllImport("user32.dll")]
    public static extern IntPtr SendMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")]
    public static extern bool PostMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")]
    public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")]
    public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")]
    public static extern bool ShowWindow(IntPtr h, int cmd);
    [DllImport("user32.dll")]
    public static extern bool SetProcessDPIAware();
    [StructLayout(LayoutKind.Sequential)]
    public struct RECT { public int Left, Top, Right, Bottom; }
}
'@

[NativeUi]::SetProcessDPIAware() | Out-Null

$root = Split-Path -Parent $PSScriptRoot
$work = Join-Path $env:TEMP 'phototest\ui'
$outDir = Join-Path $work '处理后的照片'
New-Item -ItemType Directory -Force -Path $work | Out-Null
Get-ChildItem -LiteralPath $work -Filter *.jpg | Remove-Item -Force -ErrorAction SilentlyContinue
if (Test-Path -LiteralPath $outDir) { Remove-Item -LiteralPath $outDir -Recurse -Force }

$reg = 'HKCU:\Software\PhotoSizeTool'
if (-not (Test-Path $reg)) { New-Item -Path $reg | Out-Null }
Set-ItemProperty -Path $reg -Name SameAsSource -Value 1 -Type DWord
Set-ItemProperty -Path $reg -Name Preset -Value 0 -Type DWord

$seed = Join-Path $env:TEMP 'phototest\src\big 4000x3000.jpg'
if (-not (Test-Path -LiteralPath $seed)) { throw 'run tests/test_photo.exe first' }
$input = Join-Path $work 'ui input.jpg'
Copy-Item -LiteralPath $seed -Destination $input -Force

$p = Start-Process -FilePath $Exe -ArgumentList ('"' + $input + '"') -PassThru
Start-Sleep -Seconds 3

$hwnd = [IntPtr]::Zero
for ($i = 0; $i -lt 40; $i++) {
    $p.Refresh()
    if ($p.HasExited) { break }
    if ($p.MainWindowHandle -ne [IntPtr]::Zero) { $hwnd = $p.MainWindowHandle; break }
    Start-Sleep -Milliseconds 250
}
if ($p.HasExited) { throw "app exited early, code=$($p.ExitCode)" }
if ($hwnd -eq [IntPtr]::Zero) { $p.Kill(); throw 'main window not found' }

function Capture([string]$path) {
    [NativeUi]::ShowWindow($hwnd, 9) | Out-Null
    [NativeUi]::SetForegroundWindow($hwnd) | Out-Null
    Start-Sleep -Milliseconds 700
    $r = New-Object NativeUi+RECT
    [NativeUi]::GetWindowRect($hwnd, [ref]$r) | Out-Null
    $w = $r.Right - $r.Left
    $h = $r.Bottom - $r.Top
    $bmp = New-Object System.Drawing.Bitmap($w, $h)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($r.Left, $r.Top, 0, 0, (New-Object System.Drawing.Size($w, $h)))
    $g.Dispose()
    $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    return @($w, $h)
}

$size = Capture (Join-Path $root 'build\ui_before.png')
Write-Output "window=$($size[0])x$($size[1])"

$start = [NativeUi]::GetDlgItem($hwnd, 1032)
if ($start -eq [IntPtr]::Zero) { $p.Kill(); throw 'start button not found' }
[NativeUi]::SendMessage($start, 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
Start-Sleep -Seconds 4

$size = Capture (Join-Path $root 'build\ui_after.png')
Write-Output "after=$($size[0])x$($size[1])"

$out = Join-Path $outDir 'ui input_1寸.jpg'
Write-Output "output_exists=$(Test-Path -LiteralPath $out)"
if (Test-Path -LiteralPath $out) {
    $img = [System.Drawing.Image]::FromFile($out)
    Write-Output "output_size=$($img.Width)x$($img.Height) dpi=$($img.HorizontalResolution)x$($img.VerticalResolution)"
    $img.Dispose()
}

[NativeUi]::PostMessage($hwnd, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
Start-Sleep -Seconds 1
if (-not $p.HasExited) { $p.Kill() }
Write-Output 'ui smoke done'

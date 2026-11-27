param(
    [string]$Exe = (Join-Path (Split-Path -Parent $PSScriptRoot) 'dist\证件照尺寸调整.exe')
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

Add-Type -TypeDefinition @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public class Ui {
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h, int id);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, EntryPoint = "SendMessageW")]
    public static extern IntPtr SendW(IntPtr h, uint m, IntPtr w, string s);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, EntryPoint = "SendMessageW")]
    public static extern IntPtr SendM(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, EntryPoint = "SendMessageW")]
    public static extern IntPtr SendT(IntPtr h, uint m, IntPtr w, StringBuilder l);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
}
'@

[Ui]::SetProcessDPIAware() | Out-Null

$root = Split-Path -Parent $PSScriptRoot
$work = Join-Path $env:TEMP 'phototest\flow'
$outDir = Join-Path $work '处理后的照片'
New-Item -ItemType Directory -Force -Path $work | Out-Null
Get-ChildItem -LiteralPath $work -Filter *.jpg | Remove-Item -Force -ErrorAction SilentlyContinue
if (Test-Path -LiteralPath $outDir) { Remove-Item -LiteralPath $outDir -Recurse -Force }

$reg = 'HKCU:\Software\PhotoSizeTool'
if (-not (Test-Path $reg)) { New-Item -Path $reg | Out-Null }
Set-ItemProperty -Path $reg -Name SameAsSource -Value 1 -Type DWord
Set-ItemProperty -Path $reg -Name Preset -Value 0 -Type DWord
Set-ItemProperty -Path $reg -Name CustW -Value 295 -Type DWord
Set-ItemProperty -Path $reg -Name CustH -Value 413 -Type DWord

$seed = Join-Path $env:TEMP 'phototest\src\big 4000x3000.jpg'
if (-not (Test-Path -LiteralPath $seed)) { throw 'run tests/test_photo.exe first' }
$input = Join-Path $work 'flow input.jpg'
$input2 = Join-Path $work 'flow second.jpg'
Copy-Item -LiteralPath $seed -Destination $input -Force
Copy-Item -LiteralPath $seed -Destination $input2 -Force

function Launch([string[]]$fileArgs) {
    $quoted = @()
    foreach ($a in $fileArgs) { $quoted += ('"' + $a + '"') }
    if ($quoted.Count -gt 0) {
        $proc = Start-Process -FilePath $Exe -ArgumentList $quoted -PassThru
    } else {
        $proc = Start-Process -FilePath $Exe -PassThru
    }
    for ($i = 0; $i -lt 40; $i++) {
        $proc.Refresh()
        if ($proc.HasExited) { throw "app exited early, code=$($proc.ExitCode)" }
        if ($proc.MainWindowHandle -ne [IntPtr]::Zero) { return $proc }
        Start-Sleep -Milliseconds 250
    }
    throw 'window not found'
}

function Click([IntPtr]$hwnd, [int]$id) {
    $c = [Ui]::GetDlgItem($hwnd, $id)
    if ($c -eq [IntPtr]::Zero) { throw "control $id missing" }
    [Ui]::PostMessage($c, 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
    Start-Sleep -Milliseconds 250
}

function SetText([IntPtr]$hwnd, [int]$id, [string]$text) {
    [Ui]::SendW([Ui]::GetDlgItem($hwnd, $id), 0x000C, [IntPtr]::Zero, $text) | Out-Null
}

function Text([IntPtr]$hwnd, [int]$id) {
    $sb = New-Object System.Text.StringBuilder(512)
    [Ui]::SendT([Ui]::GetDlgItem($hwnd, $id), 0x000D, [IntPtr]512, $sb) | Out-Null
    return $sb.ToString()
}

function Capture([IntPtr]$hwnd, [string]$path) {
    [Ui]::ShowWindow($hwnd, 9) | Out-Null
    [Ui]::SetForegroundWindow($hwnd) | Out-Null
    Start-Sleep -Milliseconds 600
    $r = New-Object Ui+RECT
    [Ui]::GetWindowRect($hwnd, [ref]$r) | Out-Null
    $w = $r.Right - $r.Left
    $h = $r.Bottom - $r.Top
    $bmp = New-Object System.Drawing.Bitmap($w, $h)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($r.Left, $r.Top, 0, 0, (New-Object System.Drawing.Size($w, $h)))
    $g.Dispose()
    $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
}

$app = Launch @($input, $input2)
Start-Sleep -Milliseconds 600
$hwnd = $app.MainWindowHandle
Write-Output "argv_status_ok=$((Text $hwnd 1041).Contains('2'))"

SetText $hwnd 1014 '320'
SetText $hwnd 1015 '240'
Click $hwnd 1013
Start-Sleep -Milliseconds 300
Click $hwnd 1032
Start-Sleep -Seconds 5
Write-Output "custom_status_ok=$((Text $hwnd 1041).Contains('2'))"
foreach ($name in @('flow input_320x240.jpg', 'flow second_320x240.jpg')) {
    $outFile = Join-Path $outDir $name
    if (Test-Path -LiteralPath $outFile) {
        $img = [System.Drawing.Image]::FromFile($outFile)
        Write-Output "$name -> $($img.Width)x$($img.Height) @ $($img.HorizontalResolution)dpi"
        $img.Dispose()
    } else {
        Write-Output "$name -> MISSING"
    }
}
Click $hwnd 1032
Start-Sleep -Seconds 2
$skipStatus = Text $hwnd 1041
Write-Output "skip_status_ok=$($skipStatus.Contains('2') -and -not $skipStatus.Contains('成功'))"
Write-Output "no_duplicate_output=$((Get-ChildItem -LiteralPath $outDir -Filter 'flow input_320x240*.jpg').Count -eq 1)"

Click $hwnd 1011
Start-Sleep -Milliseconds 300
Click $hwnd 1032
Start-Sleep -Seconds 5
Write-Output "resize_status_ok=$((Text $hwnd 1041).Contains('2'))"
Write-Output "resize_output_ok=$(Test-Path -LiteralPath (Join-Path $outDir 'flow input_2寸.jpg'))"

Click $hwnd 1013
Start-Sleep -Milliseconds 250

Capture $hwnd (Join-Path $root 'build\ui_custom.png')

[Ui]::PostMessage($hwnd, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
Start-Sleep -Seconds 1
$app.Refresh()
if (-not $app.HasExited) { $app.Kill() }

$key = 'HKCU:\Software\PhotoSizeTool'
if (Test-Path $key) {
    $s = Get-ItemProperty $key
    Write-Output "reg_preset=$($s.Preset) reg_w=$($s.CustW) reg_h=$($s.CustH)"
}

$app2 = Launch @()
Start-Sleep -Milliseconds 600
$hwnd2 = $app2.MainWindowHandle
Write-Output "reload_w=$(Text $hwnd2 1014) reload_h=$(Text $hwnd2 1015)"
$checked = [Ui]::SendM([Ui]::GetDlgItem($hwnd2, 1013), 0x00F0, [IntPtr]::Zero, [IntPtr]::Zero)
Write-Output "reload_custom_radio=$checked"
Capture $hwnd2 (Join-Path $root 'build\ui_reload.png')
[Ui]::PostMessage($hwnd2, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
Start-Sleep -Seconds 1
$app2.Refresh()
if (-not $app2.HasExited) { $app2.Kill() }

Write-Output 'flow test done'

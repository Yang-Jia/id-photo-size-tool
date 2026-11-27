param(
    [string]$Exe = (Join-Path (Split-Path -Parent $PSScriptRoot) 'dist\证件照尺寸调整.exe')
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

Add-Type -TypeDefinition @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public class UiF {
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h, int id);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, EntryPoint = "SendMessageW")]
    public static extern IntPtr SendW(IntPtr h, uint m, IntPtr w, string s);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, EntryPoint = "SendMessageW")]
    public static extern IntPtr SendM(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, EntryPoint = "SendMessageW")]
    public static extern IntPtr SendT(IntPtr h, uint m, IntPtr w, StringBuilder l);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
}
'@

$root = Split-Path -Parent $PSScriptRoot
$base = Join-Path $env:TEMP 'phototest\foldertest'
if (Test-Path -LiteralPath $base) { Remove-Item -LiteralPath $base -Recurse -Force }
New-Item -ItemType Directory -Force -Path $base | Out-Null

$seed = Join-Path $env:TEMP 'phototest\src\big 4000x3000.jpg'
if (-not (Test-Path -LiteralPath $seed)) { throw 'run tests/test_photo.exe first' }

$tree = Join-Path $base 'tree'
$oldOut = Join-Path $tree '处理后的照片'
New-Item -ItemType Directory -Force -Path (Join-Path $tree 'a\b'), (Join-Path $tree 'c'), $oldOut | Out-Null
Copy-Item $seed (Join-Path $tree 'top.jpg')
Copy-Item $seed (Join-Path $tree 'a\one.jpg')
Copy-Item $seed (Join-Path $tree 'a\b\one.jpg')
Copy-Item $seed (Join-Path $tree 'a\b\two.jpg')
Copy-Item $seed (Join-Path $tree 'c\中文 名字.jpg')
Copy-Item $seed (Join-Path $oldOut 'old.jpg')
Set-Content -LiteralPath (Join-Path $tree 'notimage.txt') -Value 'x'

$reg = 'HKCU:\Software\PhotoSizeTool'
if (-not (Test-Path $reg)) { New-Item -Path $reg | Out-Null }
Set-ItemProperty -Path $reg -Name SameAsSource -Value 1 -Type DWord
Set-ItemProperty -Path $reg -Name Preset -Value 0 -Type DWord
Set-ItemProperty -Path $reg -Name CustW -Value 295 -Type DWord
Set-ItemProperty -Path $reg -Name CustH -Value 413 -Type DWord

function Text([IntPtr]$h, [int]$id) {
    $sb = New-Object System.Text.StringBuilder(512)
    [UiF]::SendT([UiF]::GetDlgItem($h, $id), 0x000D, [IntPtr]512, $sb) | Out-Null
    return $sb.ToString()
}

function WaitDone([IntPtr]$h, [int]$seconds) {
    $sw = [Diagnostics.Stopwatch]::StartNew()
    while ($sw.Elapsed.TotalSeconds -lt $seconds) {
        Start-Sleep -Milliseconds 250
        $s = Text $h 1041
        if ($s.Contains('完成') -or $s.Contains('取消')) { return $s }
    }
    return (Text $h 1041)
}

$p = Start-Process -FilePath $Exe -ArgumentList @('"' + $tree + '"') -PassThru
for ($i = 0; $i -lt 80; $i++) {
    $p.Refresh()
    if ($p.MainWindowHandle -ne [IntPtr]::Zero) { break }
    Start-Sleep -Milliseconds 200
}
$h = $p.MainWindowHandle
Start-Sleep -Milliseconds 900

$list = [UiF]::GetDlgItem($h, 1002)
$count = [UiF]::SendM($list, 0x1004, [IntPtr]::Zero, [IntPtr]::Zero)
Write-Output "list_count_ok=$([int]$count -eq 5) (got $count)"

[UiF]::PostMessage([UiF]::GetDlgItem($h, 1032), 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
$status = WaitDone $h 60
Write-Output "run_ok=$($status.Contains('成功 5') -and $status.Contains('失败 0'))"
$status = $null

$files = Get-ChildItem -LiteralPath $oldOut -File
Write-Output "flat_count_ok=$($files.Count -eq 6) (got $($files.Count))"
Write-Output "no_subdir_ok=$((Get-ChildItem -LiteralPath $oldOut -Directory).Count -eq 0)"
Write-Output "dup_numbered_ok=$(Test-Path -LiteralPath (Join-Path $oldOut 'one_1寸(2).jpg'))"
Write-Output "old_kept_ok=$(Test-Path -LiteralPath (Join-Path $oldOut 'old.jpg'))"

[UiF]::PostMessage([UiF]::GetDlgItem($h, 1032), 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
Start-Sleep -Seconds 2
Write-Output "skip_ok=$((Text $h 1041).Contains('已完成的 5'))"
Write-Output "skip_no_new_files=$(((Get-ChildItem -LiteralPath $oldOut -File).Count) -eq 6)"

$custom = Join-Path $base 'customout'
New-Item -ItemType Directory -Force -Path $custom | Out-Null
[UiF]::PostMessage([UiF]::GetDlgItem($h, 1022), 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
Start-Sleep -Milliseconds 300
[UiF]::SendW([UiF]::GetDlgItem($h, 1020), 0x000C, [IntPtr]::Zero, $custom) | Out-Null
[UiF]::PostMessage([UiF]::GetDlgItem($h, 1011), 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
Start-Sleep -Milliseconds 300
[UiF]::PostMessage([UiF]::GetDlgItem($h, 1032), 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
$status = WaitDone $h 60
Write-Output "custom_run_ok=$($status.Contains('成功 5'))"
Write-Output "custom_flat_ok=$((Get-ChildItem -LiteralPath $custom -File).Count -eq 5)"
$customNoSub = -not (Test-Path -LiteralPath (Join-Path $custom '处理后的照片'))
Write-Output "custom_no_subdir_ok=$customNoSub"

[UiF]::PostMessage($h, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null
Start-Sleep -Seconds 1
$p.Refresh()
if (-not $p.HasExited) { $p.Kill() }
Write-Output 'folder test done'

param(
    [string]$Out = (Join-Path (Split-Path -Parent $PSScriptRoot) 'src\res\app.ico')
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

function New-RoundedPath([single]$x, [single]$y, [single]$w, [single]$h, [single]$r) {
    $p = New-Object System.Drawing.Drawing2D.GraphicsPath
    $d = $r * 2
    $p.AddArc($x, $y, $d, $d, 180, 90)
    $p.AddArc($x + $w - $d, $y, $d, $d, 270, 90)
    $p.AddArc($x + $w - $d, $y + $h - $d, $d, $d, 0, 90)
    $p.AddArc($x, $y + $h - $d, $d, $d, 90, 90)
    $p.CloseFigure()
    return $p
}

function New-IconFrame([int]$s) {
    $bmp = New-Object System.Drawing.Bitmap($s, $s, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::AntiAlias
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g.Clear([System.Drawing.Color]::Transparent)

    $k = $s / 48.0
    $bgPath = New-RoundedPath 0 0 $s $s (10 * $k)
    $c1 = [System.Drawing.Color]::FromArgb(255, 63, 135, 236)
    $c2 = [System.Drawing.Color]::FromArgb(255, 32, 84, 190)
    $p1 = New-Object System.Drawing.PointF(0, 0)
    $p2 = New-Object System.Drawing.PointF($s, $s)
    $brush = New-Object System.Drawing.Drawing2D.LinearGradientBrush($p1, $p2, $c1, $c2)
    $g.FillPath($brush, $bgPath)

    $card = New-RoundedPath (8 * $k) (8 * $k) ($s - 16 * $k) ($s - 16 * $k) (4 * $k)
    $g.FillPath([System.Drawing.Brushes]::White, $card)

    $blue = New-Object System.Drawing.SolidBrush([System.Drawing.Color]::FromArgb(255, 34, 87, 190))
    $hd = 11 * $k
    $g.FillEllipse($blue, (0.5 * $s - $hd / 2), (17 * $k), $hd, $hd)
    $sw = 22 * $k
    $sh = 12 * $k
    $g.FillEllipse($blue, (0.5 * $s - $sw / 2), (26 * $k), $sw, $sh)
    $g.Dispose()

    $rect = New-Object System.Drawing.Rectangle(0, 0, $s, $s)
    $data = $bmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $stride = $data.Stride
    $buf = New-Object byte[] ($stride * $s)
    [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $buf, 0, $buf.Length)
    $bmp.UnlockBits($data)
    $bmp.Dispose()

    $ms = New-Object System.IO.MemoryStream
    $bw = New-Object System.IO.BinaryWriter($ms)
    $maskRow = [int]([math]::Ceiling($s / 32.0) * 4)
    $maskSize = $maskRow * $s
    $bw.Write([UInt32]40)
    $bw.Write([Int32]$s)
    $bw.Write([Int32]($s * 2))
    $bw.Write([UInt16]1)
    $bw.Write([UInt16]32)
    $bw.Write([UInt32]0)
    $bw.Write([UInt32]($s * $s * 4 + $maskSize))
    $bw.Write([Int32]0)
    $bw.Write([Int32]0)
    $bw.Write([UInt32]0)
    $bw.Write([UInt32]0)
    for ($y = $s - 1; $y -ge 0; $y--) {
        $bw.Write($buf, $y * $stride, $s * 4)
    }
    $zeros = New-Object byte[] $maskSize
    $bw.Write($zeros)
    $bw.Flush()
    $bytes = $ms.ToArray()
    $bw.Close()
    $ms.Close()
    return , $bytes
}

$sizes = @(16, 32, 48, 64, 256)
$frames = @()
foreach ($s in $sizes) {
    $frames += , (New-IconFrame $s)
}

$dir = Split-Path -Parent $Out
if (-not (Test-Path -LiteralPath $dir)) {
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
}

$stream = [System.IO.File]::Create($Out)
$bw = New-Object System.IO.BinaryWriter($stream)
$bw.Write([UInt16]0)
$bw.Write([UInt16]1)
$bw.Write([UInt16]$sizes.Count)
$offset = 6 + 16 * $sizes.Count
for ($i = 0; $i -lt $sizes.Count; $i++) {
    $s = $sizes[$i]
    $dim = if ($s -ge 256) { 0 } else { $s }
    $bw.Write([Byte]$dim)
    $bw.Write([Byte]$dim)
    $bw.Write([Byte]0)
    $bw.Write([Byte]0)
    $bw.Write([UInt16]1)
    $bw.Write([UInt16]32)
    $bw.Write([UInt32]$frames[$i].Length)
    $bw.Write([UInt32]$offset)
    $offset += $frames[$i].Length
}
foreach ($f in $frames) {
    $bw.Write($f)
}
$bw.Close()
$stream.Close()

Write-Output ("icon written: {0} ({1:N0} bytes)" -f $Out, (Get-Item -LiteralPath $Out).Length)

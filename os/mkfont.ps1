# The reading font for Starnet OS's reader (10 Dec 2026, Vereonix: "in a normal reading font"): Noto Sans rendered into a C
# header, 16 shades a pixel, ASCII 32 to 126, three sizes. Run once on a PC with the font; the header is kept.
#   powershell -NoProfile -File handset\os\mkfont.ps1 -Font <NotoSans-Regular.ttf>
# Noto Sans: Copyright The Noto Project Authors, SIL Open Font License 1.1 (https://openfontlicense.org).
param([Parameter(Mandatory)][string]$Font, [string]$Out)
$ErrorActionPreference = 'Stop'
if (-not $Out) { $Out = Join-Path $PSScriptRoot 'readfont.h' }
Add-Type -AssemblyName System.Drawing
$files = New-Object System.Drawing.Text.PrivateFontCollection
$files.AddFontFile((Resolve-Path $Font).Path)
$family = $files.Families[0]
$fmt = [System.Drawing.StringFormat]::GenericTypographic.Clone()
$fmt.FormatFlags = $fmt.FormatFlags -bor [System.Drawing.StringFormatFlags]::MeasureTrailingSpaces
$sb = New-Object System.Text.StringBuilder
[void]$sb.AppendLine('// Made by mkfont.ps1 from Noto Sans (Copyright The Noto Project Authors, SIL Open Font License 1.1). Do not edit.')
[void]$sb.AppendLine('typedef struct { unsigned char w, h, adv; signed char x, y; unsigned int off; } rglyph;')
[void]$sb.AppendLine('typedef struct { const rglyph *g; const unsigned char *bits; int line; } rfont;')
$names = @()
foreach ($size in 20, 24, 30, 38) {
  $f = New-Object System.Drawing.Font($family, [single]$size, [System.Drawing.FontStyle]::Regular, [System.Drawing.GraphicsUnit]::Pixel)
  $side = $size * 3
  $bits = New-Object System.Collections.Generic.List[byte]
  $glyphs = @()
  foreach ($code in 32..126) {
    $ch = [string][char]$code
    $bmp = New-Object System.Drawing.Bitmap($side, $side)
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.Clear([System.Drawing.Color]::Black)
    $g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::AntiAliasGridFit
    $g.DrawString($ch, $f, [System.Drawing.Brushes]::White, [single]$size, [single]($size / 2), $fmt)
    $adv = [int][Math]::Round($g.MeasureString($ch, $f, [System.Drawing.PointF]::new(0, 0), $fmt).Width)
    $g.Dispose()
    $x0 = $side; $y0 = $side; $x1 = -1; $y1 = -1
    $lock = $bmp.LockBits([System.Drawing.Rectangle]::new(0, 0, $side, $side), 'ReadOnly', 'Format32bppArgb')
    $data = New-Object byte[] ($lock.Stride * $side)
    [System.Runtime.InteropServices.Marshal]::Copy($lock.Scan0, $data, 0, $data.Length)
    $stride = $lock.Stride
    $bmp.UnlockBits($lock); $bmp.Dispose()
    for ($y = 0; $y -lt $side; $y++) { for ($x = 0; $x -lt $side; $x++) { if ($data[$y * $stride + $x * 4 + 1] -ge 8) {
      if ($x -lt $x0) { $x0 = $x }; if ($x -gt $x1) { $x1 = $x }; if ($y -lt $y0) { $y0 = $y }; if ($y -gt $y1) { $y1 = $y } } } }
    $off = $bits.Count
    if ($x1 -lt 0) { $glyphs += "{0,0,$adv,0,0,$off}"; continue }
    $w = $x1 - $x0 + 1; $h = $y1 - $y0 + 1
    for ($y = $y0; $y -le $y1; $y++) {
      for ($x = $x0; $x -le $x1; $x += 2) {
        $a = [int][Math]::Round($data[$y * $stride + $x * 4 + 1] / 17)
        $b = 0; if ($x + 1 -le $x1) { $b = [int][Math]::Round($data[$y * $stride + ($x + 1) * 4 + 1] / 17) }
        $bits.Add([byte](($a -shl 4) -bor $b))
      }
    }
    $glyphs += "{$w,$h,$adv,$($x0 - $size),$($y0 - [int][Math]::Floor($size / 2)),$off}"
  }
  [void]$sb.AppendLine("static const unsigned char R${size}_BITS[] = {")
  for ($i = 0; $i -lt $bits.Count; $i += 32) { [void]$sb.AppendLine((($bits.GetRange($i, [Math]::Min(32, $bits.Count - $i))) -join ',') + ',') }
  [void]$sb.AppendLine('};')
  [void]$sb.AppendLine("static const rglyph R${size}_G[95] = { " + ($glyphs -join ',') + ' };')
  $names += "{ R${size}_G, R${size}_BITS, $([int][Math]::Round($size * 1.42)) }"
  Write-Output "size $size : $($bits.Count) bytes"
  $f.Dispose()
}
[void]$sb.AppendLine('static const rfont RFONT[4] = { ' + ($names -join ', ') + ' };      // 20, 24, 30 and 38 pixels')
[System.IO.File]::WriteAllText($Out, $sb.ToString(), (New-Object System.Text.UTF8Encoding($false)))
Write-Output "written $Out"

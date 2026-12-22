# Build W-PDFViewer (native C++). Usage:  .\build.ps1 [-Arch x64|x86]
param([ValidateSet('x64', 'x86')][string]$Arch = 'x64')
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$triple = if ($Arch -eq 'x64') { 'x86_64-w64-mingw32' } else { 'i686-w64-mingw32' }
$bin = Join-Path $root 'tools\llvm-mingw\bin'
$pdfium = Join-Path $root "third_party\pdfium-$Arch"
$out = Join-Path $root "dist\$Arch"
New-Item -ItemType Directory -Force $out | Out-Null

# app.ico จาก PNG (ฝัง PNG หลายขนาดในไฟล์ .ico)
$ico = Join-Path $root 'res\app.ico'
if (-not (Test-Path $ico)) {
  # โลโก้: วาดสดทุกขนาดเพื่อให้คมแม้ขนาด 16px
  Add-Type -AssemblyName System.Drawing
  $sizes = 256, 64, 48, 32, 24, 16
  $pngs = foreach ($s in $sizes) {
    $bmp = New-Object System.Drawing.Bitmap $s, $s
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.SmoothingMode = 'AntiAlias'; $g.TextRenderingHint = 'AntiAliasGridFit'
    # โลโก้แบบไอคอนยุคก่อน: แผ่นเอกสารสีครีมมุมพับ คาดแถบแดงคำว่า PDF มีตราครั่งสีแดงประทับตัว P และริบบิ้นทอง (โปรแกรมวาดโลโก้จากไอคอนนี้เช่นกัน)
    function Pt([double]$u, [double]$v) { New-Object System.Drawing.PointF ([single]($u * $s)), ([single]($v * $s)) }
    function Rgb($r, $gg, $b, $a = 255) { [System.Drawing.Color]::FromArgb($a, $r, $gg, $b) }
    function Poly($pts) { $p = New-Object System.Drawing.Drawing2D.GraphicsPath; $p.AddPolygon([System.Drawing.PointF[]]$pts); $p }
    $ow = [single][Math]::Max(1.0, $s / 60)
    $g.FillEllipse((New-Object System.Drawing.SolidBrush (Rgb 0 0 0 60)), [single](0.10 * $s), [single](0.87 * $s), [single](0.66 * $s), [single](0.10 * $s))
    $g.TranslateTransform([single](0.48 * $s), [single](0.50 * $s)); $g.RotateTransform(-7); $g.TranslateTransform([single](-0.48 * $s), [single](-0.50 * $s))
    # แผ่นกระดาษ
    $sheet = Poly @((Pt 0.20 0.05), (Pt 0.62 0.05), (Pt 0.76 0.19), (Pt 0.76 0.91), (Pt 0.20 0.91))
    $pb = New-Object System.Drawing.Drawing2D.LinearGradientBrush (Pt 0.20 0.04), (Pt 0.78 0.92), (Rgb 255 253 244), (Rgb 230 218 186)
    $brown = New-Object System.Drawing.Pen (Rgb 108 80 38), $ow; $brown.LineJoin = 'Round'
    $g.FillPath($pb, $sheet); $g.DrawPath($brown, $sheet)
    $fold = Poly @((Pt 0.62 0.05), (Pt 0.62 0.19), (Pt 0.76 0.19))
    $fb = New-Object System.Drawing.Drawing2D.LinearGradientBrush (Pt 0.61 0.20), (Pt 0.77 0.04), (Rgb 250 244 222), (Rgb 205 190 150)
    $g.FillPath($fb, $fold); $g.DrawPath($brown, $fold)
    if ($s -ge 32) {  # บรรทัดข้อความบนกระดาษ
      $ln = New-Object System.Drawing.Pen (Rgb 150 128 92 175), ([single][Math]::Max(1.0, $s / 85))
      foreach ($row in @(@(0.27, 0.56), @(0.335, 0.69), @(0.40, 0.69), @(0.79, 0.52), @(0.845, 0.46))) { $g.DrawLine($ln, (Pt 0.27 $row[0]), (Pt $row[1] $row[0])) }
    }
    # แถบแดงคาดกระดาษ ปลายสองข้างพับไปด้านหลัง
    $dark = New-Object System.Drawing.SolidBrush (Rgb 104 6 10)
    $g.FillPath($dark, (Poly @((Pt 0.11 0.70), (Pt 0.20 0.70), (Pt 0.20 0.765)))); $g.FillPath($dark, (Poly @((Pt 0.85 0.70), (Pt 0.76 0.70), (Pt 0.76 0.765))))
    $band = Poly @((Pt 0.11 0.47), (Pt 0.85 0.47), (Pt 0.85 0.70), (Pt 0.11 0.70))
    $rb = New-Object System.Drawing.Drawing2D.LinearGradientBrush (Pt 0 0.46), (Pt 0 0.71), (Rgb 244 74 60), (Rgb 170 14 20)
    $redPen = New-Object System.Drawing.Pen (Rgb 104 6 10), $ow; $redPen.LineJoin = 'Round'
    $g.FillPath($rb, $band); $g.DrawPath($redPen, $band)
    if ($s -ge 32) {
      $g.DrawLine((New-Object System.Drawing.Pen (Rgb 255 255 255 95), ([single][Math]::Max(1.0, $s / 90))), (Pt 0.13 0.497), (Pt 0.83 0.497))
      $font = New-Object System.Drawing.Font 'Arial Black', ([single]($s * 0.185)), ([System.Drawing.FontStyle]::Regular), ([System.Drawing.GraphicsUnit]::Pixel)
      $fmt = New-Object System.Drawing.StringFormat; $fmt.Alignment = 'Center'; $fmt.LineAlignment = 'Center'
      $g.DrawString('PDF', $font, (New-Object System.Drawing.SolidBrush (Rgb 90 0 0 170)), (New-Object System.Drawing.RectangleF ([single](0.075 * $s)), ([single](0.475 * $s)), ([single](0.60 * $s)), ([single](0.25 * $s))), $fmt)
      $g.DrawString('PDF', $font, [System.Drawing.Brushes]::White, (New-Object System.Drawing.RectangleF ([single](0.065 * $s)), ([single](0.462 * $s)), ([single](0.60 * $s)), ([single](0.25 * $s))), $fmt)
    }
    $g.ResetTransform()
    # ริบบิ้นทองใต้ตราครั่ง
    if ($s -ge 24) {
      $gold = New-Object System.Drawing.Drawing2D.LinearGradientBrush (Pt 0.60 0.84), (Pt 0.96 1.0), (Rgb 250 220 120), (Rgb 176 124 14)
      $gp = New-Object System.Drawing.Pen (Rgb 118 80 8), $ow; $gp.LineJoin = 'Round'
      foreach ($tail in @(@((Pt 0.69 0.84), (Pt 0.61 0.975), (Pt 0.68 0.945), (Pt 0.735 0.99), (Pt 0.78 0.86)), @((Pt 0.80 0.86), (Pt 0.835 0.99), (Pt 0.885 0.945), (Pt 0.955 0.965), (Pt 0.88 0.84)))) { $tp = Poly $tail; $g.FillPath($gold, $tp); $g.DrawPath($gp, $tp) }
    }
    # ตราครั่ง: ขอบหยัก เนื้อแดงไล่เฉดจากกลาง วงแหวนใน และตัว P นูน
    $cx = 0.775; $cy = 0.775; $rad = 0.165
    $sealDark = New-Object System.Drawing.SolidBrush (Rgb 132 10 14)
    for ($k = 0; $k -lt 14; $k++) { $ang = $k * 2 * [Math]::PI / 14; $g.FillEllipse($sealDark, [single](($cx + [Math]::Cos($ang) * 0.158 - 0.045) * $s), [single](($cy + [Math]::Sin($ang) * 0.158 - 0.045) * $s), [single](0.09 * $s), [single](0.09 * $s)) }
    $circle = New-Object System.Drawing.Drawing2D.GraphicsPath; $circle.AddEllipse([single](($cx - $rad) * $s), [single](($cy - $rad) * $s), [single](2 * $rad * $s), [single](2 * $rad * $s))
    $pg = New-Object System.Drawing.Drawing2D.PathGradientBrush $circle
    $pg.CenterPoint = (Pt ($cx - 0.05) ($cy - 0.06)); $pg.CenterColor = (Rgb 250 104 88); $pg.SurroundColors = [System.Drawing.Color[]]@((Rgb 150 12 16))
    $g.FillPath($pg, $circle)
    $g.DrawPath((New-Object System.Drawing.Pen (Rgb 92 4 8), $ow), $circle)
    if ($s -ge 24) {
      $g.DrawEllipse((New-Object System.Drawing.Pen (Rgb 255 196 176 130), ([single][Math]::Max(1.0, $s / 110))), [single](($cx - 0.118) * $s), [single](($cy - 0.118) * $s), [single](0.236 * $s), [single](0.236 * $s))
      $sf = New-Object System.Drawing.Font 'Georgia', ([single]($s * 0.20)), ([System.Drawing.FontStyle]::Bold), ([System.Drawing.GraphicsUnit]::Pixel)
      $fm2 = New-Object System.Drawing.StringFormat; $fm2.Alignment = 'Center'; $fm2.LineAlignment = 'Center'
      $g.DrawString('P', $sf, (New-Object System.Drawing.SolidBrush (Rgb 70 0 0 170)), (New-Object System.Drawing.RectangleF ([single](($cx - 0.19) * $s)), ([single](($cy - 0.178) * $s)), ([single](0.40 * $s)), ([single](0.40 * $s))), $fm2)
      $g.DrawString('P', $sf, (New-Object System.Drawing.SolidBrush (Rgb 255 238 190)), (New-Object System.Drawing.RectangleF ([single](($cx - 0.20) * $s)), ([single](($cy - 0.19) * $s)), ([single](0.40 * $s)), ([single](0.40 * $s))), $fm2)
    }

    $g.Dispose()
    $ms = New-Object System.IO.MemoryStream
    $bmp.Save($ms, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
    , $ms.ToArray()
  }
  $fs = [System.IO.File]::Create($ico); $bw = New-Object System.IO.BinaryWriter $fs
  $bw.Write([uint16]0); $bw.Write([uint16]1); $bw.Write([uint16]$sizes.Count)
  $offset = 6 + 16 * $sizes.Count
  for ($i = 0; $i -lt $sizes.Count; $i++) {
    $s = $sizes[$i]
    $bw.Write([byte]($s % 256)); $bw.Write([byte]($s % 256)); $bw.Write([byte]0); $bw.Write([byte]0)
    $bw.Write([uint16]1); $bw.Write([uint16]32); $bw.Write([uint32]$pngs[$i].Length); $bw.Write([uint32]$offset)
    $offset += $pngs[$i].Length
  }
  foreach ($p in $pngs) { $bw.Write($p) }
  $bw.Close()
}

$res = Join-Path $out 'app.res.o'
& "$bin\$triple-windres.exe" -I (Join-Path $root 'res') (Join-Path $root 'res\main.rc') -O coff -o $res
if ($LASTEXITCODE) { throw 'windres failed' }

& "$bin\$triple-clang++.exe" -std=c++17 -O2 -municode -mwindows -static -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 `
  -Wall -Wno-unused-function -Wno-missing-field-initializers `
  -I "$pdfium\include" (Join-Path $root 'src\main.cpp') $res -o (Join-Path $out 'W-PDFViewer.exe') `
  "$pdfium\lib\pdfium.dll.lib" -lgdiplus -lcomdlg32 -lshell32 -lole32 -lgdi32 -luser32 -ladvapi32 -lcrypt32 -lwinspool -lusp10 -lwinhttp
if ($LASTEXITCODE) { throw 'compile failed' }

Copy-Item "$pdfium\bin\pdfium.dll" $out -Force

# Office add-in: ต้องมีทั้ง DLL 64 และ 32 บิตเสมอ เพราะขึ้นกับรุ่นของ Office ไม่ใช่รุ่นของตัวโปรแกรม
foreach ($a in @(@{ t = 'x86_64-w64-mingw32'; n = 'WPDFOffice64.dll' }, @{ t = 'i686-w64-mingw32'; n = 'WPDFOffice32.dll' })) {
  & "$bin\$($a.t)-clang++.exe" -std=c++17 -O2 -shared -static -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 -Wall `
    (Join-Path $root 'src\addin.cpp') (Join-Path $root 'src\addin.def') -o (Join-Path $out $a.n) '-Wl,--kill-at' -lole32 -loleaut32 -luuid -lcomdlg32 -lshell32 -ladvapi32 -luser32
  if ($LASTEXITCODE) { throw "add-in compile failed ($($a.n))" }
}
Get-ChildItem $out -File | Select-Object Name, Length

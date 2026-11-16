# สร้างตัวติดตั้ง W-PDFViewer-Setup.exe (รวมโปรแกรมรุ่น 64 และ 32 บิตไว้ในไฟล์เดียว). Usage:  .\build-setup.ps1
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
& (Join-Path $root 'build.ps1') -Arch x64 | Out-Null
& (Join-Path $root 'build.ps1') -Arch x86 | Out-Null

$bin = Join-Path $root 'tools\llvm-mingw\bin'
$t = 'i686-w64-mingw32'   # ตัวติดตั้งเป็น 32 บิต จะได้รันได้ทั้ง Windows 32 และ 64 บิต
$out = Join-Path $root 'dist\setup'
New-Item -ItemType Directory -Force $out | Out-Null
$flags = '-std=c++17', '-O2', '-municode', '-mwindows', '-static', '-DUNICODE', '-D_UNICODE', '-D_WIN32_WINNT=0x0601', '-Wall'

# ตัวถอนการติดตั้ง (ใช้ไอคอนและ manifest เดียวกับโปรแกรม)
$appRes = Join-Path $out 'app.res.o'
& "$bin\$t-windres.exe" -I (Join-Path $root 'res') (Join-Path $root 'res\app.rc') -O coff -o $appRes
if ($LASTEXITCODE) { throw 'windres (uninstall) failed' }
& "$bin\$t-clang++.exe" @flags (Join-Path $root 'src\uninstall.cpp') $appRes -o (Join-Path $out 'Uninstall.exe') -lshell32 -ladvapi32 -luser32
if ($LASTEXITCODE) { throw 'uninstall compile failed' }

# ตัวติดตั้ง พร้อมไฟล์โปรแกรมที่ฝังเป็น resource
$res = Join-Path $out 'setup.res.o'
Push-Location $root
try { & "$bin\$t-windres.exe" -I $root (Join-Path $root 'res\setup.rc') -O coff -o $res } finally { Pop-Location }
if ($LASTEXITCODE) { throw 'windres (setup) failed' }
& "$bin\$t-clang++.exe" @flags (Join-Path $root 'src\setup.cpp') $res -o (Join-Path $out 'W-PDFViewer-Setup.exe') `
  -lcomctl32 -lshell32 -lole32 -luuid -ladvapi32 -lgdi32 -luser32
if ($LASTEXITCODE) { throw 'setup compile failed' }
Remove-Item $appRes, $res -Force
Get-ChildItem $out -File | Select-Object Name, Length

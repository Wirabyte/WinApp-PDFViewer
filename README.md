# W-PDFViewer

A native Windows PDF viewer and editor written in C++17 with pure Win32, GDI+ and PDFium.
No Electron or web runtime. Runs on Windows 7 and later, 64-bit and 32-bit.

Current version: 1.4

## Features

- Fast open, tabs, single page / two pages / book layout, full screen, dark and light theme, English and Thai UI
- Edit text and images in place (paragraph-level), add text, draw, highlight, sticky notes, stamps, signatures
- Organize pages (reorder, rotate, delete, extract, insert), crop pages, header and footer, page numbers, watermark
- Fill PDF forms, bookmarks (also built from the contents page), links, search
- Password protection (AES-128), reduce file size, permanent redaction, compare two files
- Print dialog with N-up, booklet, odd/even pages, duplex and preview
- Digital signatures are shown and verified (read-only); signing with a certificate is not implemented
- Create PDF from images and Office files, Office add-in ("W-PDF" tab and "Save as W-PDF"), installer wizard

## Layout

```
native/
  src/          main.cpp (the app), ui.h, pdf.h, pdfpost.h, sig.h, lang.h, addin.cpp, setup.cpp, uninstall.cpp
  res/          manifest, resource scripts, fonts (Sarabun, Prompt: SIL OFL 1.1), app.ico
  third_party/  PDFium binaries and headers (bblanchon/pdfium-binaries, chromium/5406: last Windows 7 compatible)
  samples/      test PDFs and screenshots
  build.ps1         builds the app for one architecture
  build-setup.ps1   builds both architectures, the uninstaller and the installer
```

## Building

1. Download a portable **llvm-mingw** release (the `msvcrt` variant, with both `x86_64` and `i686` targets)
   from https://github.com/mstorsjo/llvm-mingw/releases and extract it to `native\tools\llvm-mingw`
   so that `native\tools\llvm-mingw\bin\x86_64-w64-mingw32-clang++.exe` exists.
2. Build the app:

   ```powershell
   cd native
   .\build.ps1 -Arch x64      # or -Arch x86
   ```

   Output: `native\dist\x64\W-PDFViewer.exe` (plus `pdfium.dll` and the Office add-in DLLs).
3. Build the installer (both architectures):

   ```powershell
   .\build-setup.ps1
   ```

   Output: `native\dist\setup\W-PDFViewer-Setup.exe`.

`res\app.ico` is drawn by `build.ps1` when the file is missing; delete it to regenerate the icon.

## Notes for developers

- UI strings are written in Thai as `T(L"...")`; the English text lives in `src\lang.h`. Add every new string there.
- Never modify or remove original PDF page objects: PDFium regenerates the content stream and breaks text positioning.
  Cover them and add new objects instead (see `CoverBox`, `LiftBox`, `MakeTextPath` in `main.cpp`).
- Anything PDFium has no API for (encryption, outlines, internal links, garbage collection) goes through
  `post::RawPdf` in `src\pdfpost.h` via `RewriteDoc`.
- The executable has test switches such as `--shot out.png`, `--run <command ids>`, `--tap x,y`, `--type text`,
  `--find text`, `--print out.pdf`; see the argument parsing in `wWinMain`.
- Bump `APP_VERSION` in `main.cpp` and `VERSION` in `setup.cpp` together.

## Third-party components

- PDFium (BSD 3-Clause, Apache 2.0)
- Sarabun and Prompt fonts (SIL Open Font License 1.1, see `native\res\fonts`)

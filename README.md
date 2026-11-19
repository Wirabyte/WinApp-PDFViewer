<div align="center">

<img src="docs/logo.png" width="128" alt="W-PDFViewer logo">

# W-PDFViewer

**A fast, native PDF viewer and editor for Windows**

โปรแกรมอ่านและแก้ไข PDF สำหรับ Windows เขียนด้วย C++ ล้วน เปิดไฟล์ไว ใช้ได้ตั้งแต่ Windows 7

![Version](https://img.shields.io/badge/version-1.5-c0392b)
![Platform](https://img.shields.io/badge/Windows-7%20and%20later-0078d4)
![Architecture](https://img.shields.io/badge/arch-x64%20%7C%20x86-555)
![Language](https://img.shields.io/badge/C%2B%2B-17-00599c)
![UI](https://img.shields.io/badge/UI-Win32%20%2B%20GDI%2B-6c5ce7)
![Engine](https://img.shields.io/badge/engine-PDFium-e67e22)

<br>

<img src="docs/screen-main.png" width="820" alt="Main window">

</div>

## Why W-PDFViewer

| | |
|---|---|
| **Native** | Pure Win32 and GDI+. No Electron, no browser runtime, no .NET. |
| **Fast** | Opens files instantly, the way desktop programs used to. |
| **Small** | The whole app is one 2.5 MB executable plus `pdfium.dll`. |
| **Compatible** | Runs on Windows 7 and later, 64-bit and 32-bit. |
| **Bilingual** | English and Thai interface, with proper Thai word wrapping and justification. |
| **Private** | Works only on local files. Nothing is uploaded or collected. |

## Features

<table>
<tr>
<td width="50%" valign="top">

### Read
- Tabs, single page, two pages and book layout
- Continuous scrolling, full screen, zoom slider
- Search, text selection and copy
- Clickable links and a Bookmarks panel
- Bookmarks built from the contents page when the file has none
- Dark and light theme, per-monitor DPI

### Edit
- Edit existing text in place, a whole paragraph at a time
- Add text with any installed font, left, centre, right or justified
- Move, resize and delete text and images
- Draw, highlight, sticky notes with author and date
- Ready-made stamps and a signature manager
- Edited text stays searchable
- Undo for everything, page operations included

</td>
<td width="50%" valign="top">

### Pages and documents
- Organize Pages grid: reorder, rotate, delete, extract, insert
- Crop pages, header and footer, page numbers, watermark
- Combine files, split, create PDF from images and Office files
- Export to JPG, Word and text
- Fill PDF forms

### Protect and review
- Password protection with AES 128-bit
- Permanent redaction that really removes the content
- Reduce file size by recompressing images
- Compare two files side by side
- Digital signatures are verified and shown (read-only)

### Print and integrate
- Print dialog with N-up, booklet, odd or even pages, duplex and live preview
- "W-PDF" tab and "Save as W-PDF" in Word, PowerPoint and Excel
- Installer wizard with licence page and in-place update

</td>
</tr>
</table>

> Signing a document with a certificate is not implemented yet.

## Screenshots

<table>
<tr>
<td align="center"><img src="docs/screen-edit.png" width="400" alt="Editing text and images"><br><sub>Edit text and images in place</sub></td>
<td align="center"><img src="docs/screen-organize.png" width="400" alt="Organize Pages"><br><sub>Organize Pages</sub></td>
</tr>
<tr>
<td align="center"><img src="docs/screen-bookmarks.png" width="400" alt="Bookmarks panel in the light theme"><br><sub>Bookmarks panel, light theme</sub></td>
<td align="center"><img src="docs/screen-preferences.png" width="400" alt="Preferences"><br><sub>Preferences</sub></td>
</tr>
<tr>
<td align="center"><img src="native/samples/screens/print-dialog.png" width="400" alt="Print dialog"><br><sub>Print dialog with preview</sub></td>
<td align="center"><img src="docs/screen-setup.png" width="400" alt="Installer wizard"><br><sub>Installer wizard</sub></td>
</tr>
</table>

## Building from source

**1. Get the compiler.** Download a portable [llvm-mingw](https://github.com/mstorsjo/llvm-mingw/releases) release
(the `msvcrt` variant with both `x86_64` and `i686` targets; CI uses the version pinned as `LLVM_MINGW` in `.github/workflows/build.yml`) and extract it so that this file exists:

```
native\tools\llvm-mingw\bin\x86_64-w64-mingw32-clang++.exe
```

**2. Build the app.**

```powershell
cd native
.\build.ps1 -Arch x64      # or -Arch x86
```

The result is `native\dist\x64\W-PDFViewer.exe` with `pdfium.dll` and the Office add-in DLLs beside it.

**3. Build the installer** (both architectures in one file).

```powershell
.\build-setup.ps1
```

The result is `native\dist\setup\W-PDFViewer-Setup.exe`.

No other tools are needed. PDFium binaries and headers are already in `native\third_party`.

## macOS version

The `mac/` folder holds a separate native app for macOS, written in Swift with AppKit and Apple's PDFKit.
It shares no code with the Windows app (that one is pure Win32), but follows the same ideas: native, small and fast.

```bash
cd mac
./build.sh        # needs only the Xcode command line tools
open dist/W-PDFViewer.app
```

The result is a small universal app (Apple silicon and Intel) for macOS 12 and later.
Its window is drawn by the app itself so it looks like the Windows version: document tabs, the All tools / Edit / Convert / Comment
panes, the floating tool strip, the right rail and the zoom slider, in the same colours and fonts.

| Area | On macOS |
|---|---|
| Read | Tabs, zoom, single / two-page / book layout, full screen, dark and light theme, search with match counter, links, bookmarks (also built from the contents page), hand tool |
| Edit | Change existing text a paragraph at a time, add text with font, size, style, alignment and colour, lift any area of a page as a movable picture, insert images, draw, stamps, signature (drawn or from a picture), select, move, resize and delete objects, undo |
| Comment | Highlight, underline, strikethrough, sticky notes, list of all comments in the document |
| Pages | Organize Pages grid, rotate, move, delete, extract, insert, crop, split, combine |
| Decorate | Header and footer, page numbers, watermark (written as real, searchable text) |
| Convert | PDF from images, Word, RTF, OpenDocument, HTML; PowerPoint and Excel through Keynote and Numbers; export to JPG, Word (text only) and plain text |
| Protect | Password (open, set, remove), permanent redaction, digital signatures verified and shown |
| Other | Reduce file size, compare two files, create links, add / rename / delete bookmarks, properties, preferences, print |

`build.sh` also makes `dist/W-PDFViewer.dmg` (the app next to a link to Applications).

How it differs from the Windows app:

- Edited text is covered and rewritten on top, as on Windows. On save the new text, pictures, stamps and signatures are written into the page content, so the new text is searchable. The covered original stays in the file underneath.
- Redaction turns each affected page into a picture, so nothing under the black boxes remains. The text outside the boxes is put back as invisible text and can still be searched and copied.
- Instead of the Office add-in, *Save as W-PDF in Print Dialogs* (app menu or Preferences) adds an entry to the PDF menu of every app's print dialog, Word, Excel and PowerPoint included.
- Dialogs are standard macOS dialogs and printing uses the system print panel (its Layout section has pages per sheet and two-sided printing).

<details>
<summary><b>Why the Mac app has its own PDF structure engine</b></summary>

As soon as the set of pages of a `PDFDocument` changes (delete, reorder, insert, copy a page into another document,
redraw a page into a PDF context), PDFKit re-creates every font when it writes the file, and for many files, for
example everything exported by Word, the text can then no longer be searched or copied. Only annotations and page
attributes (rotation, crop) are safe. PDFKit also keeps a dead copy of the loaded file inside what it writes, and its
Quartz filters make files larger instead of smaller.

So every page operation goes through `mac/Sources/RawPDF.swift`, which builds a new file out of pages of existing
files and copies their objects byte for byte. Header, footer, watermark, edited text and placed pictures are added as
a form XObject painted after the page's own content. It reads files protected with RC4 or AES 128 bit (the kind the
Windows app and PDFKit write). `Compress.swift` re-compresses pictures for *Reduce File Size* and drops the dead copy
after every save.
</details>

The app is signed ad hoc, so it runs on the Mac that built it. Sharing it with other Macs needs a
Developer ID signature and notarization.

Test switches for automated checks: `--shot out.png`, `--password pw` and `--do "step,step"`
(steps are listed in `runTestStep` in `mac/Sources/Tools.swift`).

## Project layout

```
docs/             logo and screenshots used by this README
native/
  src/
    main.cpp        the application (UI, editing, printing, commands)
    ui.h            theme colours, fonts, icons, dialogs
    pdf.h           PDFium document wrapper
    pdfpost.h       low-level PDF rewriter (encryption, outlines, links, garbage collection)
    sig.h           digital signature verification
    lang.h          English translations of the Thai UI strings
    addin.cpp       Office COM add-in
    setup.cpp       installer wizard
    uninstall.cpp   uninstaller
  res/              manifest, resource scripts, fonts, app.ico
  third_party/      PDFium (chromium/5406, the last build that supports Windows 7)
  samples/          test PDFs and screenshots
  build.ps1         builds the app for one architecture
  build-setup.ps1   builds everything and the installer
  refresh-icons.cmd clears the Windows icon cache after the icon changes
```

## Notes for developers

<details>
<summary><b>Interface strings and translation</b></summary>

UI strings are written in Thai as `T(L"...")`. The English text lives in `src\lang.h`.
Every new string needs an entry there, otherwise the English interface shows Thai.
</details>

<details>
<summary><b>Never modify original PDF page objects</b></summary>

When an original page object is changed, moved or removed, PDFium regenerates the content stream
and loses per-character positioning, which mangles other text on the page.
Cover the original with a background-coloured rectangle and add new objects instead.
See `CoverBox`, `LiftBox` and `MakeTextPath` in `main.cpp`.
</details>

<details>
<summary><b>Things PDFium has no API for</b></summary>

Encryption, writing outlines, internal links and dropping unused data go through `post::RawPdf`
in `src\pdfpost.h`. `RewriteDoc` in `main.cpp` saves the document, lets a callback edit the raw
structure, validates the result with PDFium, takes an undo snapshot and reloads the tab.
</details>

<details>
<summary><b>Test switches</b></summary>

The executable accepts switches for automated checks, for example:

```powershell
W-PDFViewer.exe file.pdf --lang en --theme dark --run 1097,1016 --shot out.png
```

| Switch | Purpose |
|---|---|
| `--shot out.png` | quiet mode, save a screenshot of the window and exit |
| `--run id,id` | run command ids in order |
| `--tap x,y` `--dbl x,y` `--drag x1,y1,x2,y2` | simulate mouse input |
| `--type text` `--find text` `--key vk` | simulate keyboard input and search |
| `--saveto out.pdf` | save the document before exiting |
| `--print out.pdf` `--printmode nup4,booklet,gray` | print to Microsoft Print to PDF |
| `--password pw` `--compare file` | password and comparison tests |

See the argument parsing in `wWinMain` for the full list.
</details>

<details>
<summary><b>Releasing a new version</b></summary>

Bump `APP_VERSION` in `main.cpp` and `VERSION` in `setup.cpp` together and merge to `main`.
Then open **Actions > Build > Run workflow** on `main` and enter the same version (for example `1.5`).
The workflow checks the version, builds `W-PDFViewer-Setup.exe` plus portable `W-PDFViewer-x64.zip` and `W-PDFViewer-x86.zip`,
and publishes them as release `v1.5` with generated notes. Every pull request and push to `main` runs the same build
without releasing; its files are under the run's **Artifacts**.
The icon is drawn by `build.ps1` when `res\app.ico` is missing; delete the file to regenerate it.
</details>

## Third-party components

| Component | Licence |
|---|---|
| [PDFium](https://pdfium.googlesource.com/pdfium/) via [pdfium-binaries](https://github.com/bblanchon/pdfium-binaries) | BSD 3-Clause, Apache 2.0 |
| Sarabun and Prompt fonts | SIL Open Font License 1.1 (see `native\res\fonts`) |

<div align="center">
<br>
<sub>Made by Wirabyte</sub>
</div>

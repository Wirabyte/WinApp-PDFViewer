#!/usr/bin/env python3
"""Builds the VBA project files (vbaProject.bin) behind the W-PDF ribbon tab of Word, Excel and PowerPoint for Mac.

Office for Mac has no COM add-ins: a ribbon tab needs a template with customUI XML, and its buttons can only call VBA.
This writes that VBA project from the source text below, without Office: a compound file holding the source code only
(no compiled cache, Office compiles it on first use), as described in MS-OVBA and MS-CFB.

    python3 make_vba.py <output folder>      writes word.bin, excel.bin, powerpoint.bin

The results are checked in under mac/Office; run this again only when the VBA text changes.
"""
import struct, sys, os, uuid

# ---------- the macros ----------
# Everything a button does happens in the AppleScript file the app installs next to the template (it runs outside
# Office's sandbox): the VBA only exports the PDF into Office's own temporary folder and hands over. No text of the
# user interface lives here, so the code page of the project never matters.

COMMON = '''Option Explicit

Private WPDFBusy As Boolean

' Never raises: a script that cannot run (missing file, a call while another one is still showing a dialog) gives "".
Private Function WPDFAsk(ByVal what As String) As String
    On Error Resume Next
    WPDFAsk = ""
    WPDFAsk = AppleScriptTask("WPDFViewer.scpt", "wpdf", what)
End Function

Private Sub WPDFRun(ByVal mode As String)
    Dim target As String, title As String, folder As String, problem As String
    If WPDFBusy Then Exit Sub
    WPDFBusy = True
    On Error GoTo Failed
    If mode = "viewer" Then
        WPDFAsk "viewer"
    ElseIf Not WPDFHasDocument() Then
        WPDFAsk "nodoc"
    Else
        target = WPDFAsk("temp|" & "%BUNDLE%")
        If Len(target) = 0 Then
            MsgBox "The W-PDF tab could not reach W-PDFViewer. Open W-PDFViewer and add the W-PDF tab again.", vbExclamation, "W-PDFViewer"
        Else
            title = WPDFTitle()
            folder = WPDFFolder()
            WPDFExport target
            WPDFAsk mode & "|" & target & "|" & title & "|" & folder
        End If
    End If
    WPDFBusy = False
    Exit Sub
Failed:
    problem = Err.Description
    Resume Report
Report:
    On Error Resume Next
    WPDFAsk "error|" & problem
    WPDFBusy = False
End Sub

Public Sub WPDFPing()
    WPDFAsk "ping"
End Sub

Public Sub WPDFSelfTest()
    WPDFRun "test"
End Sub

Public Sub WPDFCreate(control As Object)
    WPDFRun "open"
End Sub

Public Sub WPDFSaveOnly(control As Object)
    WPDFRun "save"
End Sub

Public Sub WPDFEmail(control As Object)
    WPDFRun "email"
End Sub

Public Sub WPDFOpenViewer(control As Object)
    WPDFRun "viewer"
End Sub
'''

WORD = '''
Private Function WPDFHasDocument() As Boolean
    WPDFHasDocument = Documents.Count > 0
End Function

Private Function WPDFTitle() As String
    WPDFTitle = ActiveDocument.Name
End Function

Private Function WPDFFolder() As String
    WPDFFolder = ActiveDocument.Path
End Function

Private Sub WPDFExport(ByVal target As String)
    ActiveDocument.SaveAs2 FileName:=target, FileFormat:=17
End Sub
'''

EXCEL = '''
Private Function WPDFHasDocument() As Boolean
    WPDFHasDocument = Not (ActiveWorkbook Is Nothing)
End Function

Private Function WPDFTitle() As String
    WPDFTitle = ActiveWorkbook.Name
End Function

Private Function WPDFFolder() As String
    WPDFFolder = ActiveWorkbook.Path
End Function

Private Sub WPDFExport(ByVal target As String)
    ActiveWorkbook.ExportAsFixedFormat Type:=0, Filename:=target
End Sub
'''

POWERPOINT = '''
Private Function WPDFHasDocument() As Boolean
    WPDFHasDocument = Presentations.Count > 0
End Function

Private Function WPDFTitle() As String
    WPDFTitle = ActivePresentation.Name
End Function

Private Function WPDFFolder() As String
    WPDFFolder = ActivePresentation.Path
End Function

' PowerPoint for Mac cannot write a PDF from VBA (SaveAs and SaveCopyAs answer "Invalid enumeration value" for the PDF
' format, ExportAsFixedFormat does not exist), but it can through AppleScript, so the script file asks it to.
Private Sub WPDFExport(ByVal target As String)
    Dim answer As String
    answer = WPDFAsk("ppexport|" & target)
    If answer <> "ok" Then Err.Raise vbObjectError + 1, "WPDF", answer
End Sub
'''

DOC_ATTRS = '''Attribute VB_GlobalNameSpace = False
Attribute VB_Creatable = False
Attribute VB_PredeclaredId = True
Attribute VB_Exposed = True
Attribute VB_TemplateDerived = %s
Attribute VB_Customizable = True
'''


def module_text(name, body, base=None, template=False):
    head = 'Attribute VB_Name = "%s"\n' % name
    if base:
        head += 'Attribute VB_Base = "%s"\n' % base + DOC_ATTRS % ("True" if template else "False")
    return (head + body).replace("\r\n", "\n").replace("\n", "\r\n").encode("cp1252")


# ---------- MS-OVBA 2.4.1 compression ----------

def compress(data):
    out = bytearray(b"\x01")
    for start in range(0, len(data), 4096):
        chunk = data[start:start + 4096]
        body = bytearray()
        i, n = 0, len(chunk)
        while i < n:
            flag, tokens = 0, bytearray()
            for bit in range(8):
                if i >= n:
                    break
                bits = max(4, (i - 1).bit_length()) if i > 0 else 4
                max_len = (0xFFFF >> bits) + 3
                best_len, best_off = 0, 0
                lo = max(0, i - (1 << bits))
                j = i - 1
                while j >= lo:
                    k = 0
                    while k < max_len and i + k < n and chunk[j + k] == chunk[i + k]:
                        k += 1
                    if k > best_len:
                        best_len, best_off = k, i - j
                        if k == max_len:
                            break
                    j -= 1
                if best_len >= 3:
                    tokens += struct.pack("<H", ((best_off - 1) << (16 - bits)) | (best_len - 3))
                    flag |= 1 << bit
                    i += best_len
                else:
                    tokens.append(chunk[i])
                    i += 1
            body.append(flag)
            body += tokens
        if len(body) > 4096:   # does not shrink: stored as it is (only allowed for a full chunk)
            body = bytearray(chunk.ljust(4096, b"\x00"))
            out += struct.pack("<H", 0x3000 | 4095)
        else:
            out += struct.pack("<H", 0xB000 | (len(body) - 1))
        out += body
    return bytes(out)


# ---------- MS-OVBA streams ----------

def rec(rid, data=b""):
    return struct.pack("<HI", rid, len(data)) + data


# The libraries a project lists, in the Windows spelling that Microsoft's own Mac add-ins (Solver.xlam) carry too; Office for
# Mac finds its copies by the GUID. The VBA library and the host application's library are never listed, they are always there.
LIBS = {
    "stdole": r"*\G{00020430-0000-0000-C000-000000000046}#2.0#0#C:\Windows\SysWOW64\stdole2.tlb#OLE Automation",
    "Office": r"*\G{2DF8D04C-5BFA-101B-BDE5-00AA0044DE52}#2.0#0#C:\Program Files\Common Files\Microsoft Shared\OFFICE16\MSO.DLL#Microsoft Office 16.0 Object Library",
}


def dir_stream(project, modules, libs=()):
    """modules: list of (name, is_document); libs: names from LIBS"""
    n = project.encode("cp1252")
    d = rec(0x0001, struct.pack("<I", 1))                 # system kind: 32-bit Windows (what Office for Mac writes too)
    d += rec(0x0002, struct.pack("<I", 0x0409))           # language
    d += rec(0x0014, struct.pack("<I", 0x0409))
    d += rec(0x0003, struct.pack("<H", 1252))             # code page of the text below
    d += rec(0x0004, n)
    d += rec(0x0005) + rec(0x0040)                        # description
    d += rec(0x0006) + rec(0x003D)                        # help file
    d += rec(0x0007, struct.pack("<I", 0))
    d += rec(0x0008, struct.pack("<I", 0))
    d += struct.pack("<HIIH", 0x0009, 4, 1, 1)            # version: the size field covers only its first part
    d += rec(0x000C) + rec(0x003C)                        # constants
    for lib in libs:
        d += rec(0x0016, lib.encode("cp1252")) + rec(0x003E, lib.encode("utf-16-le"))
        if lib == "Normal":   # a reference to another VBA project: Word's Normal template, the base of every ThisDocument
            p = rb"*\CNormal"
            d += rec(0x000E, struct.pack("<I", len(p)) + p + struct.pack("<I", len(p)) + p + struct.pack("<IH", 0, 0))
        else:
            libid = LIBS[lib].encode("cp1252")
            d += rec(0x000D, struct.pack("<I", len(libid)) + libid + struct.pack("<IH", 0, 0))
    d += rec(0x000F, struct.pack("<H", len(modules)))
    d += rec(0x0013, struct.pack("<H", 0xFFFF))
    for name, is_doc in modules:
        a, u = name.encode("cp1252"), name.encode("utf-16-le")
        d += rec(0x0019, a) + rec(0x0047, u)
        d += rec(0x001A, a) + rec(0x0032, u)
        d += rec(0x001C) + rec(0x0048)
        d += rec(0x0031, struct.pack("<I", 0))            # the source starts at the beginning of the module stream
        d += rec(0x001E, struct.pack("<I", 0))
        d += rec(0x002C, struct.pack("<H", 0xFFFF))
        d += rec(0x0022 if is_doc else 0x0021)
        d += rec(0x002B)
    d += rec(0x0010)
    return compress(d)


def protect(project_id, data):
    """MS-OVBA 2.4.3.2 data encryption, used for the three protection values of the PROJECT stream."""
    seed, version = 0x41, 2
    key = sum(project_id.encode("ascii")) & 0xFF
    out = [seed, seed ^ version, seed ^ key]
    unenc1, enc1, enc2 = key, seed ^ key, seed ^ version

    def put(b):
        nonlocal unenc1, enc1, enc2
        e = b ^ ((enc2 + unenc1) & 0xFF)
        out.append(e)
        enc2, enc1, unenc1 = enc1, e, b

    for _ in range((seed & 6) // 2):
        put(0x07)
    for b in struct.pack("<I", len(data)) + data:
        put(b)
    return "".join("%02X" % b for b in out)


def project_stream(project, modules):
    pid = "{" + str(uuid.uuid5(uuid.NAMESPACE_DNS, "wpdfviewer." + project)).upper() + "}"
    lines = ['ID="%s"' % pid]
    lines += [("Document=%s/&H00000000" if is_doc else "Module=%s") % name for name, is_doc in modules]
    lines += ['Name="%s"' % project, 'HelpContextID="0"', 'VersionCompatible32="393222000"',
              'CMG="%s"' % protect(pid, b"\x00\x00\x00\x00"), 'DPB="%s"' % protect(pid, b"\x00"), 'GC="%s"' % protect(pid, b"\xFF"),
              "", "[Host Extender Info]", "&H00000001={3832D640-CF90-11CF-8E43-00A0C911005A};VBE;&H00000000", "", "[Workspace]"]
    lines += ["%s=0, 0, 0, 0, C" % name for name, _ in modules]
    return ("\r\n".join(lines) + "\r\n").encode("cp1252")


def projectwm_stream(modules):
    return b"".join(n.encode("cp1252") + b"\x00" + n.encode("utf-16-le") + b"\x00\x00" for n, _ in modules) + b"\x00\x00"


# ---------- MS-CFB writer (version 3, 512-byte sectors, every small stream in the mini stream) ----------

FREE, END, FATSECT, NOSTREAM = 0xFFFFFFFF, 0xFFFFFFFE, 0xFFFFFFFD, 0xFFFFFFFF


def cfb(tree):
    """tree: {name: bytes or dict}. Returns the compound file."""
    entries = []   # [name, type, left, right, child, data]

    def key(name):
        return (len(name.encode("utf-16-le")), name.upper())

    def add_storage(index, children):
        ids = []
        for name in sorted(children, key=key):
            value = children[name]
            entries.append([name, 1 if isinstance(value, dict) else 2, NOSTREAM, NOSTREAM, NOSTREAM, value])
            ids.append(len(entries) - 1)

        def balance(lo, hi):   # a balanced search tree over the sorted siblings
            if lo > hi:
                return NOSTREAM
            mid = (lo + hi) // 2
            entries[ids[mid]][2] = balance(lo, mid - 1)
            entries[ids[mid]][3] = balance(mid + 1, hi)
            return ids[mid]

        entries[index][4] = balance(0, len(ids) - 1)
        for i in ids:
            if entries[i][1] == 1:
                add_storage(i, entries[i][5])

    entries.append(["Root Entry", 5, NOSTREAM, NOSTREAM, NOSTREAM, None])
    add_storage(0, tree)

    mini, minifat, big = bytearray(), [], []   # big: (entry index, data)
    starts, sizes = {}, {}
    for i, e in enumerate(entries):
        if e[1] != 2:
            continue
        data = e[5]
        sizes[i] = len(data)
        if len(data) == 0:
            starts[i] = END
        elif len(data) < 4096:
            first = len(mini) // 64
            count = (len(data) + 63) // 64
            mini += data.ljust(count * 64, b"\x00")
            minifat += [first + k + 1 for k in range(count - 1)] + [END]
            starts[i] = first
        else:
            big.append((i, data))

    dir_sectors = (len(entries) * 128 + 511) // 512
    minifat_sectors = (len(minifat) * 4 + 511) // 512
    mini_sectors = (len(mini) + 511) // 512
    big_sectors = [(len(d) + 511) // 512 for _, d in big]
    body = dir_sectors + minifat_sectors + mini_sectors + sum(big_sectors)
    fat_sectors = 1
    while fat_sectors * 128 < body + fat_sectors:
        fat_sectors += 1
    assert fat_sectors <= 109

    fat = [FATSECT] * fat_sectors
    pos = fat_sectors

    def chain(count):
        nonlocal pos
        first = pos if count else END
        for k in range(count):
            fat.append(pos + 1 if k < count - 1 else END)
            pos += 1
        return first

    dir_start = chain(dir_sectors)
    minifat_start = chain(minifat_sectors)
    mini_start = chain(mini_sectors)
    for (i, d), count in zip(big, big_sectors):
        starts[i] = chain(count)

    out = bytearray()
    out += bytes.fromhex("D0CF11E0A1B11AE1") + b"\x00" * 16
    out += struct.pack("<HHHHH", 0x003E, 3, 0xFFFE, 9, 6) + b"\x00" * 6
    out += struct.pack("<IIIIIIIII", 0, fat_sectors, dir_start, 0, 0x1000, minifat_start if minifat_sectors else END, minifat_sectors, END, 0)
    out += b"".join(struct.pack("<I", k if k < fat_sectors else FREE) for k in range(109))
    assert len(out) == 512

    out += b"".join(struct.pack("<I", v) for v in fat).ljust(fat_sectors * 512, b"\xFF")
    d = bytearray()
    for i, (name, kind, left, right, child, _) in enumerate(entries):
        raw = name.encode("utf-16-le") + b"\x00\x00"
        start, size = (mini_start, len(mini)) if kind == 5 else ((starts[i], sizes[i]) if kind == 2 else (0, 0))
        d += raw.ljust(64, b"\x00") + struct.pack("<HBBIII", len(raw), kind, 1, left, right, child) + b"\x00" * 16
        d += struct.pack("<IQQIQ", 0, 0, 0, start, size)
    while len(d) % 512:
        d += b"\x00" * 64 + struct.pack("<HBBIII", 0, 0, 0, NOSTREAM, NOSTREAM, NOSTREAM) + b"\x00" * 16 + struct.pack("<IQQIQ", 0, 0, 0, 0, 0)
    out += d
    out += b"".join(struct.pack("<I", v) for v in minifat).ljust(minifat_sectors * 512, b"\xFF")
    out += bytes(mini).ljust(mini_sectors * 512, b"\x00")
    for (_, data), count in zip(big, big_sectors):
        out += data.ljust(count * 512, b"\x00")
    return bytes(out)


def vba_project(app):
    code = "WPDF"
    if app == "word":
        bundle, body = "com.microsoft.Word", WORD
        modules = [("ThisDocument", True), (code, False)]
        texts = {"ThisDocument": module_text("ThisDocument", "", "1Normal.ThisDocument", template=True)}
    elif app == "excel":
        bundle, body = "com.microsoft.Excel", EXCEL
        modules = [("ThisWorkbook", True), ("Sheet1", True), (code, False)]
        texts = {"ThisWorkbook": module_text("ThisWorkbook", "", "0{00020819-0000-0000-C000-000000000046}"),
                 "Sheet1": module_text("Sheet1", "", "0{00020820-0000-0000-C000-000000000046}")}
    else:
        bundle, body = "com.microsoft.Powerpoint", POWERPOINT
        modules = [(code, False)]
        texts = {}
    texts[code] = module_text(code, COMMON.replace("%BUNDLE%", bundle) + body)
    project = "WPDFAddin"
    libs = ["stdole", "Normal", "Office"] if app == "word" else ["stdole", "Office"]
    vba = {"dir": dir_stream(project, modules, libs), "_VBA_PROJECT": struct.pack("<HHBH", 0x61CC, 0xFFFF, 0, 0)}
    for name, _ in modules:
        vba[name] = compress(texts[name])
    return cfb({"VBA": vba, "PROJECT": project_stream(project, modules), "PROJECTwm": projectwm_stream(modules)})


if __name__ == "__main__":
    folder = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(folder, exist_ok=True)
    for app in ("word", "excel", "powerpoint"):
        data = vba_project(app)
        with open(os.path.join(folder, app + ".bin"), "wb") as f:
            f.write(data)
        print(app, len(data), "bytes")

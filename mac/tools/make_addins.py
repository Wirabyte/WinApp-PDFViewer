#!/usr/bin/env python3
"""Builds the Office add-in files of the W-PDF ribbon tab for Mac: W-PDF.dotm (Word), W-PDF.xlam (Excel), W-PDF.ppam (PowerPoint),
once with English and once with Thai labels.

    python3 make_addins.py <output folder>      writes en/W-PDF.* and th/W-PDF.*

Needs python-pptx (only for the empty presentation inside the PowerPoint add-in). The results are checked in under
mac/Office; the app copies the set of the user's language into Office's Startup folders. Run again when the labels or the
VBA text in make_vba.py change.
"""
import io, os, sys, zipfile
from make_vba import vba_project

TEXT = {
    "en": dict(g1="Create W-PDF", b1="Create PDF", t1="Save this document as a PDF and open it in W-PDFViewer",
               b2="Save as PDF only", t2="Save this document as a PDF without opening it",
               g2="Create and Email", b3="Create and Attach to Email", t3="Create a PDF and attach it to a new email message",
               b4="Open W-PDFViewer", t4="Open W-PDFViewer to edit, sign, combine or convert PDF files"),
    "th": dict(g1="สร้าง W-PDF", b1="สร้าง PDF", t1="บันทึกเอกสารนี้เป็น PDF แล้วเปิดใน W-PDFViewer",
               b2="บันทึกเป็น PDF อย่างเดียว", t2="บันทึกเอกสารนี้เป็น PDF โดยไม่เปิดไฟล์",
               g2="สร้างและส่งอีเมล", b3="สร้างและแนบอีเมล", t3="สร้าง PDF แล้วแนบในอีเมลใหม่",
               b4="เปิด W-PDFViewer", t4="เปิด W-PDFViewer เพื่อแก้ไข เซ็น รวม หรือแปลงไฟล์ PDF"),
}

HEAD = '<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n'
REL_NS = "http://schemas.openxmlformats.org/package/2006/relationships"
OFFICE_REL = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
UI_REL = '<Relationship Id="rIdWpdfUi" Type="http://schemas.microsoft.com/office/2007/relationships/ui/extensibility" Target="customUI/customUI14.xml"/>'
VBA_REL = '<Relationship Id="rIdWpdfVba" Type="http://schemas.microsoft.com/office/2006/relationships/vbaProject" Target="vbaProject.bin"/>'
BIN_TYPE = '<Default Extension="bin" ContentType="application/vnd.ms-office.vbaProject"/>'


def ribbon(lang):
    """The same tab, groups and buttons as the Windows add-in (native/src/addin.cpp). Mac Office has no backstage entry."""
    t = TEXT[lang]

    def button(bid, label, tip, image, action):
        return '<button id="%s" size="large" label="%s" screentip="%s" supertip="%s" imageMso="%s" onAction="%s"/>' % (bid, label, label, tip, image, action)

    return (HEAD + '<customUI xmlns="http://schemas.microsoft.com/office/2009/07/customui"><ribbon><tabs><tab id="wpdfTab" label="W-PDF">'
            + '<group id="wpdfCreate" label="%s">' % t["g1"]
            + button("wpdfCreateOpen", t["b1"], t["t1"], "FileSaveAsPdfOrXps", "WPDFCreate")
            + button("wpdfCreateOnly", t["b2"], t["t2"], "FileSave", "WPDFSaveOnly")
            + '</group><group id="wpdfEmail" label="%s">' % t["g2"]
            + button("wpdfAttach", t["b3"], t["t3"], "FileSendAsAttachment", "WPDFEmail")
            + '</group><group id="wpdfApp" label="W-PDFViewer">'
            + button("wpdfOpenApp", t["b4"], t["t4"], "FileOpen", "WPDFOpenViewer")
            + "</group></tab></tabs></ribbon></customUI>")


def package(parts):
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as z:
        for name, data in parts.items():
            z.writestr(name, data)
    return buf.getvalue()


def types(overrides):
    return (HEAD + '<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
            '<Default Extension="xml" ContentType="application/xml"/>' + BIN_TYPE
            + "".join('<Override PartName="%s" ContentType="%s"/>' % o for o in overrides) + "</Types>")


def root_rels(main):
    return HEAD + '<Relationships xmlns="%s"><Relationship Id="rId1" Type="%s/officeDocument" Target="%s"/>%s</Relationships>' % (REL_NS, OFFICE_REL, main, UI_REL)


def word(lang):
    return package({
        "[Content_Types].xml": types([("/word/document.xml", "application/vnd.ms-word.template.macroEnabledTemplate.main+xml")]),
        "_rels/.rels": root_rels("word/document.xml"),
        "word/document.xml": HEAD + '<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:body><w:p/><w:sectPr/></w:body></w:document>',
        "word/_rels/document.xml.rels": HEAD + '<Relationships xmlns="%s">%s</Relationships>' % (REL_NS, VBA_REL),
        "word/vbaProject.bin": vba_project("word"),
        "customUI/customUI14.xml": ribbon(lang),
    })


def excel(lang):
    main = "http://schemas.openxmlformats.org/spreadsheetml/2006/main"
    return package({
        "[Content_Types].xml": types([("/xl/workbook.xml", "application/vnd.ms-excel.addin.macroEnabled.main+xml"),
                                      ("/xl/worksheets/sheet1.xml", "application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml")]),
        "_rels/.rels": root_rels("xl/workbook.xml"),
        "xl/workbook.xml": HEAD + '<workbook xmlns="%s" xmlns:r="%s"><workbookPr codeName="ThisWorkbook"/><sheets><sheet name="Sheet1" sheetId="1" r:id="rId1"/></sheets></workbook>' % (main, OFFICE_REL),
        "xl/_rels/workbook.xml.rels": HEAD + '<Relationships xmlns="%s"><Relationship Id="rId1" Type="%s/worksheet" Target="worksheets/sheet1.xml"/>%s</Relationships>' % (REL_NS, OFFICE_REL, VBA_REL),
        "xl/worksheets/sheet1.xml": HEAD + '<worksheet xmlns="%s"><sheetPr codeName="Sheet1"/><sheetData/></worksheet>' % main,
        "xl/vbaProject.bin": vba_project("excel"),
        "customUI/customUI14.xml": ribbon(lang),
    })


def powerpoint(lang):
    """An empty presentation made by python-pptx, turned into an add-in: other main content type, plus the VBA project and the ribbon."""
    import pptx
    buf = io.BytesIO()
    pptx.Presentation().save(buf)
    src = zipfile.ZipFile(buf)
    parts = {}
    for name in src.namelist():
        data = src.read(name)
        if name == "[Content_Types].xml":
            s = data.decode("utf-8").replace("application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml",
                                             "application/vnd.ms-powerpoint.addin.macroEnabled.main+xml")
            # the template already uses the "bin" extension for printer settings, so the VBA project is named by its path
            s = s.replace("</Types>", '<Override PartName="/ppt/vbaProject.bin" ContentType="application/vnd.ms-office.vbaProject"/></Types>')
            data = s.encode("utf-8")
        elif name == "_rels/.rels":
            data = data.decode("utf-8").replace("</Relationships>", UI_REL + "</Relationships>").encode("utf-8")
        elif name == "ppt/_rels/presentation.xml.rels":
            data = data.decode("utf-8").replace("</Relationships>", VBA_REL + "</Relationships>").encode("utf-8")
        parts[name] = data
    parts["ppt/vbaProject.bin"] = vba_project("powerpoint")
    parts["customUI/customUI14.xml"] = ribbon(lang)
    return package(parts)


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    for lang in TEXT:
        os.makedirs(os.path.join(out, lang), exist_ok=True)
        for name, make in (("W-PDF.dotm", word), ("W-PDF.xlam", excel), ("W-PDF.ppam", powerpoint)):
            data = make(lang)
            with open(os.path.join(out, lang, name), "wb") as f:
                f.write(data)
            print(lang, name, len(data), "bytes")

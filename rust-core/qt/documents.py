"""Local document text and first-sheet value conversion, without macros."""
import csv
import html
import json
import re
import sys
import zipfile
from pathlib import Path
from xml.etree import ElementTree as ET
from xml.sax.saxutils import escape


def xml(archive, name):
    if archive.getinfo(name).file_size > 64 * 1024 * 1024:
        raise ValueError("文件過大")
    return ET.fromstring(archive.read(name))


def letters(column):
    name = ""
    while column:
        column, i = divmod(column - 1, 26)
        name = chr(65 + i) + name
    return name


def read_sheet(path):
    ext = path.suffix.lower()
    if ext in (".csv", ".tsv"):
        with path.open(encoding="utf-8-sig", newline="") as f:
            return list(csv.reader(f, delimiter="," if ext == ".csv" else "\t"))
    if ext == ".json":
        data = json.loads(path.read_text(encoding="utf-8-sig"))
        if isinstance(data, list) and all(isinstance(row, dict) for row in data):
            keys = list(dict.fromkeys(k for row in data for k in row))
            return [keys] + [[str(row.get(k, "")) for k in keys] for row in data]
        if not isinstance(data, list) or not all(isinstance(row, list) for row in data):
            raise ValueError("需要 JSON 表格陣列")
        return [list(map(str, row)) for row in data]
    rows = []
    with zipfile.ZipFile(path) as z:
        if ext == ".ods":
            table = xml(z, "content.xml").find(".//{*}table")
            for row in table.iterfind("{*}table-row"):
                values = []
                for cell in row:
                    repeat = int(next((v for k, v in cell.attrib.items() if k.endswith("}number-columns-repeated")), "1"))
                    if len(values) + repeat > 16384:
                        raise ValueError("欄數超出範圍")
                    values += ["".join(cell.itertext())] * repeat
                repeats = int(next((v for k, v in row.attrib.items() if k.endswith("}number-rows-repeated")), "1"))
                if repeats > 10000:
                    raise ValueError("重複列數超出範圍")
                rows.extend([values] * repeats)
        else:
            shared = []
            if "xl/sharedStrings.xml" in z.namelist():
                shared = ["".join(s.itertext()) for s in xml(z, "xl/sharedStrings.xml")]
            for row in xml(z, "xl/worksheets/sheet1.xml").iterfind(".//{*}row"):
                values = []
                for cell in row.iterfind("{*}c"):
                    index = 0
                    for ch in re.match("[A-Z]*", cell.get("r", ""))[0]:
                        index = index * 26 + ord(ch) - 64
                    if index > 16384:
                        raise ValueError("欄數超出範圍")
                    values += [""] * (index - len(values) - 1)
                    value = cell.findtext("{*}v", "")
                    if cell.get("t") == "s":
                        value = shared[int(value)]
                    elif cell.get("t") == "inlineStr":
                        value = "".join(cell.itertext())
                    values.append(value)
                rows.append(values)
    return rows


def office(path, rows):
    rel = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
    package = "http://schemas.openxmlformats.org/package/2006/relationships"
    main = "http://schemas.openxmlformats.org/"
    with zipfile.ZipFile(path, "x", zipfile.ZIP_DEFLATED) as z:
        if path.suffix == ".docx":
            target, kind = "word/document.xml", "wordprocessingml.document"
            body = "".join(f'<w:p><w:r><w:t xml:space="preserve">{escape(line)}</w:t></w:r></w:p>' for line in rows)
            z.writestr(target, f'<w:document xmlns:w="{main}wordprocessingml/2006/main"><w:body>{body}</w:body></w:document>')
            more = ""
        else:
            target, kind = "xl/workbook.xml", "spreadsheetml.sheet"
            sheet = main + "spreadsheetml/2006/main"
            z.writestr(target, f'<workbook xmlns="{sheet}" xmlns:r="{rel}"><sheets><sheet name="Table" sheetId="1" r:id="r1"/></sheets></workbook>')
            z.writestr("xl/_rels/workbook.xml.rels", f'<Relationships xmlns="{package}"><Relationship Id="r1" Type="{rel}/worksheet" Target="worksheets/sheet1.xml"/></Relationships>')
            with z.open("xl/worksheets/sheet1.xml", "w") as f:
                f.write(f'<worksheet xmlns="{sheet}"><sheetData>'.encode())
                for n, row in enumerate(rows, 1):
                    cells = "".join(f'<c r="{letters(i)}{n}" t="inlineStr"><is><t xml:space="preserve">{escape(v)}</t></is></c>' for i, v in enumerate(row, 1))
                    f.write(f'<row r="{n}">{cells}</row>'.encode())
                f.write(b"</sheetData></worksheet>")
            more = '<Override PartName="/xl/worksheets/sheet1.xml" ContentType="application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml"/>'
        z.writestr("_rels/.rels", f'<Relationships xmlns="{package}"><Relationship Id="r1" Type="{rel}/officeDocument" Target="{target}"/></Relationships>')
        z.writestr("[Content_Types].xml", f'<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Override PartName="/{target}" ContentType="application/vnd.openxmlformats-officedocument.{kind}.main+xml"/>{more}</Types>')


def convert(src, dst):
    if dst is None and src.suffix.lower() in (".xlsx", ".ods"):
        for row in read_sheet(src)[:500]:
            print("\t".join(row)[:1024])
        return
    if src.suffix.lower() in (".docx", ".odt"):
        with zipfile.ZipFile(src) as z:
            root = xml(z, "word/document.xml" if src.suffix.lower() == ".docx" else "content.xml")
            text = "\n".join("".join(p.itertext()) for p in root.iterfind(".//{*}p"))
            if dst is None:
                print(text[:262144])
            else:
                dst.write_text(text, encoding="utf-8")
        return
    fmt = dst.suffix
    if fmt == ".docx":
        return office(dst, src.read_text(encoding="utf-8-sig").splitlines())
    rows = read_sheet(src)
    if fmt == ".xlsx":
        return office(dst, rows)
    if fmt == ".ods":
        with zipfile.ZipFile(dst, "x") as z:
            mime = "application/vnd.oasis.opendocument.spreadsheet"
            z.writestr("mimetype", mime)
            ns = "urn:oasis:names:tc:opendocument:xmlns:"
            z.writestr("META-INF/manifest.xml", f'<manifest:manifest xmlns:manifest="{ns}manifest:1.0" manifest:version="1.2"><manifest:file-entry manifest:full-path="/" manifest:media-type="{mime}"/><manifest:file-entry manifest:full-path="content.xml" manifest:media-type="text/xml"/></manifest:manifest>')
            body = "".join("<table:table-row>" + "".join(f'<table:table-cell office:value-type="string"><text:p>{escape(v)}</text:p></table:table-cell>' for v in row) + "</table:table-row>" for row in rows)
            z.writestr("content.xml", f'<office:document-content xmlns:office="{ns}office:1.0" xmlns:table="{ns}table:1.0" xmlns:text="{ns}text:1.0" office:version="1.2"><office:body><office:spreadsheet><table:table table:name="Table">{body}</table:table></office:spreadsheet></office:body></office:document-content>')
        return
    with dst.open("x", encoding="utf-8", newline="") as f:
        if fmt in (".csv", ".tsv"):
            csv.writer(f, delimiter="," if fmt == ".csv" else "\t").writerows(rows)
        elif fmt == ".json":
            json.dump(rows, f, ensure_ascii=False, indent=2)
        elif fmt == ".html":
            f.write('<meta charset="utf-8"><table>')
            for row in rows:
                f.write("<tr>" + "".join("<td>" + html.escape(v) + "</td>" for v in row) + "</tr>")
            f.write("</table>")
        elif fmt == ".md":
            for i, row in enumerate(rows):
                f.write("| " + " | ".join(v.replace("|", r"\|").replace("\n", "<br>") for v in row) + " |\n")
                if i == 0:
                    f.write("|" + "---|" * len(row) + "\n")


if __name__ == "__main__":
    try:
        convert(Path(sys.argv[1]), Path(sys.argv[2]) if len(sys.argv) > 2 else None)
    except Exception as error:
        sys.exit(str(error))

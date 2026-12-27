"""Sample a local CAD model, export the minimum occupied slice and build an offline report."""

import argparse
import base64
import hashlib
from html import escape
import json
import math
from pathlib import Path
import sys
import uuid

from zerix_ai import Zerix, ZerixError


def number(value, places=3):
    """Keep enough precision to distinguish thin features and small errors."""
    if value is None:
        return "—"
    if not math.isfinite(value):
        raise ZerixError("Invalid numeric section result.")
    if value and (abs(value) < 10 ** -places or abs(value) >= 1e9):
        return f"{value:.5g}"
    return f"{value:,.{places}f}".rstrip("0").rstrip(".")


def checked_bytes(path, result):
    if path.is_symlink() or not path.is_file() or path.name != result["output"]:
        raise ZerixError("Expected an exported workspace file.")
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != result["sha256"]:
        raise ZerixError("An export changed before the report was complete.")
    return data


def chart(rows, active):
    """One bar per equal-width interval. Only its midpoint was measured."""
    top = max(r["areaMm2"] for r in rows) or 1
    step = 702 / len(rows)
    items = ['<svg viewBox="0 0 810 260" role="group" aria-label="مساحت در هر مقطع" dir="ltr">']
    for i in range(5):
        y = 18 + 50 * i
        value = top * (4 - i) / 4
        items.append(f'<path d="M92 {y}h702" stroke="#d3e2e8"/>'
                     f'<text x="84" y="{y+4}" text-anchor="end">{number(value, 1)}</text>')
    # Limit tick density for large series and always show both ends.
    label_every = max(1, math.ceil(len(rows) / 6))
    for i, row in enumerate(rows):
        x = 92 + i * step
        height = 200 * row["areaMm2"] / top
        offset = number(row["offsetMm"], 5)
        title = f'{offset} mm · {number(row["areaMm2"])} mm²'
        selected = ' class="selected"' if i == active else ""
        items.append(f'<g data-index="{i}"{selected} role="button" tabindex="0" aria-label="{title}">'
                     f'<title>{title}</title><rect x="{x}" y="14" width="{step}" height="208" fill="transparent"/>'
                     f'<rect class="bar" x="{x+step*.08}" y="{218-height}" width="{step*.84}" height="{height}"/>'
                     f'<circle cx="{x+step/2}" cy="{218-height}" r="3.8"/></g>')
        if i in (0, len(rows) - 1) or (i % label_every == 0 and len(rows) - 1 - i >= label_every):
            items.append(f'<text x="{x+step/2}" y="241" text-anchor="middle">{offset}</text>')
    return "".join(items) + "</svg>"


STYLE = """
*{box-sizing:border-box}body{margin:0;background:#f1f5f7;color:#19384c;font:15px/1.8 Tahoma,Arial,sans-serif}
main{width:min(1190px,96%);margin:22px auto 50px}
header{background:#12354c;color:white;border-radius:12px;padding:20px 24px}
header small{color:#99e3df;letter-spacing:3px;font:bold 13px Arial}
h1,h2,p{margin:0}h1{font-size:26px;margin:6px 0}h2{font-size:17px}
header p{color:#d2e7ec;overflow-wrap:anywhere}a{color:#086a78}p,h2{line-height:1.9}
section,article,.sheet,.notice{background:white;border:1px solid #d6e1e6;border-radius:11px;padding:16px 20px}
.notice{margin:14px 0;background:#fff7e6;border-color:#eed6a9;color:#75430f}
.grid,.stats{display:grid;grid-template-columns:1fr 1fr;gap:14px;margin:14px 0}
.stats{grid-template-columns:repeat(4,1fr)}article strong,.metric{display:block;color:#076576;font-size:23px}
bdi,td,output,svg{font-family:Arial,sans-serif;font-variant-numeric:tabular-nums}
bdi,output,td{direction:ltr;unicode-bidi:isolate}small,.hint{color:#58707f;font-size:13px}
.plot{direction:ltr}svg{width:100%;display:block;overflow:visible;margin:12px 0 2px}
svg text{font-size:13px;fill:#415c70}g[data-index],tbody tr{cursor:pointer}
.bar{fill:#208398}circle{fill:#135367;stroke:white;stroke-width:1.6}
g.selected .bar,g.selected circle{fill:#da6d30}g:hover .bar,g:focus .bar{fill:#284c65}
.control{display:flex;align-items:center;gap:14px;margin-top:8px}input{flex:1;accent-color:#086a78;min-width:80px}
button{color:white;background:#12677a;padding:8px 18px;font:inherit;border:0;border-radius:6px;cursor:pointer}
button:disabled{opacity:.5}.line{display:flex;align-items:center;justify-content:space-between;gap:10px;flex-wrap:wrap}
dl{display:grid;grid-template-columns:1fr auto;margin:12px 0 0}dt,dd{border-top:1px solid #dfebef;padding:5px 0;margin:0}
dd{direction:ltr;font-family:Arial,sans-serif;font-weight:600}img{display:block;max-width:100%;height:auto;margin:8px auto}
table{width:100%;border-collapse:collapse;white-space:nowrap;margin-top:15px}
th,td{text-align:center;padding:7px 10px;border-bottom:1px solid #dbe5e8}th{background:#183c53;color:white;font-size:13px}
tr:nth-child(even){background:#f4f8fa}tbody tr.selected{background:#ffeadb;color:#77350e}
.scroll{overflow:auto}footer{margin-top:16px;word-break:break-all;color:#516c7c}
@media(min-width:950px){.review{grid-template-columns:2fr 1fr}}
@media(max-width:850px){.stats{grid-template-columns:repeat(2,1fr)}.grid{grid-template-columns:1fr}}
@media(max-width:540px){.stats{grid-template-columns:1fr}section,article{padding:10px}.control{gap:6px}}
@media print{body{background:white;font-size:12px}main{width:100%;margin:0}.control{display:none}
section,article,tr{break-inside:avoid}.scroll{overflow:visible}th,td{padding:3px;color:#12354c}.grid{grid-template-columns:1fr 1fr}}
"""

# Read preformatted values from the static table. No model data is executed as code.
SCRIPT = """
const slider=document.querySelector('#position'), rows=Array.from(document.querySelectorAll('tbody tr'));
const bars=Array.from(document.querySelectorAll('g[data-index]'));
function select(i){
  if(i<0||i>=rows.length)return;
  slider.value=i;
  rows.forEach((tr,j)=>{
    tr.classList.toggle('selected',j===i);
    bars[j].classList.toggle('selected',j===i);
    bars[j].setAttribute('aria-pressed',j===i);
  });
  document.querySelectorAll('[data-field]').forEach(node=>{
    node.textContent=rows[i].cells[Number(node.dataset.field)].textContent;
  });
  slider.setAttribute('aria-valuetext',bars[i].getAttribute('aria-label'));
  document.querySelector('#prev').disabled=i===0;
  document.querySelector('#next').disabled=i===rows.length-1;
}
rows.forEach((tr,i)=>{
  tr.addEventListener('click',()=>select(i));
  bars[i].addEventListener('click',()=>select(i));
  bars[i].addEventListener('keydown',e=>{
    if(e.key==='Enter'||e.key===' '){e.preventDefault();select(i);}
  });
});
slider.addEventListener('input',()=>select(Number(slider.value)));
document.querySelector('#prev').addEventListener('click',()=>select(Number(slider.value)-1));
document.querySelector('#next').addEventListener('click',()=>select(Number(slider.value)+1));
document.querySelector('#controls').removeAttribute('hidden');
select(Number(slider.value));
"""


def report_html(study, filename, digest, svg, prefix):
    rows = study["rows"]
    minimum = study["minOccupiedSample"]
    active = (minimum or 1) - 1
    axis = escape(study["axis"])
    scope = f'قطعهٔ {int(study["selectedId"])}' if study["selectedId"] else "کل مونتاژ"
    labels = ["نمونه", "موقعیت (mm)", "مساحت (mm²)", "محیط (mm)", "قطعات", "ناحیه‌ها",
              "حفره‌ها", "مرکز سطح (mm)", "کمینهٔ ممان (mm⁴)", "بیشینهٔ ممان (mm⁴)"]
    table = []
    for row in rows:
        center = row["centroidMm"]
        # Only round display noise. The JSON file retains all measured digits.
        coordinates = "، ".join(number(0 if abs(n)<1e-10 else n) for n in center) if center else "—"
        table.append([int(row["sample"]), number(row["offsetMm"], 5), number(row["areaMm2"]),
                      number(row["perimeterMm"]), int(row["components"]), int(row["regions"]),
                      int(row["holes"]), coordinates, number(row["iMinMm4"]), number(row["iMaxMm4"])])
    heads = "".join(f'<th scope="col">{label}</th>' for label in labels)
    body = []
    for i, fields in enumerate(table):
        selected = ' class="selected"' if i == active else ""
        body.append(f"<tr{selected}>" + "".join(f"<td>{value}</td>" for value in fields) + "</tr>")
    details = "".join(f'<dt>{label}</dt><dd data-field="{i}">{table[active][i]}</dd>'
                      for i, label in enumerate(labels) if i not in (0, 2))
    error = study["volumeErrorPercent"]
    percent = ("+" if error > 0 else "") + number(error, 5) + "%"
    if 0 < abs(error) < 1e-9:
        percent = "≈ 0%"
    lowest = number(rows[active]["areaMm2"]) if minimum else "—"
    if svg:
        encoded = base64.b64encode(svg).decode("ascii")
        caption = f'نمونهٔ {minimum} در موقعیت <bdi>{number(rows[active]["offsetMm"],5)} mm</bdi>'
        sheet = f"""<div class="line"><h2>کمترین سطح غیرصفر در نمونه‌ها</h2>
<a href="{escape(prefix)}.svg">باز کردن نقشهٔ SVG</a></div>
<p class="hint">{caption} · این نقشه با جابه‌جایی لغزنده تغییر نمی‌کند.</p>
<img alt="نقشهٔ کمترین سطح غیرصفر" src="data:image/svg+xml;base64,{encoded}">"""
    else:
        sheet = """<h2>مقطع پُر پیدا نشد</h2><p>هیچ صفحهٔ نمونه‌برداری از ماده نگذشت.
تعداد نمونه‌ها را افزایش دهید یا محور دیگری را امتحان کنید.</p>"""
    return f"""<!doctype html>
<html lang="fa" dir="rtl"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; img-src data:; base-uri 'none'">
<title>زریکس | بررسی مقاطع</title><style>{STYLE}</style></head>
<body><main><header><small>ZERIX &nbsp; / &nbsp; SECTION STUDY</small>
<h1>بررسی مقاطع عمود بر محور <bdi>{axis}</bdi></h1>
<p>{scope} · <bdi>{escape(filename)}</bdi> · {len(rows)} نمونه با فاصلهٔ <bdi>{number(study['stepMm'],5)} mm</bdi></p></header>
<div class="stats"><article>کمترین مساحت غیرصفر <small>mm²</small><strong><bdi>{lowest}</bdi></strong></article>
<article>حجم برآوردی <small>mm³</small><strong><bdi>{number(study['estimatedVolumeMm3'])}</bdi></strong></article>
<article>حجم مرجع <small>mm³</small><strong><bdi>{number(study['referenceVolumeMm3'])}</bdi></strong></article>
<article>خطای نسبی حجم<strong><bdi>{percent}</bdi></strong></article></div>
<div class="grid review"><section><div class="line"><h2>مساحت مقطع در طول محور <bdi>{axis}</bdi></h2>
<small>مساحت برحسب <bdi>mm²</bdi></small></div>
<div class="plot">{chart(rows, active)}</div>
<p class="hint">موقعیت صفحه برحسب میلی‌متر در دستگاه مختصات جهانی</p>
<div id="controls" hidden><div class="control"><button id="prev">قبلی</button>
<input type="range" dir="ltr" id="position" min="0" max="{len(rows)-1}" value="{active}" aria-label="انتخاب نمونه">
<button id="next">بعدی</button></div></div></section>
<section aria-live="polite"><div class="line"><h2>نمونهٔ <bdi data-field="0">{active+1}</bdi> از {len(rows)}</h2>
<div class="metric" dir="ltr"><bdi data-field="2">{table[active][2]}</bdi> mm²</div></div><dl>{details}</dl>
<p class="hint">مختصات مرکز سطح به ترتیب <bdi>X, Y, Z</bdi> است.</p></section></div>
<div class="notice"><b>محدودیت نمونه‌برداری</b> · فقط وسط هر بازه اندازه‌گیری شده است.
تغییرات باریک و کمینهٔ واقعی ممکن است بین دو نمونه باشند. این بررسی استحکام قطعه را تعیین نمی‌کند.
خطای مثبت یعنی برآورد حجم از حجم مرجع بزرگ‌تر است. در حالت کل مونتاژ، نواحی هم‌پوشان برای هر قطعه جداگانه شمرده می‌شوند.</div>
<div class="sheet">{sheet}</div>
<section style="margin-top:14px"><div class="line"><h2>جدول همهٔ مقاطع</h2>
<a href="{escape(prefix)}.json">داده‌های کامل JSON</a></div>
<div class="scroll"><table><thead><tr>{heads}</tr></thead><tbody>{''.join(body)}</tbody></table></div></section>
<footer>شناسهٔ فایل ورودی &nbsp; <bdi>SHA256 &nbsp; {escape(digest)}</bdi></footer>
</main><script>{SCRIPT}</script></body></html>"""


def section_study(client, root, filename=None, axis="Z", component=1, samples=16):
    prefix = "section-" + uuid.uuid4().hex[:12]
    if filename is None:
        filename = prefix + ".zasm"
        digest = client.call("zerix_sample", {"name": "machining", "output": filename})["sha256"]
    else:
        digest = client.call("zerix_inspect", {"input": filename})["inputSha256"]
    source = {"input": filename, "expectedSha256": digest, "axis": axis, "id": component}
    study = client.call("zerix_section_study_export", {**source, "samples": samples, "output": prefix + ".json"})
    checked_bytes(root / (prefix + ".json"), study)
    minimum = study["minOccupiedSample"]
    svg = None
    if minimum is not None:
        row = study["rows"][minimum - 1]
        plane = client.call("zerix_section_export", {**source, "offsetMm": row["offsetMm"],
                                                     "output": prefix + ".svg"})
        if not math.isclose(plane["areaMm2"], row["areaMm2"], abs_tol=1e-6):
            raise ZerixError("Section area differs from the selected study sample.")
        svg = checked_bytes(root / (prefix + ".svg"), plane)
    html = root / (prefix + ".html")
    page = report_html(study, filename, digest, svg, prefix)
    with html.open("x", encoding="utf-8") as output:
        output.write(page)
    return {"ok": True, "input": filename, "inputSha256": digest, "axis": axis, "id": component,
            "samples": samples, "occupied": study["occupied"], "sampledOnly": True,
            "minOccupiedSample": minimum, "volumeErrorPercent": study["volumeErrorPercent"],
            "html": str(html), "json": study["output"], "svg": prefix + ".svg" if svg else None}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("workspace", type=Path, help="Existing project folder")
    parser.add_argument("--agent", type=Path, help="Path to zerix-agent")
    parser.add_argument("--input", help="Model filename in workspace. Omit to create the machined plate.")
    parser.add_argument("--axis", type=str.upper, choices=("X", "Y", "Z"), default="Z")
    parser.add_argument("--id", type=int, default=1, help="Component ID from 1, or 0 for all")
    parser.add_argument("--samples", type=int, default=16, help="2–61 equal-width midpoint samples")
    args = parser.parse_args()
    try:
        if not 0 <= args.id <= 96 or not 2 <= args.samples <= 61:
            raise ValueError("Choose a component ID from 0 to 96 and 2 to 61 samples.")
        root = args.workspace.resolve(strict=True)
        client = Zerix(root, agent=args.agent)
        result = section_study(client, root, args.input, args.axis, args.id, args.samples)
        print(json.dumps(result, indent=2, allow_nan=False))
    except (OSError, ValueError, ZerixError) as exc:
        print(json.dumps({"ok": False, "error": str(exc)}), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

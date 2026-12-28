"""Sample motion with Zerix and save a self-contained Persian HTML trajectory report."""
import argparse
import base64
from hashlib import sha256
from html import escape
import json
import math
from pathlib import Path
import sys
import uuid

from zerix_ai import Zerix, ZerixError


STATES = {"Clearance": "فاصله", "Contact": "تماس", "Interference": "تداخل"}


def check_trace(result, part, other, samples):
    """Reject incomplete or inconsistent measurements before writing the report."""
    def scalar(value):
        return type(value) in (float, int) and math.isfinite(value)

    rows = result.get("rows")
    duration = result.get("seconds")
    if (result.get("id") != part or result.get("other") != other or result.get("samples") != samples
            or not isinstance(rows, list) or len(rows) != samples or not scalar(duration)
            or not .1 <= duration <= 120):
        raise ZerixError("Trace does not match the requested components or sample count.")
    length = 0
    for i, row in enumerate(rows):
        xyz = row.get("originMm") if isinstance(row, dict) else None
        if (not isinstance(xyz, list) or len(xyz) != 3 or not all(map(scalar, xyz))
                or not scalar(row.get("time")) or not math.isclose(row["time"], duration*i/(samples-1))
                or not scalar(row.get("pathMm")) or row["pathMm"] < length):
            raise ZerixError("Invalid trace position, time or path length.")
        length = row["pathMm"]
        if other is not None and (not isinstance(row.get("state"), str) or row["state"] not in STATES
                or any(not scalar(row.get(key)) or row[key] < 0 for key in ("gapMm", "overlapMm3"))):
            raise ZerixError("Invalid clearance or interference measurement.")
    if length != result.get("sampledLengthMm"):
        raise ZerixError("Inconsistent sampled distance.")
    if other is not None:
        if (min(r["gapMm"] for r in rows) != result.get("minGapMm")
                or max(r["overlapMm3"] for r in rows) != result.get("maxOverlapMm3")
                or sum(r["state"] == "Contact" for r in rows) != result.get("contacts")
                or sum(r["state"] == "Interference" for r in rows) != result.get("interferences")):
            raise ZerixError("Inconsistent clearance summary.")


def number(n):
    return format(n, ".7g") if n else "0"


def plot(rows, title, vertical, metric=None):
    """Use equal X/Y or X/Z scales. Time plots use stems for discrete measurements."""
    if metric:
        xs = [r["time"] for r in rows]
        ys = [r[metric] for r in rows]
        x0, y0, width, height = 0, 0, xs[-1], max(ys) or 1
        horizontal = "t (s)"
    else:
        xs = [r["originMm"][0] for r in rows]
        ys = [r["originMm"]["XYZ".index(vertical)] for r in rows]
        width = max(max(xs)-min(xs), 2*(max(ys)-min(ys))) * 1.12 or 2
        height = width / 2
        x0, y0 = (min(xs)+max(xs)-width)/2, (min(ys)+max(ys)-height)/2
        horizontal = "X (mm)"
        vertical += " (mm)"
    points = [(90+432*(x-x0)/width, 252-216*((y-y0)/height)) for x, y in zip(xs, ys)]
    out = [f'<section><h2>{title}</h2><svg viewBox="0 0 568 304" dir="ltr" role="img" aria-label="{title}">',
           f'<text x="90" y="18">{vertical}</text><text x="306" y="297" text-anchor="middle">{horizontal}</text>']
    for i in range(5):
        x, y = 90+108*i, 252-54*i
        out.append(f'<path class="grid" d="M{x} 36V252 M90 {y}H522"/>')
        if i % 2 == 0:
            out.append(f'<text x="{x}" y="274" text-anchor="middle">{x0+width*i/4:.5g}</text>'
                       f'<text x="81" y="{y+5}" text-anchor="end">{y0+height*i/4:.5g}</text>')
    if not metric:
        path = " ".join(f"{x:.3f},{y:.3f}" for x, y in points)
        out.append(f'<polyline points="{path}" fill="none" stroke="#298797" stroke-width="2"/>')
    for i, (x, y) in enumerate(points):
        color = {"Interference": "#b62541", "Contact": "#ad5b09"}.get(rows[i].get("state"), "#076175")
        if metric:
            out.append(f'<path stroke="{color}" stroke-width="2" d="M{x:.3f} 252V{y:.3f}"/>')
        out.append(f'<circle data-index="{i}" cx="{x:.3f}" cy="{y:.3f}" r="3.6" fill="{color}">'
                   f'<title>#{i+1} · {number(rows[i]["time"])} s</title></circle>')
    x, y = points[0]
    out.append(f'<circle class="marker" cx="{x:.3f}" cy="{y:.3f}" r="8"/></svg></section>')
    return "".join(out)


STYLE = """
*{box-sizing:border-box}body{margin:0;color:#17384b;background:#eef3f6;font:15px/1.8 Tahoma,Arial,sans-serif}
main{width:min(1140px,96%);margin:20px auto 40px}header,section,aside{border-radius:12px;padding:14px 20px}
header{background:#12354c;color:white;border-bottom:4px solid #21b7a3}header small{font:bold 13px Arial;color:#90e6e1;letter-spacing:2px}
h1,h2,p{margin:0}h1{font-size:24px}h2{font-size:17px}p{overflow-wrap:anywhere}header p{color:#d5e5ee}
section{background:white;border:1px solid #d5e0e6}aside{background:#fff5da;color:#724110;margin:12px 0}
.stats,.controls{display:flex;align-items:center;gap:12px;flex-wrap:wrap}
.stats{margin:12px 0}.stats div{flex:1;background:#edf6f6;border-radius:8px;padding:5px 12px;white-space:nowrap}
.stats bdi{display:block;color:#076576;font-size:19px;font-weight:bold}
bdi,svg,td{font-family:Arial,sans-serif;font-variant-numeric:tabular-nums}bdi{direction:ltr}
button{color:white;background:#096679;font:inherit;border:0;border-radius:7px;padding:4px 14px;cursor:pointer}
button:disabled{opacity:.5}input{flex:1;min-width:80px;accent-color:#096679;cursor:pointer}
.charts{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:12px;margin:12px 0}
svg{direction:ltr;display:block;width:100%;font-size:15px;fill:#415c70;overflow:visible}.grid{stroke:#dbe5e9;fill:none}
.marker{stroke:#f06727;stroke-width:3;fill:#fff6;pointer-events:none}
[data-index],tbody tr{cursor:pointer}circle[data-index]:hover{stroke:#17384b;stroke-width:2}
.hint{color:#506c7c;margin-top:8px;font-size:14px}.scroll{overflow:auto;max-height:23rem}
table{width:100%;border-collapse:collapse;white-space:nowrap;text-align:center}
th,td{padding:5px 12px;border-bottom:1px solid #dbe5e8}th{position:sticky;top:0;background:#183c53;color:white}
td{direction:ltr}tbody tr:nth-child(even){background:#f4f8fa}tbody tr.selected{background:#ffeadb;color:#77350e}
@media(max-width:800px){.charts{grid-template-columns:1fr}section,header,aside{padding:12px}.controls{gap:6px}}
@media print{body{background:white;font-size:11px}main{width:100%;margin:0}.scroll{max-height:none;overflow:visible}
th,td{padding:3px}th,header,header p,header small{color:#12354c}.charts section,tr,svg{break-inside:avoid}
.controls{display:none}.charts{grid-template-columns:repeat(2,minmax(0,1fr))}}
"""

# The script is constant. Read only inert text and precomputed SVG coordinates.
SCRIPT = """
const slider=document.querySelector('#position'), rows=Array.from(document.querySelectorAll('tbody tr'));
const plots=Array.from(document.querySelectorAll('svg'), svg=>({
  marker:svg.querySelector('.marker'), points:svg.querySelectorAll('[data-index]')
}));
function select(i){
  if(i<0||i>=rows.length)return;
  slider.value=i;
  rows.forEach((tr,j)=>tr.classList.toggle('selected',j===i));
  plots.forEach(({marker,points})=>{
    for(const key of ['cx','cy'])marker.setAttribute(key,points[i].getAttribute(key));
  });
  document.querySelectorAll('[data-field]').forEach(node=>{
    node.textContent=rows[i].cells[Number(node.dataset.field)].textContent;
  });
  slider.setAttribute('aria-valuetext',rows[i].cells[1].textContent+' s');
  document.querySelector('#prev').disabled=i===0;
  document.querySelector('#next').disabled=i===rows.length-1;
}
rows.forEach((row,i)=>row.addEventListener('click',()=>select(i)));
document.querySelectorAll('[data-index]').forEach(node=>{
  node.addEventListener('click',()=>select(Number(node.dataset.index)));
});
slider.addEventListener('input',()=>select(Number(slider.value)));
document.querySelector('#prev').addEventListener('click',()=>select(Number(slider.value)-1));
document.querySelector('#next').addEventListener('click',()=>select(Number(slider.value)+1));
document.querySelector('#controls').hidden=false;
select(0);
"""


def report_html(trace, source, clip):
    rows = trace["rows"]
    headers = ["نمونه", "زمان (s)", "X (mm)", "Y (mm)", "Z (mm)", "مسیر (mm)"]
    plots = plot(rows, "نمای بالا", "Y") + plot(rows, "نمای روبه‌رو", "Z")
    summary = f'طول مسیر نمونه‌برداری‌شده <bdi>{number(trace["sampledLengthMm"])} mm</bdi>'
    description = escape(clip) if clip else "حرکت پیش‌فرض"
    jump = ""
    legend = "فاصله و تداخل بین قطعات در این گزارش اندازه‌گیری نشده است."
    if trace.get("other") is not None:
        legend = "نقاط آبی نشان‌دهندهٔ فاصله، نقاط قهوه‌ای نشان‌دهندهٔ تماس و نقاط قرمز نشان‌دهندهٔ تداخل هستند."
        headers.extend(["وضعیت", "فاصله (mm)", "حجم تداخل (mm³)"])
        plots += plot(rows, "فاصله در زمان", "mm", "gapMm") + plot(rows, "حجم تداخل در زمان", "mm³", "overlapMm3")
        summary += (f' · نسبت به قطعهٔ {int(trace["other"])} · کمترین فاصله <bdi>{number(trace["minGapMm"])} mm</bdi>'
                    f' · بیشترین حجم تداخل <bdi>{number(trace["maxOverlapMm3"])} mm³</bdi>'
                    f' · {int(trace["contacts"])} نمونه با تماس و {int(trace["interferences"])} نمونه با تداخل')
        closest = min(range(len(rows)), key=lambda i: rows[i]["gapMm"])
        jump = f'<button data-index="{closest}">کمترین فاصله</button>'
        if trace["interferences"]:
            peak = max(range(len(rows)), key=lambda i: rows[i]["overlapMm3"])
            jump += f'<button data-index="{peak}">بیشترین تداخل</button>'
    table = []
    for i, row in enumerate(rows):
        values = [str(i+1), number(row["time"]), *map(number, row["originMm"]), number(row["pathMm"])]
        if trace.get("other") is not None:
            values.extend([STATES[row["state"]], number(row["gapMm"]), number(row["overlapMm3"])])
        table.append(values)
    heads = "".join(f'<th scope="col">{label}</th>' for label in headers)
    body = "".join("<tr>"+"".join(f"<td>{value}</td>" for value in fields)+"</tr>" for fields in table)
    metrics = "".join(f'<div>{label}<bdi data-field="{i}">{table[0][i]}</bdi></div>'
                      for i, label in enumerate(headers))
    digest = base64.b64encode(sha256(SCRIPT.encode()).digest()).decode()
    return f"""<!doctype html>
<html lang="fa" dir="rtl"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'sha256-{digest}'; style-src 'unsafe-inline'; base-uri 'none'; form-action 'none'">
<title>زریکس | مسیر حرکت قطعهٔ {int(trace["id"])}</title><style>{STYLE}</style></head>
<body><main><header><small>ZERIX &nbsp; / &nbsp; MOTION STUDY</small>
<h1>مسیر حرکت قطعهٔ {int(trace["id"])}</h1>
<p><bdi>{escape(source)}</bdi> · <bdi>{description}</bdi> · {len(rows)} نمونه در <bdi>{number(trace["seconds"])} s</bdi></p>
<p>{summary}</p></header>
<aside><b>فقط نمونه‌های ثبت‌شده بررسی شده‌اند.</b> حرکت یا برخورد بین دو نمونه ممکن است دیده نشود.
خط‌ها نقاط ثبت‌شده را به هم وصل می‌کنند. این گزارش ایمنی مسیر را تضمین نمی‌کند.</aside>
<section><h2>مبدأ قطعه در دستگاه مختصات جهانی</h2>
<div class="stats" aria-live="polite">{metrics}</div>
<div id="controls" hidden><div class="controls"><button id="prev">قبلی</button>
<input type="range" dir="ltr" id="position" min="0" max="{len(rows)-1}" value="0" aria-label="انتخاب نمونه">
<button id="next">بعدی</button>{jump}</div>
<p class="hint">لغزنده را جابه‌جا کنید یا روی نقاط نمودار و ردیف‌های جدول بزنید. حلقهٔ نارنجی نمونهٔ انتخابی را نشان می‌دهد.</p></div>
<p class="hint">{legend}</p>
</section><div class="charts">{plots}</div>
<section><h2>همهٔ نمونه‌ها</h2><div class="scroll"><table><thead><tr>{heads}</tr></thead><tbody>{body}</tbody></table></div></section>
</main><script>{SCRIPT}</script></body></html>"""


def trajectory(client, root, source, part, samples=41, other=None, clip=None):
    if (type(part) is not int or not 1 <= part <= 96
            or other is not None and (type(other) is not int or not 1 <= other <= 96 or other == part)):
        raise ValueError("Choose distinct component IDs from 1 to 96.")
    if type(samples) is not int or not 2 <= samples <= 121:
        raise ValueError("Choose 2 to 121 samples.")
    request = {"input": source, "id": part, "samples": samples}
    if clip is not None:
        request["clip"] = clip
    if other is not None:
        request["other"] = other
    trace = client.call("zerix_trace", request)
    check_trace(trace, part, other, samples)
    page = report_html(trace, source, clip)
    path = root / ("trajectory-" + uuid.uuid4().hex[:12] + ".html")
    with path.open("x", encoding="utf-8", newline="\n") as output:
        output.write(page)
    summary = {k: trace[k] for k in ("seconds", "sampledLengthMm", "inputSha256", "clipSha256",
               "minGapMm", "maxOverlapMm3", "contacts", "interferences") if k in trace}
    return {**request, **summary, "ok": True, "sampledOnly": True, "html": str(path)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("workspace", type=Path, help="Existing project folder")
    parser.add_argument("--agent", type=Path, help="Path to zerix-agent")
    parser.add_argument("--input", required=True, help="Existing .zasm basename")
    parser.add_argument("--clip", help="Existing .zmotion basename, defaults to the model's preset")
    parser.add_argument("--id", type=int, required=True, help="One-based component ID to trace")
    parser.add_argument("--other", type=int, help="Second component ID for pair measurements")
    parser.add_argument("--samples", type=int, default=41, help="2–121 evenly spaced samples (default 41)")
    args = parser.parse_args()
    try:
        root = args.workspace.resolve(strict=True)
        client = Zerix(root, agent=args.agent, read_only=True, only=["zerix_trace"])
        result = trajectory(client, root, args.input, args.id, args.samples, args.other, args.clip)
        print(json.dumps(result, indent=2, allow_nan=False))
    except (OSError, ZerixError, ValueError) as exc:
        print(json.dumps({"ok": False, "error": str(exc)}), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

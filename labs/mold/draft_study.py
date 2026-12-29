"""Find the smallest measured nose relief for the bundled Zerix panel grommet."""
import argparse
import csv
import json
import math
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory

BASE = Path(__file__).resolve().parents[2] / "examples" / "mold.zasm"


def study(cli, minimum, work):
    """Search integer hundredths of a millimetre. Face 14 is the 5 mm taper."""
    def call(*args):
        process = subprocess.run([cli, *map(str, args)], cwd=work, capture_output=True, timeout=60)
        if process.returncode:
            raise RuntimeError((process.stdout + process.stderr).decode(errors="replace")[:500])
        return json.loads(process.stdout)

    probes = {}

    def measure(step):
        if step in probes:
            return probes[step]
        relief = step / 100
        model = f"nose-{step}.zasm"
        if step == 100:
            shutil.copyfile(BASE, work / model)
        else:
            call("assembly", "configure", BASE, "nose_relief", relief, model)
        report = call("draft", model, 1, 0, 0, 1, minimum)
        face = report["faces"][13]
        angle = face["minAngleDeg"]
        # The analytic section guards against a changed example, ID or old CLI.
        nominal = math.degrees(math.atan(relief / 5))
        if (report["faceCount"] != 19 or face["face"] != 14 or
                not math.isfinite(angle) or
                not math.isclose(nominal, face["maxAngleDeg"], abs_tol=1e-6)):
            raise ValueError("Check the bundled mold.zasm and Zerix version. Expected its conical face 14.")
        probes[step] = dict(noseReliefMm=relief, faceMinDeg=angle,
                            meetsAngle=angle > minimum and face["shallowMm2"] == 0 and face["blockedMm2"] == 0,
                            facetNormalCount=report["facetNormalCount"],
                            blockedMm2=report["blockedMm2"], shallowMm2=report["shallowMm2"],
                            reviewPercent=report["reviewPercent"])
        return probes[step]

    baseline = measure(100)
    low, high = 10, 150
    while low < high:
        mid = (low + high) // 2
        if measure(mid)["meetsAngle"]:
            high = mid
        else:
            low = mid + 1
    chosen = measure(low)
    previous = measure(low - 1) if low > 10 else None
    if not chosen["meetsAngle"] or (previous and previous["meetsAngle"]):
        raise ValueError("Could not verify the minimum setting.")
    if chosen["blockedMm2"] > baseline["blockedMm2"] + 1e-6:
        raise ValueError("Blocked surface increased. Review the design before export.")
    return dict(minDeg=minimum, direction=[0, 0, 1], face=14, stepMm=.01, baseline=baseline,
                candidate=chosen, previous=previous, measurements=list(probes.values())), work / f"nose-{low}.zasm"


def page(data):
    base, chosen, previous = (data[key] for key in ("baseline", "candidate", "previous"))
    target = data["minDeg"]
    relief = chosen["noseReliefMm"]
    boundary = (f'در گام قبلی با کاهش شعاع <bdi>{previous["noseReliefMm"]:.2f} mm</bdi>، '
                f'زاویهٔ <bdi>{previous["faceMinDeg"]:.4f}°</bdi> برای پذیرش کافی نبود.'
                if previous else 'گزینهٔ منتخب همان کران پایین بازه است.')
    rows = ""
    for item in sorted(data["measurements"], key=lambda r: r["noseReliefMm"]):
        tag = "منتخب" if item == chosen else "بالاتر از حد" if item["meetsAngle"] else "کم‌شیب"
        rows += (f'<tr class="{"pick" if item == chosen else ""}"><td>{item["noseReliefMm"]:.2f}</td>'
                 f'<td>{item["faceMinDeg"]:.4f}°</td><td>{item["blockedMm2"]:,.2f}</td>'
                 f'<td>{item["reviewPercent"]:.2f}%</td><td>{tag}</td></tr>')
    # Both axes use 54 px per millimetre. The root at R14 is fixed.
    return f"""<!doctype html>
<html lang="fa" dir="rtl"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>زریکس | تنظیم شیب محافظ کابل</title>
<style>
*{{box-sizing:border-box}}body{{margin:0;background:#eaf1f5;color:#163447;font:16px/1.95 Tahoma,sans-serif}}
main{{margin:auto;max-width:980px;padding:3vw}}header,section,figure{{padding:22px 26px;border-radius:14px;margin:0}}
header{{color:white;background:#122d42;border-top:4px solid #21bcad}}small{{color:#82e6d9;letter-spacing:1px}}
header,article,nav{{display:flex;align-items:center;gap:14px;justify-content:space-between;flex-wrap:wrap}}
h1,h2,p{{margin:4px 0}}h1{{font-size:23px}}h2{{font-size:18px}}strong{{font:700 33px Arial;color:#82e6d9}}
article{{margin:16px 0;align-items:stretch}}section,figure{{background:white;min-width:0}}
article section{{flex:2 1 345px}}figure{{flex:1 1 255px}}svg{{display:block;width:100%;max-height:300px}}
figcaption{{font-size:14px;text-align:center}}bdi,td{{font-variant-numeric:tabular-nums}}
bdi{{direction:ltr}}p{{margin:10px 0}}aside{{padding:10px 15px;background:#fff2db;color:#70420a;border-radius:10px}}
table{{width:100%;border-collapse:collapse;white-space:nowrap;font-size:14px}}td,th{{text-align:center;padding:6px 12px;border-bottom:1px solid #dfeaf0}}
td:not(:last-child){{direction:ltr}}.pick{{background:#cdf6ed;font-weight:bold}}.table{{overflow:auto}}nav{{margin-top:14px;justify-content:start}}
a{{color:#096156;font-weight:bold}}@media(max-width:480px){{section,header,figure{{padding:16px}}}}
</style>
<main><header><div><small dir="ltr">ZERIX &nbsp; / &nbsp; MOLD DESIGN &nbsp; +Z</small>
<h1>تنظیم شیب ورودی محافظ کابل</h1></div><div>کاهش شعاع منتخب<br><strong dir="ltr">{relief:.2f} mm</strong></div></header>
<article><section><h2>وجه ۱۴ در امتداد محور Z</h2>
<p>برای شیب بیشتر از <bdi>{target:g}°</bdi>، کمترین کاهش شعاع در بازهٔ ۰٫۱۰ تا ۱٫۵۰ میلی‌متر با گام ۰٫۰۱ میلی‌متر انتخاب شد.</p>
<p>زاویهٔ اندازه‌گیری‌شده از <bdi>{base["faceMinDeg"]:.4f}°</bdi> در مدل اولیه به
<bdi>{chosen["faceMinDeg"]:.4f}°</bdi> در مدل منتخب رسید. {boundary}</p>
<aside>سطح مسدود در کل قطعه از <bdi>{base["blockedMm2"]:,.2f} mm²</bdi> به <bdi>{chosen["blockedMm2"]:,.2f} mm²</bdi> رسید.
شیار نگهدارنده هنوز به بررسی نیاز دارد. این نتیجه تأیید ساخت قالب نیست.</aside>
<nav><a href="candidate.zasm">طرح منتخب</a><a href="study.csv">جدول CSV</a><a href="study.json">داده‌های JSON</a></nav></section>
<figure><svg viewBox="0 0 270 330" dir="ltr" role="img" aria-label="برش شعاعی بخش مخروطی به ارتفاع پنج میلی‌متر">
<g fill="none" stroke="#90aab9"><path d="M37 26V296 M30 26H236 M30 296H236 M202 26V296" stroke-dasharray="4 4"/>
<path d="M31 32l6 -6 6 6 M31 290l6 6 6 -6"/></g>
<path d="M68 26 H{202-54*relief:.2f} L202 296 H68Z" fill="#def6f3"/>
<path d="M202 296L148 26" stroke="#df771a" stroke-width="5" stroke-dasharray="6 4"/>
<path d="M202 296L{202-54*relief:.2f} 26" stroke="#009585" stroke-width="3"/>
<g fill="#234457" font-family="Arial" font-size="15" text-anchor="middle" direction="ltr">
<text x="202" y="318">R14</text><text x="158" y="17">R{14-relief:.2f} mm</text>
<text transform="translate(24 161) rotate(-90)">5.00 mm</text></g></svg>
<figcaption>مقطع شعاعی ورودی با مقیاس یکسان<br><b style="color:#b55908">خط‌چین اولیه</b> · <b style="color:#08786c">خط پیوستهٔ منتخب</b></figcaption></figure></article>
<section><h2>مقایسهٔ {len(data["measurements"])} اندازهٔ آزمایش‌شده</h2>
<div class="table"><table><thead><tr><th>کاهش شعاع (mm)</th><th>کمترین شیب</th><th>مسدود (mm²)</th><th>نیازمند بررسی</th><th>وجه ۱۴</th></tr></thead>
<tbody>{rows}</tbody></table></div>
<p>درصد نیازمند بررسی شامل نواحی مسدود و کم‌شیب کل قطعه است. مساحت‌ها و مسیرهای خروج از روی شبکهٔ مثلثی برآورد شده‌اند. در شیب‌های کم ممکن است زاویهٔ بعضی مثلث‌ها از زاویهٔ اسمی کوچک‌تر باشد.</p></section></main></html>"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True, help="New directory for the candidate and offline report.")
    parser.add_argument("--min-deg", type=float, default=3, help="Required draft, 0.5 to 12 degrees.")
    args = parser.parse_args()
    if not .5 <= args.min_deg <= 12:
        parser.error("--min-deg must be between 0.5 and 12")
    if args.out.exists():
        parser.error("Choose a new output directory.")
    try:
        with TemporaryDirectory(prefix="Zerix-mold-") as work:
            data, model = study(args.cli.resolve(strict=True), args.min_deg, Path(work))
            args.out.mkdir(parents=True)
            shutil.copyfile(model, args.out / "candidate.zasm")
            (args.out / "study.json").write_text(json.dumps(data, indent=2, allow_nan=False)+"\n", encoding="utf-8")
            with (args.out / "study.csv").open("w", encoding="utf-8", newline="") as stream:
                writer = csv.DictWriter(stream, fieldnames=data["candidate"].keys())
                writer.writeheader()
                writer.writerows(data["measurements"])
            (args.out / "index.html").write_text(page(data), encoding="utf-8")
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError, KeyError, IndexError) as error:
        parser.exit(1, f"Draft study failed. {error}\n")
    print(f'nose_relief = {data["candidate"]["noseReliefMm"]:.2f} mm, face 14 = {data["candidate"]["faceMinDeg"]:.5f} deg')


if __name__ == "__main__":
    main()

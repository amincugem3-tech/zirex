"""Rebuild the offline sensor housing study with the Zerix CLI and local agent."""

import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import shutil
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
SIZES = [2, 3, 3.5, 4]
MODELS = {"housing": 0, "housing-35": 2}
# Only the two exact GLB files in the reference example were imported in Blender.
VERIFIED = {
    "housing": "e3b3da962cc90ce57db7207588601c46e005e016748d1d80a02946cfc21688a9",
    "housing-35": "4723fd14e7d592ecc9e4efe5dac168273cfddfd89669ab40523ea510d6b70a0e",
}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def fa(value):
    return str(value).translate(str.maketrans("0123456789.", "۰۱۲۳۴۵۶۷۸۹٫"))


def record(row, part):
    # Mirror the radial profile. Each millimetre maps to four SVG units.
    points = part["points"]

    def xy(x, y):
        return f"{210 + x * 4:g},{316 - y * 4:g}"

    outline = [xy(x, y) for x, y in points]
    outline.extend(xy(-x, y) for x, y in reversed(points))
    # Profile vertices 10–13 bound the outer groove in this particular model.
    band = [(24, 26), *points[10:14], (24, 52)]
    width = row["value"]
    return dict(
        path="M" + " ".join(outline) + "Z",
        ring=" ".join(xy(x, y) for x, y in band),
        color="#ff7e88" if row["thinPercent"] else "#40e1bd",
        mass=fa(f"{row['assemblyMassG']:.2f}"),
        thin=fa(f"{row['thinPercent']:.2f}") + "٪",
        miss=fa(f"{100 - row['coveragePercent']:.2f}") + "٪",
        minimum=fa(f"{row['minMm']:.4f}"),
        sign=fa(width) + " میلی‌متر",
        x=306 + 4 * width,
    )


def page(dest, rows, records):
    table, buttons, models = [], [], []
    for i, item in enumerate(records):
        width = fa(SIZES[i])
        pressed = "true" if i == 2 else "false"
        style = "selected" if i == 2 else ""
        buttons.append(f'<button type="button" aria-pressed="{pressed}">{width}</button>')
        cells = "".join(f"<td>{item[k]}</td>" for k in ("minimum", "thin", "miss", "mass"))
        table.append(f'<tr class="{style}"><th scope="row">{width}</th>{cells}</tr>')
    for stem, index in MODELS.items():
        links = "".join(
            f'<a href="{stem}.{ext}" download>{ext.upper()}</a>'
            for ext in ("zasm", "step", "glb", "csv", "json")
        )
        models.append(
            f'<article><h3>دیوارهٔ {fa(SIZES[index])} میلی‌متری</h3>'
            f'<div dir="ltr">{links}</div></article>'
        )
    verified = all(digest(dest / (key + ".glb")) == value for key, value in VERIFIED.items())
    validation = ("هر دو فایل <bdi>GLB</bdi> در بلندر ۴٫۳٫۲ با ابعاد ۸۴ × ۸۴ × ۷۲ میلی‌متر باز شدند."
                  if verified else "ابعاد اسمی هر دو مدل ۸۴ × ۸۴ × ۷۲ میلی‌متر است.")
    delta = rows[2]["assemblyMassG"] - rows[0]["assemblyMassG"]
    fields = dict(
        **records[2], buttons="".join(buttons), table="".join(table), models="".join(models),
        massdelta=fa(f"{delta:.2f}"), near=records[1]["minimum"], validation=validation,
        data=json.dumps(records, ensure_ascii=False),
    )
    html = (HERE / "template.html").read_text(encoding="utf-8")
    for key, value in fields.items():
        html = html.replace("@@" + key + "@@", str(value))
    require("@@" not in html, "Unfilled template field")
    (dest / "index.html").write_bytes(html.encode("utf-8"))


def export(run, dest, stem, model, row):
    path = stem + ".zasm"
    for ext in (".step", ".glb"):
        run("convert", path, stem + ext)
    step = run("inspect", stem + ".step")
    require(step["geometryValid"] and step["solids"] == model["solids"] == 1
            and abs(step["volumeMm3"] - model["volumeSumMm3"]) < 1e-6,
            f"STEP validation failed for {stem}")
    for ext in (".csv", ".json"):
        run("wall", path, "1", "3", "7", stem + ext)
    report = json.loads((dest / (stem + ".json")).read_bytes())
    with (dest / (stem + ".csv")).open(encoding="utf-8", newline="") as stream:
        require(len(list(csv.DictReader(stream))) == len(report["faces"]) == model["faces"],
                f"Face count mismatch for {stem}")
    for field in ("thinPercent", "coveragePercent", "minMm", "unresolvedMm2"):
        require(math.isclose(report[field], row[field]), f"{field} mismatch for {stem}")


def build(cli, agent, dest):
    def call(*args, request=None):
        data = json.dumps(request).encode() if request is not None else None
        result = json.loads(subprocess.check_output(args, cwd=dest, input=data))
        require(result.get("ok"), str(result))
        return result

    def run(*args):
        return call(str(cli), *args)

    run("assembly", "sample", "housing", "housing.zasm")
    params = dict(input="housing.zasm", id=1, lowerMm=3, upperMm=7, parameter="wall", values=SIZES)
    result = call(str(agent), "--workspace", str(dest), "--read-only", "call",
                  "zerix_wall_variants", request=params)
    rows = result["rows"]
    require(result["complete"] and all(r["ok"] for r in rows)
            and [r["value"] for r in rows] == SIZES
            and digest(dest / "housing.zasm") == result["inputSha256"], "Incomplete comparison")
    require([r["thinPercent"] > 0 for r in rows] == [True, True, False, False],
            "Results differ from the study assumptions. Review the template before publishing.")
    (dest / "comparison.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    records = []
    with tempfile.TemporaryDirectory(dir=dest) as scratch:
        for i, row in enumerate(rows):
            stem = next((name for name, n in MODELS.items() if n == i), None)
            path = stem + ".zasm" if stem else str(Path(scratch) / f"trial-{i}.zasm")
            if i:
                run("assembly", "configure", "housing.zasm", "wall", str(row["value"]), path)
            model = run("inspect", path)
            require(math.isclose(model["massG"], row["assemblyMassG"]), "Mass mismatch")
            records.append(record(row, model["parts"][0]))
            if stem:
                export(run, dest, stem, model, row)
    for name in ("wall.png", "wall-sheet.png", "wall-sizes.png"):
        shutil.copyfile(HERE.parents[1] / "docs" / name, dest / name)
    page(dest, rows, records)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True, help="Path to zerix-cli")
    parser.add_argument("--agent", type=Path, required=True, help="Path to zerix-agent")
    parser.add_argument("--out", type=Path, required=True, help="New folder to create")
    args = parser.parse_args()
    try:
        cli = args.cli.resolve(strict=True)
        agent = args.agent.resolve(strict=True)
        out = args.out.resolve()
        out.mkdir(parents=True, exist_ok=False)
        build(cli, agent, out)
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        parser.error(str(error))
    print(out / "index.html")


if __name__ == "__main__":
    main()

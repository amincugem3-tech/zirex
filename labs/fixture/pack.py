"""Rebuild the four offline fixture reports and a portable ZIP from source."""
import argparse
import json
from pathlib import Path
import shutil
import sys
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "services" / "ai"))
sys.dont_write_bytecode = True
from sweep import check_sweep, report_html
from zerix_ai import Zerix

STUDIES = [
    ("fixture", "fixture", 41, 16),
    ("fixture", "fixture-fine", 81, 28),
    ("fixture-low", "fixture-low", 41, 0),
    ("fixture-selected", "fixture-selected", 121, 0),
]


def package(target, agent):
    if target.suffix.lower() != ".zip" or target.exists():
        raise ValueError("Choose a new ZIP path.")
    with tempfile.TemporaryDirectory() as name:
        work = Path(name)
        shutil.copyfile(HERE / "index.html", work / "index.html")
        shutil.copyfile(ROOT / "docs/fixture-comparison.png", work / "fixture-comparison.png")
        for filename in ["fixture.mp4", "fixture.zmotion", "sweep-job.json"]:
            shutil.copyfile(ROOT / "examples" / filename, work / filename)
        for model in {r[0] for r in STUDIES}:
            for ext in (".zasm", ".glb"):
                shutil.copyfile(ROOT / "examples" / (model + ext), work / (model + ext))

        client = Zerix(work, agent=agent)
        for model, tag, count, expected in STUDIES:
            request = dict(input=model + ".zasm", clip="fixture.zmotion", samples=count, clearanceMm=4)
            data = client.call("zerix_sweep_export", dict(request, output=tag + "-sweep.json"))
            check_sweep(data, count, 4)
            if (not data["complete"] or data["truncated"] or data["pairs"] != 190
                    or data["interferences"] != expected):
                raise ValueError("The simulation no longer matches the reference fixture.")
            if tag == "fixture":
                client.call("zerix_sweep_export", dict(request, output="fixture-sweep.csv"))
            saved = json.loads((work / data["output"]).read_bytes())
            html = report_html(saved, request["input"], request["clip"])
            (work / (tag + "-sweep.html")).write_text(html, encoding="utf-8")

        with zipfile.ZipFile(target, "x", zipfile.ZIP_DEFLATED) as archive:
            for item in sorted(work.iterdir()):
                archive.write(item, "Zerix-sweep/" + item.name)
        with zipfile.ZipFile(target) as archive:
            if archive.testzip() is not None:
                raise ValueError("Archive verification failed.")
            print(f"{target.name} ({len(archive.namelist())} files)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", type=Path)
    parser.add_argument("--agent", required=True, type=Path)
    args = parser.parse_args()
    package(args.target, args.agent)

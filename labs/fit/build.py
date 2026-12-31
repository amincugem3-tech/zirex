"""Rebuild the offline Persian shaft and bore exercise using Zerix's file agent."""
import argparse
import csv
import json
import math
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent
JOB = ROOT.parents[1] / "examples/fit-job.json"
FILES = ("housing.zasm", "housing.glb", "bore.step", "shaft.step",
         "fits.json", "fit.json", "fit.csv")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def verify(work):
    def load(name):
        return json.loads((work / name).read_bytes())

    def close(x, y):
        return math.isclose(x, y, abs_tol=1e-9, rel_tol=1e-9)

    report = load("fit.json")
    parts = load("housing.zasm")["parts"]
    require(len(parts) >= 2 and parts[0]["shape"]["kind"] == "Shaft" and
            parts[1]["shape"]["kind"] == "Flange", "Expected the shaft and housing model")
    require(report["holeId"] == 2 and report["shaftId"] == 1 and
            close(report["holeDiameterMm"], 24.3) and close(report["shaftDiameterMm"], 24.) and
            close(report["axisOffsetMm"], 0.) and close(report["overlapMm"], 32.),
            "This drawing needs the concentric bore and shaft in fit-job.json")
    require(any(all(pair[key] == report[key] for key in ("holeId", "shaftId", "holeFace", "shaftFace"))
                for pair in load("fits.json")["pairs"]), "Report pair was not found in the scan")
    expected = dict(holeLowUm=-20, holeHighUm=20, shaftLowUm=-10, shaftHighUm=10,
                    holePpmK=23, shaftPpmK=12, holeDeltaC=20, shaftDeltaC=80, requiredRadialMm=.13)
    require(all(close(report["settings"][key], value) for key, value in expected.items()),
            "Unexpected demonstration limits or temperatures")
    with (work / "fit.csv").open(newline="", encoding="utf-8-sig") as file:
        table = list(csv.DictReader(file))
    require(len(table) == len(report["sweep"]) == 21, "Expected 21 temperature steps")
    for index, (row, item) in enumerate(zip(table, report["sweep"])):
        t = index / 20
        hole = 1 + 23 * 20 * t / 1e6
        shaft = 1 + 12 * 80 * t / 1e6
        low = (24.28 * hole - 24.01 * shaft) / 2
        high = (24.32 * hole - 23.99 * shaft) / 2
        for key, value in (("fraction", t), ("minRadialMm", low), ("maxRadialMm", high)):
            require(close(item[key], value) and close(float(row[key]), value),
                    f"Mismatch at step {index}, column {key}")
    require(close(report["minRadialMm"], .1290596) and close(report["maxRadialMm"], .1590784)
            and not report["meetsRequirement"], "Unexpected final clearance interval")
    for name in ("bore.step", "shaft.step"):
        data = (work / name).read_bytes()
        require(data.startswith(b"ISO-10303-21;") and b"END-ISO-10303-21;" in data,
                f"Invalid STEP envelope in {name}")
    glb = (work / "housing.glb").read_bytes()
    require(glb[:4] == b"glTF" and int.from_bytes(glb[8:12], "little") == len(glb),
            "Invalid glTF header")
    return report


def build(agent, out):
    with tempfile.TemporaryDirectory(dir=out.parent) as tmp:
        work = Path(tmp)
        proc = subprocess.run([agent, "--workspace", work, "batch"], input=JOB.read_bytes(),
                              stdout=subprocess.PIPE, cwd=work)
        result = json.loads(proc.stdout)
        require(not proc.returncode and result["ok"], result.get("error", "Batch failed"))
        report = verify(work)
        markup = (ROOT / "template.html").read_text(encoding="utf-8")
        require(markup.count("@@DATA@@") == 1, "Missing or duplicated template slot")
        raw = json.dumps(report, separators=(",", ":"), allow_nan=False).replace("<", "\\u003c")
        out.mkdir(exist_ok=False)
        for name in FILES:
            shutil.copyfile(work / name, out / name)
        (out / "index.html").write_bytes(markup.replace("@@DATA@@", raw).encode("utf-8"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--agent", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path, help="A new destination directory")
    args = parser.parse_args()
    try:
        out = args.out.resolve()
        out.parent.mkdir(exist_ok=True, parents=True)
        if out.exists():
            parser.error("Choose a new destination directory")
        build(args.agent.resolve(strict=True), out)
        print(out / "index.html")
    except (OSError, ValueError, KeyError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()

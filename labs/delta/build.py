"""Build the portable, offline revision comparison using Zerix's batch tool."""

import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent
JOB = ROOT.parents[1] / "examples" / "delta-job.json"
FILES = ("before.zasm", "after.zasm", "before.step", "after.step", "added.step",
         "removed.step", "changes.glb", "delta.csv", "delta.json")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def verify(work):
    def load(name):
        return json.loads((work / name).read_bytes())

    report = load("delta.json")
    data = {"before": load("before.zasm"), "after": load("after.zasm"), "report": report}
    require(report["relation"] == "mixed", "Expected both added and removed material")
    require(report["frame"] == "world" and report["toleranceMm"] == 0.1,
            "The lab expects world coordinates and 0.1 mm tolerance")
    for side, region, tag in (("before", "removed", "input"), ("after", "added", "candidate")):
        digest = hashlib.sha256((work / f"{side}.zasm").read_bytes()).hexdigest()
        require(report[f"{tag}Sha256"] == digest, f"Report does not describe the {side} model")
        shape = data[side]["parts"][0]["shape"]
        keys = {c["key"] for c in shape["cuts"] if not c["suppressed"]}
        require(keys == {"bore", "mount1", "mount2", "mount3", "mount4", "guideL", "guideR"}
                and shape["length"] == 118 and shape["width"] == 82 and shape["height"] == 16,
                "This illustration expects the bearing plate in delta-job.json")
        total = report["commonMm3"] + report[f"{region}Mm3"]
        require(math.isclose(report[f"{side}Mm3"], total, rel_tol=1e-7),
                f"{side} material balance failed")
    for name in FILES:
        if name.endswith(".step"):
            raw = (work / name).read_bytes()
            require(raw.startswith(b"ISO-10303-21;") and b"END-ISO-10303-21;" in raw,
                    f"Invalid STEP envelope in {name}")
    glb = (work / "changes.glb").read_bytes()
    require(glb[:4] == b"glTF" and int.from_bytes(glb[8:12], "little") == len(glb),
            "Invalid GLB header")
    with (work / "delta.csv").open(newline="", encoding="utf-8-sig") as file:
        csv_rows = list(csv.DictReader(file))
    changes = report["changes"]
    require(len(csv_rows) == changes["matchedCount"] == len(changes["rows"]) == 25,
            "Unexpected number of matched faces")
    require(sum(row["outside"] == "true" for row in csv_rows) == changes["outsideCount"] == 7,
            "CSV and JSON flag counts differ")
    for row, item in zip(csv_rows, changes["rows"]):
        for key in ("beforeFace", "afterFace", "beforeMm", "afterMm", "deltaMm", "offsetMm"):
            require(math.isclose(float(row[key]), item[key], abs_tol=1e-7),
                    f"Measurement mismatch in CSV field {key}")
    return data


def build(agent, out):
    with tempfile.TemporaryDirectory(dir=out.parent) as tmp:
        work = Path(tmp)
        proc = subprocess.run([agent, "--workspace", work, "batch"], input=JOB.read_bytes(),
                              stdout=subprocess.PIPE, cwd=work)
        result = json.loads(proc.stdout)
        require(not proc.returncode and result["ok"], result.get("error", "Batch failed"))
        data = verify(work)
        markup = (ROOT / "template.html").read_text(encoding="utf-8")
        require(markup.count("@@DATA@@") == 1, "Missing or duplicated template slot")
        raw = json.dumps(data, separators=(",", ":"), allow_nan=False).replace("<", "\\u003c")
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

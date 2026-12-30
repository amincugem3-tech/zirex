"""Generate the standalone four-size face-caliper exercise with local Zerix binaries."""

import argparse
import csv
import json
import math
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent
SIZES = [2, 3, 3.5, 4]


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def export(cli, agent, dest):
    def execute(*args, payload=None):
        data = json.dumps(payload).encode() if payload is not None else None
        obj = json.loads(subprocess.check_output(args, cwd=dest, input=data))
        require(obj["ok"], str(obj))
        return obj

    def run(*args):
        return execute(cli, *args)

    data = []
    with tempfile.TemporaryDirectory(dir=dest) as scratch:
        source = str(Path(scratch) / "housing.zasm")
        run("assembly", "sample", "housing", source)
        studies = {}
        for mode in ("surface", "mesh"):
            payload = dict(input="housing.zasm", id=1, lowerMm=3, upperMm=7,
                           mode=mode, parameter="wall", values=SIZES)
            result = execute(agent, "--workspace", scratch, "--read-only", "call",
                             "zerix_wall_variants", payload=payload)
            require(result["complete"] and result["mode"] == mode, "Incomplete wall study")
            studies[mode] = result["rows"]
        for i, size in enumerate(SIZES):
            path = "housing-3.zasm" if size == 3 else str(Path(scratch) / f"case-{i}.zasm")
            run("assembly", "configure", source, "wall", str(size), path)
            model = run("inspect", path)
            args = ("caliper", path, "1", "12", "1", "24", "3", "0.05")
            gap = run(*args)
            require(math.isclose(gap["distanceMm"], size, abs_tol=1e-8), "Unexpected face spacing")
            require(gap["faceA"]["diameterMm"] == 48 + 2 * size and
                    gap["faceB"]["diameterMm"] == 48 and abs(gap["axisDistanceMm"]) < 1e-8,
                    "Expected the coaxial housing cylinders")
            row = dict(sizeMm=size, profileMm=model["parts"][0]["points"], caliper=gap)
            for mode in studies:
                trial = studies[mode][i]
                require(trial["ok"] and trial["value"] == size and trial["mode"] == mode,
                        "Variant mismatch")
                row[mode] = {k: trial[k] for k in ("minMm", "coveragePercent", "thinPercent", "measured")}
            require(math.isclose(row["surface"]["minMm"], size, abs_tol=1e-8),
                    "Surface sampling differs from the stated example")
            data.append(row)
            if size == 3:
                for ext in ("json", "csv"):
                    run(*args, "caliper." + ext)
                for ext in ("glb", "step"):
                    run("convert", path, "housing-3." + ext)
                step = run("inspect", "housing-3.step")
                require(step["geometryValid"] and step["solids"] == 1 and
                        math.isclose(step["volumeMm3"], model["volumeSumMm3"], rel_tol=1e-9),
                        "STEP round-trip changed volume or validity")
                require((dest / "housing-3.glb").read_bytes()[:4] == b"glTF", "Invalid GLB header")
                with (dest / "caliper.csv").open(encoding="utf-8-sig", newline="") as stream:
                    row_csv = next(csv.DictReader(stream))
                    require(math.isclose(float(row_csv["distanceMm"]), size), "CSV mismatch")
    (dest / "comparison.json").write_text(json.dumps(data, indent=2, allow_nan=False) + "\n",
                                          encoding="utf-8")
    page(dest, data)


def page(dest, data):
    markup = (ROOT / "template.html").read_text(encoding="utf-8")
    # JSON is embedded so the exercise runs under file:// with no local web server.
    text = json.dumps(data, separators=(",", ":"), allow_nan=False).replace("<", "\\u003c")
    html = markup.replace("@@DATA@@", text)
    require("@@" not in html, "Unexpanded template field")
    (dest / "index.html").write_bytes(html.encode("utf-8"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--agent", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True, help="A new destination directory")
    args = parser.parse_args()
    try:
        cli, agent = args.cli.resolve(strict=True), args.agent.resolve(strict=True)
        dest = args.out.resolve()
        dest.mkdir(exist_ok=False, parents=True)
        export(cli, agent, dest)
    except (OSError, ValueError, subprocess.CalledProcessError, KeyError) as error:
        parser.error(str(error))
    print(dest / "index.html")


if __name__ == "__main__":
    main()

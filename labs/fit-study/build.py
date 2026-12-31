"""Rebuild the six-design shaft study and package its three eligible assemblies offline."""

import argparse
import base64
import hashlib
import json
import math
from pathlib import Path
import shutil
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "services" / "ai"))
sys.dont_write_bytecode = True
from zerix_ai import Zerix, ZerixError

ASSETS = ("viewer.js", "THREE-LICENSE.txt")


def require(ok, message):
    if not ok:
        raise ZerixError(message)


def script_data(data):
    # JSON in a script element must never contain a literal closing script tag.
    return json.dumps(data, separators=(",", ":"), allow_nan=False).replace("<", "\\u003c")


def generate(agent, work):
    client = Zerix(work, agent=agent)
    request = json.loads((ROOT / "examples/fit-study.json").read_bytes())
    outputs = {}

    def publish(tool, name, args):
        result = client.call(tool, {**args, "output": name})
        require(result["output"] == name, f"Unexpected output for {tool}.")
        outputs[name] = result["sha256"]
        return {"input": name, "expectedSha256": result["sha256"]}

    original = publish("zerix_sample", "source.zasm", {"name": "parameters"})
    study = {**original, **request}
    publish("zerix_fit_study_export", "study.json", study)
    report = json.loads((work / "study.json").read_bytes())
    require(report["inputSha256"] == original["expectedSha256"] and report["complete"]
            and [r["value"] for r in report["rows"]] == request["values"],
            "The report must cover the original assembly and every requested input.")
    eligible = [r for r in report["rows"] if r["eligible"]]
    require([r["index"] for r in eligible] == [3, 4, 5]
            and (report["nearestIndex"], report["balancedIndex"]) == (3, 4),
            "This lab expects the supplied six-value clearance study.")
    publish("zerix_fit_study_export", "study.csv", study)

    models = {}
    for row in eligible:
        index = row["index"]
        stem = f"option-{index}"
        # Revalidate against the original source for every saved copy, then
        # bind each inspection and conversion to that copy's own digest.
        saved = publish("zerix_fit_study_save", stem + ".zasm", {**study, "index": index})
        pair = {key: report[key] for key in ("holeId", "shaftId", "holeFace", "shaftFace")}
        check = client.call("zerix_fit_window", {**saved, **pair, "settings": report["settings"]})
        require(check["meetsWindow"] and all(
            math.isclose(check[k], row[k], rel_tol=0, abs_tol=1e-9)
            for k in ("holeDiameterMm", "shaftDiameterMm", "minRadialMm", "maxRadialMm")),
            f"Saved geometry does not match design {index}.")
        publish("zerix_convert", stem + ".glb", saved)
        models[str(index)] = base64.b64encode((work / (stem + ".glb")).read_bytes()).decode("ascii")
        if index == report["balancedIndex"]:
            publish("zerix_convert", "balanced.step", saved)

    for name, digest in outputs.items():
        require(hashlib.sha256((work / name).read_bytes()).hexdigest() == digest,
                f"{name} changed during export.")
    return report, models, outputs


def build(agent, out):
    if out.exists() or out.is_symlink():
        raise ValueError("Choose a new output directory.")
    markup = (HERE / "template.html").read_text(encoding="utf-8")
    require(markup.count("@@DATA@@") == 1 and markup.count("@@MODELS@@") == 1,
            "Expected one report and one embedded model slot.")
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as tmp:
        work = Path(tmp)
        for name in ASSETS:
            shutil.copyfile(HERE / "example" / name, work / name)
        report, models, outputs = generate(agent, work)
        page = markup.replace("@@DATA@@", script_data(report)).replace("@@MODELS@@", script_data(models))
        (work / "index.html").write_bytes(page.encode("utf-8"))
        out.mkdir(exist_ok=False)
        for name in (*outputs, *ASSETS, "index.html"):
            (work / name).rename(out / name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--agent", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path, help="A new destination directory")
    args = parser.parse_args()
    try:
        build(args.agent.resolve(strict=True), args.out.absolute())
        print(args.out / "index.html")
    except (OSError, ValueError, KeyError, ZerixError) as err:
        parser.error(str(err))

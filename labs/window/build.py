"""Rebuild two editable shaft assemblies and an offline clearance-window study."""

import argparse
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

FILES = ("before.zasm", "before.json", "after.zasm", "after.json",
         "after.csv", "after.glb", "after.step")


def require(ok, message):
    if not ok:
        raise ZerixError(message)


def source(model):
    return {"input": model["output"], "expectedSha256": model["sha256"]}


def measure(client, work, name, model, diameter, settings):
    ref = source(model)
    scan = client.call("zerix_fits", {**ref, "holeId": 2, "shaftId": 1})
    require(len(scan["pairs"]) == 1, "Expected a single housing and shaft pair.")
    p = scan["pairs"][0]
    for key, value in (("shaftDiameterMm", 24.), ("holeDiameterMm", diameter),
                       ("axisOffsetMm", 0.), ("overlapMm", 32.)):
        require(math.isclose(p[key], value, rel_tol=0, abs_tol=1e-8),
                f"Unexpected {key} in {name}.zasm")
    check = client.call("zerix_scan", ref)
    require(check["complete"] and not check["errors"] and not check["interferences"],
            f"Nominal interference check failed for {name}.zasm")
    faces = {k: p[k] for k in ("holeId", "holeFace", "shaftId", "shaftFace")}
    args = {**ref, **faces, "settings": settings}
    client.call("zerix_fit_window_export", {**args, "output": name + ".json"})
    report = json.loads((work / (name + ".json")).read_bytes())
    require(report["inputSha256"] == model["sha256"] and
            all(report[k] == value for k, value in faces.items()),
            "Reported faces or input hash do not match the scan.")
    if name == "after":
        client.call("zerix_fit_window_export", {**args, "output": "after.csv"})
    return report


def study(agent, work):
    settings = json.loads((ROOT / "examples/window-settings.json").read_bytes())
    client = Zerix(work, agent=agent)
    original = client.call("zerix_sample", {"name": "parameters", "output": "before.zasm"})
    before = measure(client, work, "before", original, 24.3, settings)
    require(not before["meetsWindow"] and before["stepFeasible"],
            "This example needs a failing design with a feasible diameter step.")

    # The linked assembly stores radial clearance in mm. The window solver
    # returns a change to the full nominal bore diameter in micrometres.
    model = json.loads((work / "before.zasm").read_bytes())
    values = {p["name"]: p["value"] for p in model["parameters"]}
    clearance = values["clearance"] + before["recommendedChangeUm"] / 2000.
    revised = client.call("zerix_configure", {
        **source(original), "parameters": [{"name": "clearance", "value": clearance}],
        "output": "after.zasm"})
    after = measure(client, work, "after", revised, before["recommendedDiameterMm"], settings)
    require(after["meetsWindow"] and after["recommendedChangeUm"] == 0 and
            len(after["corners"]) == 4 and all(c["meetsWindow"] for c in after["corners"]),
            "Rebuilt dimensions do not satisfy the requested clearance window.")
    for key in ("MinRadialMm", "MaxRadialMm"):
        require(math.isclose(before["recommended" + key], after[key[0].lower() + key[1:]],
                             rel_tol=0, abs_tol=1e-9),
                "Predicted and measured clearance limits differ.")
    for ext in ("glb", "step"):
        client.call("zerix_convert", {**source(revised), "output": "after." + ext})
    for model in (original, revised):
        digest = hashlib.sha256((work / model["output"]).read_bytes()).hexdigest()
        require(digest == model["sha256"], "An assembly changed during export.")
    return {"before": before, "after": after}


def build(agent, out):
    if out.exists() or out.is_symlink():
        raise ValueError("Choose a new output directory.")
    markup = (HERE / "template.html").read_text(encoding="utf-8")
    require(markup.count("@@DATA@@") == 1, "Expected a single JSON slot in the template.")
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as tmp:
        work = Path(tmp)
        reports = study(agent, work)
        raw = json.dumps(reports, separators=(",", ":"), allow_nan=False).replace("<", "\\u003c")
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
        build(args.agent.resolve(strict=True), args.out.absolute())
        print(args.out / "index.html")
    except (OSError, ValueError, KeyError, ZerixError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()

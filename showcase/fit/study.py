"""Rebuild three editable designs, verify their thermal corners and make an offline report.

Run from a Zerix source checkout with Python 3.9+ and a built zerix-agent.
This study is specific to the linked Shaft and housing demonstration.
"""
import argparse
import csv
import json
import math
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "services" / "ai"))
sys.dont_write_bytecode = True
from zerix_ai import Zerix, ZerixError


def inspect(client, model, name, conditions):
    ref = {"input": model["output"], "expectedSha256": model["sha256"]}
    scan = client.call("zerix_fits", {**ref, "holeId": 2, "shaftId": 1})
    if len(scan["pairs"]) != 1:
        raise ZerixError("Select exactly one complete bearing and shaft pair.")
    p = scan["pairs"][0]
    pair = {k: p[k] for k in ("holeId", "holeFace", "shaftId", "shaftFace")}
    if not math.isclose(p["shaftDiameterMm"], 24.) or p["axisOffsetMm"] > 1e-8:
        raise ZerixError("Expected a concentric 24 mm demonstration shaft.")
    checks = client.call("zerix_scan", ref)
    if not checks["complete"] or checks["errors"] or checks["interferences"]:
        raise ZerixError("Nominal assembly did not complete a clean interference check.")
    corners = []
    for h in (0, conditions["holeDeltaC"]):
        for s in (0, conditions["shaftDeltaC"]):
            settings = {**conditions, "holeDeltaC": h, "shaftDeltaC": s}
            r = client.call("zerix_fit", {**ref, **pair, "settings": settings})
            values = {k: r[k] for k in ("minRadialMm", "maxRadialMm", "marginMm",
                                        "meetsRequirement", "requiredBoreIncreaseUm")}
            corners.append(dict(holeDeltaC=h, shaftDeltaC=s, **values))
    return dict(name=name, diameterMm=p["holeDiameterMm"], pair=pair,
                minMm=min(c["minRadialMm"] for c in corners), scanInterferences=checks["interferences"],
                inputSha256=model["sha256"], corners=corners)


def build(agent, out):
    settings = json.loads((ROOT / "examples/fit-settings.json").read_bytes())
    client = Zerix(out, agent=agent)
    original = client.call("zerix_sample", {"name": "parameters", "output": "original.zasm"})
    base = inspect(client, original, "original", settings)
    designs = [base]
    # The affine clearance bound attains its minimum at a corner. The two
    # diagonal endpoints alone suffice only for proportional heating.
    for name in ("ramp", "independent"):
        corners = base["corners"]
        if name == "ramp":
            corners = [corners[0], corners[-1]]
        # Increase the linked radial parameter in steps of one micrometre.
        extra_um = math.ceil(max(c["requiredBoreIncreaseUm"] for c in corners)/2)
        value = (150+extra_um)/1000
        model = client.call("zerix_configure", {
            "input": original["output"], "expectedSha256": original["sha256"],
            "parameters": [{"name": "clearance", "value": value}], "output": name+".zasm"})
        result = inspect(client, model, name, settings)
        if not math.isclose(result["diameterMm"], 24+2*value):
            raise ZerixError("Unexpected regenerated bore diameter.")
        designs.append(result)
    if not all(c["meetsRequirement"] for c in designs[-1]["corners"]):
        raise ZerixError("The regenerated design still misses a temperature corner.")
    for ext in ("step", "glb"):
        client.call("zerix_convert", {"input": model["output"], "expectedSha256": model["sha256"],
                                      "output": "independent."+ext})
    data = {"targetMm": settings["requiredRadialMm"], "settings": settings, "designs": designs}
    (out/"study.json").write_text(json.dumps(data, indent=2, allow_nan=False)+"\n", encoding="utf-8")
    fields = list(base["corners"][0])
    with (out/"study.csv").open("x", encoding="utf-8", newline="") as file:
        writer = csv.writer(file)
        writer.writerow(["name", "diameterMm", *fields])
        for design in designs:
            for c in design["corners"]:
                writer.writerow([design["name"], design["diameterMm"], *(c[k] for k in fields)])
    return data


def render(data, out):
    text = (HERE / "template.html").read_text(encoding="utf-8")
    if text.count("@@DATA@@") != 1:
        raise ValueError("Expected a single JSON slot.")
    raw = json.dumps(data, allow_nan=False, separators=(",", ":")).replace("<", "\\u003c")
    (out / "index.html").write_text(text.replace("@@DATA@@", raw), encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--agent", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True, help="New folder")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=False)
    results = build(args.agent.resolve(strict=True), args.out.resolve())
    render(results, args.out)

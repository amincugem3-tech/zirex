"""Rebuild six variants of the linked bearing and compare both radial margins."""

import argparse
import csv
import json
import math
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "services" / "ai"))
sys.dont_write_bytecode = True
from zerix_ai import Zerix, ZerixError


def inspect(client, model, limits, delta):
    ref = {"input": model["output"], "expectedSha256": model["sha256"]}
    pairs = client.call("zerix_fits", {**ref, "holeId": 2, "shaftId": 1})["pairs"]
    if len(pairs) != 1:
        raise ZerixError("Select exactly one complete shaft and housing pair.")
    p = pairs[0]
    for key, value in (("shaftDiameterMm", 24.), ("holeDiameterMm", 24.3 + delta/1000),
                       ("axisOffsetMm", 0.), ("overlapMm", 32.)):
        if not math.isclose(p[key], value, rel_tol=0, abs_tol=1e-8):
            raise ZerixError(f"Unexpected {key} after rebuilding {model['output']}.")
    ids = {k: p[k] for k in ("holeId", "holeFace", "shaftId", "shaftFace")}
    fit = client.call("zerix_fit_window", {**ref, **ids, "settings": limits})
    check = client.call("zerix_scan", ref)
    if not check["complete"] or check["errors"] or check["interferences"]:
        raise ZerixError("Incomplete or failed nominal interference check.")
    lo, hi = fit["lowerMarginMm"] * 1000, fit["upperMarginMm"] * 1000
    return {"file": model["output"], "diameterChangeUm": delta,
            "boreMm": round(p["holeDiameterMm"], 6),
            "lowerMarginUm": round(lo, 8), "upperMarginUm": round(hi, 8),
            "worstMarginUm": round(min(lo, hi), 8), "meetsWindow": fit["meetsWindow"],
            "sha256": model["sha256"]}


def build(agent, out):
    if out.exists() or out.is_symlink():
        raise ValueError("Choose a new destination directory.")
    limits = json.loads((ROOT / "examples/window-settings.json").read_bytes())
    if limits["boreStepUm"] != 2:
        raise ValueError("This example uses 2 µm diameter increments.")
    out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as tmp:
        work = Path(tmp)
        client = Zerix(work, agent=agent)
        base = client.call("zerix_sample", {"name": "parameters", "output": "base.zasm"})
        rows = []
        # Every candidate starts from the same unmodified geometry.
        for change in range(10, 21, 2):
            model = client.call("zerix_configure", {
                "input": base["output"], "expectedSha256": base["sha256"],
                "parameters": [{"name": "clearance", "value": .15 + change/2000}],
                "output": f"bore-{24300 + change}.zasm"})
            rows.append(inspect(client, model, limits, change))
        with (work / "margins.csv").open("x", encoding="utf-8", newline="") as stream:
            writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
            writer.writeheader()
            writer.writerows(rows)
        out.mkdir()
        for name in ["margins.csv", *(r["file"] for r in rows)]:
            (work / name).rename(out / name)
    valid = [r for r in rows if r["meetsWindow"]]
    return {"valid": len(valid), "nearest": valid[0] if valid else None,
            "largestWorstMargin": max(valid, key=lambda x: x["worstMarginUm"], default=None)}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--agent", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(build(args.agent.resolve(strict=True), args.out.absolute()), indent=2))
    except (OSError, ValueError, ZerixError) as err:
        parser.error(str(err))

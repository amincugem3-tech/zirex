"""Compare nine shaft fits locally and export the lightest qualifying assembly."""

import argparse
import json
import math
from pathlib import Path
import sys
import uuid

from zerix_ai import Zerix, ZerixError


def fit_study(client):
    base = "fit-" + uuid.uuid4().hex[:12]
    sample = client.call("zerix_sample", {"name": "parameters", "output": base + "-source.zasm"})
    source = {"input": sample["output"], "expectedSha256": sample["sha256"]}
    pair = {"a": 1, "b": 2}  # Shaft and housing
    candidates = [
        {"name": f"D{diameter} C{clearance:+.2f}",
         "values": [{"name": "shaft_d", "value": diameter}, {"name": "clearance", "value": clearance}]}
        for diameter in (20, 24, 28) for clearance in (-0.10, 0.10, 0.20)
    ]
    request = {**source, "pair": pair, "variants": candidates}
    study = client.call("zerix_variants", request)
    if not study["complete"] or study["succeeded"] != len(candidates):
        raise ZerixError("The study is incomplete. Check all candidate dimensions before selecting a fit.")

    # Use the measured gap between solids. A negative requested clearance
    # creates interference and must never qualify as a gap.
    eligible = []
    for row in study["rows"]:
        values = {item["name"]: item["value"] for item in row["values"]}
        if (values["shaft_d"] >= 24 and row["pair"]["state"] == "Clearance"
                and row["pair"]["gapMm"] >= 0.15):
            eligible.append(row)
    if not eligible:
        raise ZerixError("No shaft of at least 24 mm passed the 0.15 mm gap requirement.")
    best = min(eligible, key=lambda row: row["massG"])
    report = client.call("zerix_report", {**request, "report": "variants", "output": base + ".csv"})
    if not report["complete"] or report["succeeded"] != len(candidates):
        raise ZerixError("The variant report is incomplete.")

    selected = client.call("zerix_configure", {**source, "parameters": best["values"], "output": base + ".zasm"})
    model = {"input": selected["output"], "expectedSha256": selected["sha256"]}
    fit = client.call("zerix_pair", {**model, **pair})
    mass = client.call("zerix_mass", model)
    if (fit["state"] != "Clearance" or fit["gapMm"] < 0.15
            or not math.isclose(fit["gapMm"], best["pair"]["gapMm"], abs_tol=1e-6)
            or not math.isclose(mass["massG"], best["massG"], rel_tol=1e-5)):
        raise ZerixError("The saved assembly disagrees with the predicted fit or mass.")
    scan = client.call("zerix_scan", model)
    if not scan["complete"] or scan["interferences"] != 0:
        raise ZerixError("The full assembly scan failed or detected interference.")

    step = client.call("zerix_convert", {**model, "output": base + ".step"})
    image = client.call("zerix_viewport", {**model, "dimensions": True, "output": base + ".png"})
    return {"ok": True, "studied": len(candidates), "qualified": len(eligible), "selected": best["name"],
            "dimensionsMm": {p["name"]: p["value"] for p in selected["parameters"]},
            "gapMm": fit["gapMm"], "massG": mass["massG"], "pairs": scan["pairs"],
            "interferences": scan["interferences"],
            "files": [item["output"] for item in (sample, report, selected, step, image)]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("workspace", type=Path)
    parser.add_argument("--agent", type=Path)
    args = parser.parse_args()
    try:
        result = fit_study(Zerix(args.workspace, agent=args.agent))
        print(json.dumps(result, indent=2, allow_nan=False))
    except (OSError, ValueError, ZerixError) as exc:
        print(json.dumps({"ok": False, "error": str(exc)}), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

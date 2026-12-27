"""Fit an effective K-factor on a copy, verify its development and publish a flat pattern."""
import argparse
import hashlib
import json
import math
from pathlib import Path

from zerix_ai import Zerix, ZerixError


def calibrate(client, source, part_id, measured_mm):
    """Use a stable file revision throughout, checking each new output separately."""
    target = "calibrated.zasm"
    ref = {"input": source, "id": part_id}
    before = client.call("zerix_unfold", ref)
    locked = {"input": source, "expectedSha256": before["inputSha256"]}
    fit = client.call("zerix_calibrate", dict(locked, id=part_id, blankLengthMm=measured_mm))
    # Recalculate the local schedule length using the measured part and proposed K.
    lengths = [before["firstStraightMm"]]
    for row in before["bends"]:
        lengths.extend((row["straightAfterMm"], math.radians(abs(row["angleDeg"])) *
                        (row["insideRadiusMm"] + fit["kFactor"] * before["thicknessMm"])))
    if not math.isclose(math.fsum(lengths), measured_mm, abs_tol=1e-7, rel_tol=0):
        raise ZerixError("The fitted development disagrees with the test blank.")
    saved = client.call("zerix_edit", dict(locked, output=target,
                        parts=[{"id": part_id, "shape": {"kFactor": fit["kFactor"]}}]))
    revised = {"input": target, "id": part_id, "expectedSha256": saved["sha256"]}
    after = client.call("zerix_unfold", revised)
    diff = client.call("zerix_compare", dict(locked, candidate=target))
    if (diff["candidateSha256"] != saved["sha256"]
            or not math.isclose(after["flatLengthMm"], measured_mm, abs_tol=1e-7, rel_tol=0)
            or abs(diff["massChangeG"]) > 1e-7
            or any(row["slot"] != part_id or "Geometry" in row["change"] for row in diff["changes"])):
        raise ZerixError("Review the revised model. The expected calibration could not be verified.")
    files = {target: saved["sha256"]}
    for name in ("blank.dxf", "drawing.svg", "schedule.csv"):
        result = client.call("zerix_unfold_export", dict(revised, output=name))
        files[name] = result["sha256"]
    return {"input": source, "inputSha256": before["inputSha256"], "id": part_id,
            "originalK": before["kFactor"], "originalLengthMm": before["flatLengthMm"],
            "kFactor": after["kFactor"], "flatLengthMm": after["flatLengthMm"],
            "markCentersMm": [b["centerMm"] for b in after["bends"]], "outputs": files}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("workspace", type=Path, help="Local folder with unused output names")
    parser.add_argument("--agent", type=Path)
    parser.add_argument("--input", help="Existing .zasm basename, defaults to generating a demonstration rail")
    parser.add_argument("--id", type=int, default=1, help="One-based Sheet component ID")
    parser.add_argument("--blank-mm", type=float, required=True, help="Measured test strip length in mm")
    args = parser.parse_args()
    if not (0 < args.blank_mm <= 100000) or not (1 <= args.id <= 96):
        parser.error("Use a positive blank length up to 100000 mm and a component ID from 1 to 96.")
    args.workspace.mkdir(parents=True, exist_ok=True)
    names = ["calibrated.zasm", "blank.dxf", "drawing.svg", "schedule.csv"]
    if not args.input:
        names.append("rail.zasm")
    for name in names:
        path = args.workspace / name
        if path.exists() or path.is_symlink():
            parser.error(f"{name} already exists. Use a fresh project folder.")
    client = Zerix(args.workspace, agent=args.agent, only=["zerix_sample", "zerix_edit",
                   "zerix_unfold", "zerix_unfold_export", "zerix_calibrate", "zerix_compare"])
    source = args.input or client.call("zerix_sample", {"name":"sheet", "output":"rail.zasm"})["output"]
    report = calibrate(client, source, args.id, args.blank_mm)
    for name, digest in report["outputs"].items():
        if hashlib.sha256((args.workspace / name).read_bytes()).hexdigest() != digest:
            raise ZerixError("An output changed after export.")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    try:
        main()
    except (OSError, ZerixError, ValueError) as exc:
        raise SystemExit(str(exc))

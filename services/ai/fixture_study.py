"""Find the tallest SCARA divider in a discrete set that passes a sampled gap target."""
import argparse
import json
import math
from pathlib import Path
import sys
import uuid

from sweep import check_sweep
from zerix_ai import Zerix, ZerixError

HEIGHTS = (51, 45, 42, 41, 40, 38)
JAWS = (15, 16)
DIVIDER = 20


def evaluate(report, samples, target):
    check_sweep(report, samples, target)
    if not report["complete"] or report["truncated"] or report["errors"] or report["pairs"] != 190:
        raise ZerixError("Missing or incomplete fixture measurements. No choice can be made.")
    # The base is deliberately in contact with the divider. Do not penalize this
    # or the contact surfaces inside joints. Reject interferences anywhere.
    jaw_events = [e for e in report["events"] if e["a"] in JAWS and e["b"] == DIVIDER]
    return {"interferences": report["interferences"], "jawEvents": len(jaw_events),
            "qualifies": not jaw_events and not report["interferences"]}


def study(client, target=4.0):
    if not math.isfinite(target) or not 0 <= target <= 1000:
        raise ValueError("Choose a finite threshold between 0 and 1000 mm.")
    name = "fixture-" + uuid.uuid4().hex[:12]
    base = client.call("zerix_sample", dict(name="fixture", output=name + "-51.zasm"))
    source = dict(input=base["output"], expectedSha256=base["sha256"])
    clip = client.call("zerix_keyframes", dict(source, output=name + ".zmotion"))
    motion = dict(clip=clip["output"], expectedClipSha256=clip["sha256"])
    rows = []
    for height in HEIGHTS:
        model = base if height == HEIGHTS[0] else client.call("zerix_configure", dict(
            source, parameters=[dict(name="divider", value=height)], output=f"{name}-{height}.zasm"))
        request = dict(motion, input=model["output"], expectedSha256=model["sha256"])
        data = client.call("zerix_sweep", dict(request, samples=81, clearanceMm=target))
        rows.append(dict(heightMm=height, **request, **evaluate(data, 81, target)))

    eligible = [r for r in rows if r["qualifies"]]
    result = dict(ok=True, sampledOnly=True, thresholdMm=target, samples=81,
                  candidates=rows, selected=None, criterion="Both jaw gaps strictly above the threshold and no interference.")
    if not eligible:
        return result

    best = max(eligible, key=lambda r: r["heightMm"])
    request = dict(motion, input=best["input"], expectedSha256=best["expectedSha256"])
    final = client.call("zerix_sweep_export", dict(request, samples=121, clearanceMm=target, output=name + ".json"))
    if not evaluate(final, 121, target)["qualifies"]:
        raise ZerixError("The denser sweep rejected the candidate. Review the motion.")
    gaps, bounds = [], []
    for jaw in JAWS:
        trace = client.call("zerix_trace", dict(request, samples=121, id=jaw, other=DIVIDER))
        gap = trace["minGapMm"]
        if not math.isfinite(gap) or gap <= target or trace["interferences"] or trace["contacts"]:
            raise ZerixError("The jaw trace did not confirm the requested clearance.")
        gaps.append(gap)
        guard = client.call("zerix_guard", dict(request, a=jaw, b=DIVIDER, clearanceMm=target, budget=1024))
        if (guard["status"] != "Clear" or not guard["resolved"]
                or not target < guard["lowerBoundMm"] <= gap + 1e-6):
            raise ZerixError("The pair search could not establish clearance throughout the motion.")
        bounds.append(guard["lowerBoundMm"])
    glb = client.call("zerix_sequence_export", dict(request, output=name + ".glb"))
    result["selected"] = dict(heightMm=best["heightMm"], input=best["input"], samples=121,
                              minJawGapsMm=gaps, jawLowerBoundsMm=bounds,
                              report=final["output"], animation=glb["output"])
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("workspace", type=Path)
    parser.add_argument("--agent", type=Path)
    parser.add_argument("--threshold", type=float, default=4.0, help="Require a gap strictly above this many mm")
    args = parser.parse_args()
    try:
        print(json.dumps(study(Zerix(args.workspace, agent=args.agent), args.threshold), indent=2, allow_nan=False))
    except (OSError, ValueError, ZerixError) as exc:
        print(json.dumps({"ok": False, "error": str(exc)}), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

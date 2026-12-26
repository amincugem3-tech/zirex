"""Build a constrained mounting plate and check that its bolts follow a resize."""

import argparse
import json
import math
from pathlib import Path
import sys
import uuid

from zerix_ai import Zerix, ZerixError


def plate_design(client):
    prefix = "plate-" + uuid.uuid4().hex[:12]
    files = []

    def save(tool, suffix, **args):
        result = client.call(tool, {**args, "output": prefix + suffix})
        files.append(result["output"])
        return {"input": result["output"], "expectedSha256": result["sha256"]}

    # Fix the lower left corner, dimension two spans, then align all four edges.
    profile = {"kind": "Sketch", "height": 12,
               "points": [[-50, -30], [50, -30], [50, 30], [-50, 30]],
               "constraints": [
                   {"rule": "FixX", "a": 1, "b": 1, "value": -50},
                   {"rule": "FixY", "a": 1, "b": 1, "value": -30},
                   {"rule": "DeltaX", "a": 1, "b": 2, "value": 100},
                   {"rule": "DeltaY", "a": 1, "b": 4, "value": 60},
                   {"rule": "Horizontal", "a": 1, "b": 2},
                   {"rule": "Vertical", "a": 2, "b": 3},
                   {"rule": "Horizontal", "a": 3, "b": 4},
                   {"rule": "Vertical", "a": 4, "b": 1},
               ]}
    blank = save("zerix_design", "-blank.zasm", title="Adjustable two-bolt mount",
                 parts=[{"name": "Base", "shape": profile, "rgb": "337c97", "density": 2.7}])
    milled = save("zerix_machine", "-milled.zasm", **blank, id=1, actions=[
        {"op": "add", "key": "seat", "kind": "Pocket", "length": 52, "width": 32, "depth": 4},
        {"op": "add", "key": "guide", "kind": "Slot", "length": 32, "width": 10},
        {"op": "add", "key": "left", "kind": "Hole", "x": -38, "width": 7},
        {"op": "add", "key": "right", "kind": "Hole", "x": 38, "width": 7},
    ])
    links = {"constraint.1": "-span / 2", "constraint.2": "-breadth / 2",
             "constraint.3": "span", "constraint.4": "breadth",
             "cut.left.x": "margin - span / 2", "cut.right.x": "span / 2 - margin",
             "cut.seat.length": "span - 4 * margin", "cut.guide.length": "span - 4 * margin - 20"}
    linked = save("zerix_configure", "-linked.zasm", **milled,
                  parameters=[{"name": "span", "value": 100}, {"name": "breadth", "value": 60},
                              {"name": "margin", "value": 12}],
                  bindings=[{"id": 1, "field": key, "expression": expr} for key, expr in links.items()])

    # The shoulder sits on the plate top at each named hole center.
    fasteners = [{"name": "M6 " + key, "parentId": 1, "mate": "Fixed", "target": "CutTop." + key,
                  "source": "Shoulder", "rgb": "e6a543", "density": 7.85,
                  "shape": {"kind": "Bolt", "length": 6, "height": 16, "hub": 10, "rise": 4}}
                 for key in ("left", "right")]
    original = save("zerix_edit", "-100.zasm", **linked, parts=fasteners)
    wide = save("zerix_configure", "-130.zasm", **original, parameters=[{"name": "span", "value": 130}])

    def check_spacing(model, span):
        info = client.call("zerix_inspect", model)
        plate = info["parts"][0]
        if plate["dof"] != 0 or not math.isclose(info["sizeMm"][0], span, abs_tol=1e-5):
            raise ZerixError("Check the sketch constraints and overall plate length.")
        spacing = client.call("zerix_measure", {**model, "from": {"id": 2, "anchor": "Shoulder"},
                                                "to": {"id": 3, "anchor": "Shoulder"}})
        if not math.isclose(spacing["distanceMm"], span - 24, abs_tol=1e-5):
            raise ZerixError("The bolt spacing did not follow the linked mounting holes.")
        return spacing["distanceMm"]

    before = check_spacing(original, 100)
    after = check_spacing(wide, 130)
    scan = client.call("zerix_scan", wide)
    if not scan["complete"] or scan["interferences"] or scan["pairs"] != 3:
        raise ZerixError("Assembly scan failed or detected interference. Exports skipped.")
    save("zerix_convert", "-130.step", **wide)
    save("zerix_viewport", "-130.png", **wide, dimensions=True)
    return {"ok": True, "spacingBeforeMm": before, "spacingAfterMm": after,
            "pairs": scan["pairs"], "contacts": scan["contacts"],
            "interferences": scan["interferences"], "files": files}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("workspace", type=Path)
    parser.add_argument("--agent", type=Path)
    args = parser.parse_args()
    try:
        result = plate_design(Zerix(args.workspace, agent=args.agent))
        print(json.dumps(result, indent=2, allow_nan=False))
    except (OSError, ValueError, ZerixError) as exc:
        print(json.dumps({"ok": False, "error": str(exc)}), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

"""Build and measure a shaft support locally, or print tool definitions."""

import argparse
import json
from pathlib import Path
import sys
import uuid

from zerix_ai import Zerix, ZerixError


def support():
    parts = [
        {"name": "Base", "rgb": "244963", "density": 2.7,
         "shape": {"kind": "Plate", "length": 108, "width": 64, "height": 10,
                   "fillet": 9, "count": 2, "diameter": 9, "pitch": 82}},
        {"name": "Support", "rgb": "218987", "density": 2.7, "parentId": 1, "mate": "Stack",
         "shape": {"kind": "Flange", "length": 54, "height": 7, "bore": 24.2,
                   "hub": 36, "rise": 17, "count": 0}},
        {"name": "Bush", "rgb": "e1a348", "density": 8.8, "parentId": 1, "mate": "Stack",
         "shape": {"kind": "Cylinder", "length": 24, "height": 27, "bore": 16.2}},
        {"name": "Shaft", "rgb": "a4bdcb", "density": 7.85, "parentId": 1, "mate": "Stack",
         "shape": {"kind": "Shaft", "length": 16, "height": 30, "hub": 10, "rise": 14}},
    ]
    for hole in (1, 2):
        parts.append({"name": f"Bolt {hole}", "parentId": 1, "mate": "Fixed",
                      "target": "HoleTop", "hole": hole, "source": "Shoulder",
                      "shape": {"kind": "Bolt", "length": 8, "height": 10,
                                "hub": 13, "rise": 5}})
    return parts


def demo(client, render=False):
    # Fresh names on every run. No cleanup of other projects on a failed step.
    base = "support-" + uuid.uuid4().hex[:12]
    model = base + ".zasm"
    created = client.call("zerix_design", {"output": model, "title": "Shaft support",
                                            "parts": support()})
    source = {"input": model, "expectedSha256": created["sha256"]}
    pair = client.call("zerix_pair", {**source, "a": 3, "b": 4})
    if pair.get("state") != "Clearance" or abs(pair["gapMm"] - 0.1) > 1e-5:
        raise ZerixError("Unexpected clearance between the shaft and bushing.")
    mass = client.call("zerix_mass", source)
    files = [model]
    outputs = [("zerix_convert", ".step", {}), ("zerix_convert", ".glb", {}),
               ("zerix_viewport", ".png", {"dimensions": True})]
    if render:
        outputs.append(("zerix_render", "-studio.png", {"width": 960, "height": 720,
                                                       "samples": 8}))
    for name, suffix, options in outputs:
        filename = base + suffix
        client.call(name, {**source, **options, "output": filename})
        files.append(filename)
    return {"ok": True, "files": files, "gapMm": pair["gapMm"], "massG": mass["massG"]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("workspace", type=Path)
    parser.add_argument("--agent", type=Path)
    parser.add_argument("--blender", type=Path)
    parser.add_argument("--schemas", choices=Zerix.FORMATS)
    args = parser.parse_args()
    try:
        client = Zerix(args.workspace, agent=args.agent, blender=args.blender)
        result = client.tools(args.schemas) if args.schemas else demo(client, bool(args.blender))
        print(json.dumps(result, indent=2, allow_nan=False))
    except (OSError, ValueError, ZerixError) as exc:
        print(json.dumps({"ok": False, "error": str(exc)}), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

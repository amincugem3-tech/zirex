"""Compare two poses of a saved Zerix assembly from a host process. Python 3.9+."""

import argparse
import json
import math
from pathlib import Path
import subprocess
import sys
import tempfile


def compare_pose(cli, project, joint, value, moving, reference, samples=12):
    """Return a JSON-compatible report or raise on any incomplete calculation.

    All component IDs are one-based. The comparison uses one private snapshot.
    The sampled study covers the full travel limits, which may extend beyond
    the requested position. The endpoint checks also run for off-grid values.
    """
    binary = Path(cli).resolve(strict=True)
    if not math.isfinite(value):
        raise ValueError("A finite joint value is required.")
    with tempfile.TemporaryDirectory(prefix="Zerix review ") as folder:
        def run(*args):
            result = subprocess.run(
                [str(binary), "assembly", *map(str, args)], cwd=folder,
                stdin=subprocess.DEVNULL, capture_output=True, timeout=180)
            try:
                reply = json.loads(result.stdout)
            except ValueError as exc:
                raise RuntimeError(f"No valid reply for {args[0]} (exit {result.returncode})") from exc
            if not isinstance(reply, dict):
                raise RuntimeError("Expected a JSON object from Zerix.")
            if result.returncode or reply.get("ok") is not True:
                raise RuntimeError(reply.get("error", f"Failed to calculate {args[0]}"))
            return reply

        def measure(name):
            mass = run("mass", name)
            pair = run("pair", name, moving, reference)
            return {"massG": mass["massG"], "centerMm": mass["centerMm"],
                    "principalGmm2": mass["principalGmm2"], "pair": pair}

        with Path(project).open("rb") as source:
            data = source.read(64 * 1024 * 1024 + 1)
        if len(data) > 64 * 1024 * 1024:
            raise ValueError("Assembly exceeds the 64 MiB limit.")
        Path(folder, "input.zasm").write_bytes(data)
        run("joint", "input.zasm", joint, value, "trial.zasm")
        study = run("study", "input.zasm", joint, moving, reference, samples)
        if len(study["rows"]) != samples:
            raise RuntimeError("Incomplete travel study.")
        before, after = measure("input.zasm"), measure("trial.zasm")
        delta = [after["centerMm"][i] - before["centerMm"][i] for i in range(3)]
        return {"ok": True, "joint": joint, "requested": value, "unit": study["unit"],
                "before": before, "after": after, "centerShiftMm": delta,
                "sampledOnly": True, "fullRangeStudy": study}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cli", type=Path)
    parser.add_argument("project", type=Path)
    parser.add_argument("joint", type=int)
    parser.add_argument("value", type=float)
    parser.add_argument("moving", type=int)
    parser.add_argument("reference", type=int)
    parser.add_argument("--samples", type=int, default=12)
    try:
        report = compare_pose(**vars(parser.parse_args()))
        print(json.dumps(report, allow_nan=False, indent=2))
    except (OSError, ValueError, RuntimeError, subprocess.TimeoutExpired,
            KeyError, TypeError, IndexError) as exc:
        print(json.dumps({"ok": False, "error": str(exc)}))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

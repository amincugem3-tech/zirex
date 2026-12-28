"""Convert the standard Zerix SCARA assembly to a four-control FreeCAD document.

Only the original 16-part robot is supported. A custom clip can supply the
starting pose, and the resulting native document needs no macro to edit.
"""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile


HERE = Path(__file__).resolve().parent


def generate(cli, freecad, source, clip, seconds, output):
    if output.suffix.lower() != ".fcstd" or os.path.lexists(output):
        raise ValueError("Choose a new .FCStd output path.")
    if not math.isfinite(seconds):
        raise ValueError("Choose a finite start time.")
    cli, freecad = (str(path.resolve(strict=True)) for path in (cli, freecad))
    with tempfile.TemporaryDirectory(prefix="scara-", dir=output.parent) as folder:
        work = Path(folder).resolve()

        def run(*args):
            result = subprocess.run([cli, "assembly", *args], cwd=work, capture_output=True, timeout=90)
            reply = json.loads(result.stdout)
            if result.returncode or not reply.get("ok"):
                raise ValueError(reply.get("error", "Assembly operation failed."))
            return reply

        # Regenerate the template using this installation. Never accept other
        # geometry under the same title, as the articulation is sample-specific.
        model = run("sample", "robot", "template.zasm")
        original = json.loads((work / "template.zasm").read_bytes())
        if source and json.loads(source.read_bytes()) != original:
            raise ValueError("Supply the stock robot.zasm. Use --motion and --time to specify a new pose.")
        plan = "default"
        if clip:
            if clip.stat().st_size > 512 * 1024:
                raise ValueError("Oversized clip.")
            shutil.copyfile(clip, work / "plan.zmotion")
            plan = "plan.zmotion"
        run("convert", "template.zasm", "robot.step")
        samples = []
        # The two extra poses exercise signed rotations, the slider and wrist
        # even if the user's own clip has just one motion track.
        for i, (motion, time) in enumerate([(plan, seconds), ("default", 1.15), ("default", 2)]):
            path = f"sample-{i}.zasm"
            pose = run("sequence", "template.zasm", motion, str(time), path)
            masses = run("mass", path)
            samples.append({"controls": [pose["parts"][j]["travel"] for j in (4, 8, 12, 13)],
                            "centers": [p["centerMm"] for p in masses["parts"]]})
        wrist = run("joint", "sample-1.zasm", "14", "47", "yaw.zasm")
        samples.append({"controls": [wrist["parts"][j]["travel"] for j in (4, 8, 12, 13)],
                        "centers": [p["centerMm"] for p in run("mass", "yaw.zasm")["parts"]]})
        (work / "checks.json").write_text(json.dumps({"parts": model["parts"], "samples": samples}),
                                          encoding="utf-8")
        cmd = [freecad, "-u", str(work / "user.cfg"), "-s", str(work / "system.cfg"),
               str(HERE / "SCARA.FCMacro")]
        process = subprocess.run(cmd, env=dict(os.environ, ZERIX_SCARA=str(work)), cwd=work,
                                 stdin=subprocess.DEVNULL, capture_output=True, timeout=180)
        result = work / "result.json"
        if process.returncode or not result.exists():
            raise RuntimeError((process.stdout+process.stderr)[-1500:].decode(errors="replace"))
        checks = json.loads(result.read_bytes())
        if not checks["ok"]:
            raise ValueError(checks["error"])
        target = work / "robot.FCStd"
        with zipfile.ZipFile(target) as z:
            if "Document.xml" not in z.namelist() or z.testzip():
                raise RuntimeError("Cannot verify native FreeCAD archive.")
        data = target.read_bytes()
        with output.open("xb") as f:
            f.write(data)
        return {**checks, "sha256": hashlib.sha256(data).hexdigest(), "time": seconds}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--freecad", type=Path, required=True, help="FreeCADCmd executable 1.0+")
    parser.add_argument("--input", type=Path, help="Optional original robot.zasm reference")
    parser.add_argument("--motion", type=Path, help="Optional .zmotion for the stock SCARA model")
    parser.add_argument("--time", type=float, default=0, help="Start pose in seconds")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(generate(args.cli, args.freecad, args.input, args.motion,
                                  args.time, args.output), indent=2))
    except (ValueError, RuntimeError, OSError, subprocess.TimeoutExpired) as exc:
        parser.exit(1, str(exc)+"\n")

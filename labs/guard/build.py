"""Recompute the Dash reference with Zerix CLI and refresh the self-contained HTML lab."""
import argparse
import json
import math
from pathlib import Path
import re
import subprocess

HERE = Path(__file__).resolve().parent
EXAMPLES = HERE.parents[1] / "examples"
DATA = re.compile(r'(<script type="application/json" id="report">)(.*?)(</script>)', re.DOTALL)


def reference(seconds):
    """Exact distance and overlap for the two axis-aligned rectangular blocks."""
    x = min(30, max(-30, seconds * 1000 - 600))
    extent = min(x+2, 6) - max(x-2, 4)
    return max(0, -extent), 8 * 10 * max(0, extent)


def verify(report):
    """Refuse to embed a different fixture, unbounded onset or bad measurements."""
    def expect(ok, name):
        if not ok:
            raise ValueError(f"Dash reference failed at {name}")

    expect(report["schema"] == "zerix.guard/1" and (report["a"], report["b"]) == (2, 3), "pair")
    expect(report["status"] == "Violation" and report["resolved"], "status")
    expect(report["seconds"] == 1.2 and report["clearanceMm"] == 0 and report["toleranceMs"] == .1, "options")
    lo, hi = report["possibleFrom"], report["firstHit"]
    expect(0 <= lo <= .602 + 1e-8 and .602 - 1e-8 <= hi <= .608, "onset")
    expect(0 <= hi - lo <= .00010000001 and abs(report["bracketMs"] - (hi - lo)*1000) < 1e-7, "bracket")
    probes = report["probes"]
    expect(0 < len(probes) == report["checks"] <= 512, "checks")
    times = [p["time"] for p in probes]
    expect(times == sorted(set(times)) and min(times) >= 0 and max(times) <= 1.2, "times")
    expect(hi == min(p["time"] for p in probes if p["state"] != "Clear"), "first violation")
    for point in probes:
        gap, volume = reference(point["time"])
        expect(math.isclose(point["gapMm"], gap, abs_tol=1e-5), "distance")
        expect(math.isclose(point["overlapMm3"], volume, abs_tol=1e-4), "overlap")


def measure(cli):
    def call(command, *args):
        process = subprocess.run([cli, "assembly", command, "dash.zasm", "dash.zmotion",
                                  *map(str, args)], cwd=EXAMPLES, timeout=100, capture_output=True)
        if process.returncode:
            raise RuntimeError((process.stdout + process.stderr).decode(errors="replace")[:500])
        return json.loads(process.stdout)

    for count, expected in ((121, 0), (120, 1)):
        sweep = call("sweep", count, 0)
        if not sweep["complete"] or sweep["truncated"] or sweep["interferences"] != expected:
            raise ValueError(f"Unexpected result at {count} uniform positions")
    report = call("guard", 2, 3, 0, .1, 512)
    verify(report)
    return report


def render(template, report):
    encoded = json.dumps(report, ensure_ascii=True, separators=(",", ":"), allow_nan=False).replace("<", r"\u003c")
    html, count = DATA.subn(lambda m: m[1]+encoded+m[3], template)
    if count != 1:
        raise ValueError("Expected exactly one embedded measurement report")
    return html


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cli", type=Path)
    parser.add_argument("--out", type=Path, default=HERE, help="Defaults to refreshing this lab in place.")
    args = parser.parse_args()
    measured = measure(args.cli.resolve(strict=True))
    page = render((HERE/"index.html").read_text(encoding="utf-8"), measured)
    args.out.mkdir(parents=True, exist_ok=True)
    (args.out/"guard.json").write_text(json.dumps(measured, ensure_ascii=False, indent=2)+"\n", encoding="utf-8")
    (args.out/"index.html").write_text(page, encoding="utf-8")
    print(f'{measured["checks"]} checks, onset in [{measured["possibleFrom"]}, {measured["firstHit"]}] s')

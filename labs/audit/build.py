"""Reproduce the two packaged audits from the release's native geometry engine."""
import argparse
import json
from pathlib import Path
import re
import subprocess

HERE = Path(__file__).resolve().parent
DATA = re.compile(r'(<script id="data" type="application/json">)(.*?)(</script>)', re.DOTALL)


def verify(d):
    if (d.get("schema") != "zerix.audit/1" or not d["complete"] or not d["resolved"]
            or d["selected"] != 9 or d["scope"] != "moving" or len(d["rows"]) != 9
            or d["errors"] or d["seconds"] != 1.2 or d["clearanceMm"]):
        raise ValueError("Expected complete Twin shuttle report.")
    pairs = {(r["a"], r["b"]): r for r in d["rows"]}
    if set(pairs) != {(i,j) for i in range(1,7) for j in range(i+1,7) if {i,j} & {2,4}}:
        raise ValueError("Unexpected pair set.")
    if (sum(r["checks"] for r in d["rows"]) != d["checks"]
            or not all(r["resolved"] for r in d["rows"])):
        raise ValueError("Inconsistent pair totals.")
    if d["status"] == "Clear" and d["clear"] == 9:
        if d["firstHit"] is not None or d["violations"]:
            raise ValueError("A clear path cannot contain a hit.")
        if not all(r["lowerBoundMm"] > .999 and r["status"] == "Clear" for r in d["rows"]):
            raise ValueError("Check shortened stroke.")
        return
    if any(d[k] != pairs[4,5][k] for k in ("firstHit","possibleFrom","bracketMs")):
        raise ValueError("First witness and report disagree.")
    if not (d["status"] == "Violation" and d["violations"] == 2 and d["clear"] == 7 and d["firstA"] == 4 and d["firstB"] == 5
            and d["possibleFrom"] <= .302 <= d["firstHit"] and d["bracketMs"] <= .1):
        raise ValueError("Unexpected first contact.")
    for key, t in [((4,5), .302), ((2,3), .602)]:
        row = pairs[key]
        if not (row["status"] == "Violation" and row["possibleFrom"] <= t <= row["firstHit"]
                and row["bracketMs"] <= .1):
            raise ValueError("The audit does not match the analytic contact times.")


def measure(cli):
    directory = HERE.parents[1] / "examples"
    reports = []
    for clip in ("shuttle.zmotion", "shuttle-short.zmotion"):
        raw = subprocess.check_output([cli, "assembly", "audit", "shuttle.zasm", clip,
                                       "moving", "0", "0.1", "512", "8192"], cwd=directory, timeout=120)
        item = json.loads(raw)
        item.pop("ok")
        verify(item)
        reports.append(item)
    if [r["status"] for r in reports] != ["Violation", "Clear"]:
        raise ValueError("Expected collisions only on the original stroke.")
    return reports


def render(template, reports):
    payload = json.dumps(reports, ensure_ascii=False, allow_nan=False, separators=(",",":")).replace("<", r"\u003c")
    html, count = DATA.subn(lambda m: m[1]+payload+m[3], template)
    if count != 1:
        raise ValueError("Expected one embedded data block.")
    return html


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("--out", type=Path, default=HERE)
    opts = parser.parse_args()
    reports = measure(opts.executable.resolve(strict=True))
    html = render((HERE/"index.html").read_text(encoding="utf-8"), reports)
    opts.out.mkdir(exist_ok=True, parents=True)
    for name, row in zip(("shuttle-audit", "shuttle-short-audit"), reports):
        (opts.out/(name+".json")).write_text(json.dumps(row, indent=2, ensure_ascii=False)+"\n", encoding="utf-8")
    (opts.out/"index.html").write_text(html, encoding="utf-8")

"""Find both shuttle collisions, save the first pose and test shorter strokes.

This example changes the prescribed motion. It does not simulate braking or
verify that the shortened stroke still meets a real machine's production needs.
"""
import argparse
import json
from pathlib import Path
import sys
import uuid

from zerix_ai import Zerix, ZerixError


def checked(report):
    """Refuse a partial audit even if it already contains a measured hit."""
    if (report["scope"] != "moving" or report["selected"] != 9 or not report["complete"]
            or not report["resolved"] or report["errors"] or report["unresolved"]):
        raise ZerixError("The audit could not resolve every moving pair. Inspect the saved report.")
    return report


def shorten(track, time):
    """Preserve the linear approach up to time and hold that position."""
    keys = track["keys"]
    for i, (start, end) in enumerate(zip(keys, keys[1:])):
        if start["time"] + .001 <= time < end["time"] and time <= keys[-1]["time"] - .001:
            fraction = (time - start["time"]) / (end["time"] - start["time"])
            value = start["value"] + fraction * (end["value"] - start["value"])
            return dict(joint=track["joint"], keys=keys[:i+1] + [
                dict(time=time, value=value), dict(time=keys[-1]["time"], value=value)])
    raise ZerixError("There is no room to insert a stop on this track.")


def study(client):
    prefix = "shuttle-" + uuid.uuid4().hex[:12]
    base = client.call("zerix_sample", dict(name="shuttle", output=prefix + ".zasm"))
    src = dict(input=base["output"], expectedSha256=base["sha256"])
    clip = client.call("zerix_keyframes", dict(src, output=prefix + ".zmotion"))
    motion = dict(src, clip=clip["output"], expectedClipSha256=clip["sha256"])
    before = checked(client.call("zerix_audit_export", dict(motion, output=prefix + "-before.json")))
    hits = {(r["a"], r["b"]): r for r in before["rows"] if r["status"] == "Violation"}
    if set(hits) != {(2, 3), (4, 5)} or before["status"] != "Violation":
        raise ZerixError("Unexpected collision pairs. Review the input before changing the motion.")

    pose = client.call("zerix_sequence_export", dict(motion, time=before["firstHit"],
                                                    output=prefix + "-first.zasm"))
    witness = client.call("zerix_pair", dict(input=pose["output"], expectedSha256=pose["sha256"],
                                             a=before["firstA"], b=before["firstB"]))
    if witness["state"] not in ("Contact", "Interference"):
        raise ZerixError("The exported pose did not reproduce the measured contact.")

    # Use the *lower* end of each bracket, then back off 1 ms more. This
    # changes the stroke of each axis independently and keeps the clip length.
    stops = {a: r["possibleFrom"] - .001 for (a, b), r in hits.items()}
    tracks = [shorten(t, stops[t["joint"]]) for t in clip["tracks"]]
    trial = client.call("zerix_keyframes", dict(src, seconds=clip["seconds"], tracks=tracks,
                                              output=prefix + "-short.zmotion"))
    revised = dict(src, clip=trial["output"], expectedClipSha256=trial["sha256"])
    after = checked(client.call("zerix_audit_export", dict(revised, output=prefix + "-after.json")))
    if after["status"] != "Clear" or after["clear"] != before["selected"]:
        raise ZerixError("Review the shortened clip. A moving pair still needs attention.")
    animation = client.call("zerix_sequence_export", dict(revised, output=prefix + "-short.glb"))
    return dict(ok=True, scope="moving", input=src["input"], originalClip=clip["output"],
                before=before["output"], firstPair=[before["firstA"], before["firstB"]],
                firstHit=before["firstHit"], firstPose=pose["output"], stopTimes=stops,
                revisedClip=trial["output"], after=after["output"], animation=animation["output"],
                checkedPairs=after["selected"], clearPairs=after["clear"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("workspace", type=Path)
    parser.add_argument("--agent", type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(study(Zerix(args.workspace, agent=args.agent)), indent=2, allow_nan=False))
    except (OSError, ValueError, ZerixError) as exc:
        print(json.dumps({"ok": False, "error": str(exc)}), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

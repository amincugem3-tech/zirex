"""Generate and round-trip a six-station motion example with the stock Zerix agent."""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import math
import struct
import subprocess


def tracks_for_station(station):
    for joint in ([5, 9, 13, 14] if station in (2, 3) else [5, 9]):
        keys = []
        for i in range(64):
            phase = math.tau * ((i % 63)/21 + station/6)
            a = -45 * math.cos(phase)
            b = 60 * math.cos(phase)
            height = -35 * math.cos(phase)**8
            value = {5:a, 9:b, 13:height, 14:-a-b}[joint]
            keys.append({"time": round(12*i/63, 8), "value": round(value, 7)})
        yield {"joint":station*16+joint, "keys":keys}


def check(condition, message):
    if not condition:
        raise ValueError(message)


def make_cell(folder, agent):
    folder.mkdir(exist_ok=False)
    agent = str(agent.resolve(strict=True))

    def call(tool, **kwargs):
        p = subprocess.run([agent, "--workspace", str(folder.resolve()), "call", "zerix_"+tool],
                           input=json.dumps(kwargs).encode(), timeout=240, capture_output=True)
        result = json.loads(p.stdout)
        check(not p.returncode and result["ok"], result.get("error", "Agent failed."))
        return result

    call("sample", name="robot", output="seed.zasm")
    template = json.loads((folder/"seed.zasm").read_bytes())
    check(len(template["parts"]) == 16, "Use the Zerix 0.11 SCARA template.")
    model = {**template, "title":"SCARA / six-station cell", "parts":[]}
    tracks = []
    for station in range(6):
        group = deepcopy(template["parts"])
        shift = len(model["parts"])
        for part in group:
            part["name"] = f"S{station+1} {part['name']}"
            if part["parent"] >= 0:
                part["parent"] += shift
        group[0]["offset"] = [225 if station % 2 else -225, 270*(station//2-1), 0]
        group[0]["angles"][2] = 180 if station % 2 else 0
        for t in tracks_for_station(station):
            group[t["joint"]-shift-1]["travel"] = t["keys"][0]["value"]
            tracks.append(t)
        if station in (2,3):
            group[4]["rgb"] = "ec9645"
        model["parts"] += group
    with (folder/"cell.zasm").open("x", encoding="utf-8") as file:
        json.dump(model, file, indent=2)
    src = {"input":"cell.zasm"}
    meta = call("keyframes", **src, tracks=tracks, seconds=12, output="cell.zmotion")
    src.update(clip="cell.zmotion", expectedClipSha256=meta["sha256"],
               expectedSha256=meta["inputSha256"])
    clip = call("sequence_export", **src, output="cell.glb")
    preview = call("viewport", input="cell.zasm", width=1440, height=960, grid=False, output="cell.png")
    check(preview["bytes"] > 5000, "Missing viewport.")
    glb = (folder/"cell.glb").read_bytes()
    magic, version, size, n, kind = struct.unpack_from("<4sIII4s", glb)
    check((magic,version,size,kind) == (b"glTF",2,len(glb),b"JSON"), "Invalid GLB.")
    scene = json.loads(glb[20:20+n])
    check(len(scene["meshes"]) == 96 and len(scene["animations"][0]["channels"]) == 16,
          "The exported cell lost geometry or motion.")
    check(sum(len(t["keys"]) for t in clip["tracks"]) == 1024, "Incomplete keyframes.")
    for time in (0, 4, 8, 12):
        parts = call("sequence", **src, time=time)["pose"]["parts"]
        check(len(parts) == 96, "Incomplete assembly.")
        for i, original in enumerate(model["parts"]):
            if original["mate"] >= 4:
                check(abs(original["travel"]-parts[i]["travel"]) < .00001, "Motion is not periodic.")
    return {"ok":True, "parts":len(parts), "tracks":len(tracks), "keys":1024,
            "seconds":12, "glbSha256":clip["sha256"]}


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--agent", required=True, type=Path)
    p.add_argument("folder", type=Path, help="New folder to create")
    options = p.parse_args()
    print(json.dumps(make_cell(options.folder, options.agent), indent=2))
